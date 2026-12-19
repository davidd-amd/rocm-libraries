// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <hip/hip_runtime.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using half_fragment = _Float16 __attribute__((ext_vector_type(16)));
using float_fragment = float __attribute__((ext_vector_type(8)));

constexpr int width = 16;
constexpr int wave_size = 32;

enum fixture { ones, single_product, signed_k0 };

__host__ __device__ int a_value(int mode, int row, int k) {
    switch(mode) {
    case ones: return 1;
    case single_product: return k == 0 ? row - 7 : 0;
    default: return (3 * row + k) % 9 - 4;
    }
}

__host__ __device__ int b_value(int mode, int k, int column) {
    switch(mode) {
    case ones: return 1;
    case single_product: return k == 0 ? column - 8 : 0;
    default: return (4 * k + 3 * column) % 11 - 5;
    }
}

extern "C" __global__ void signed_wmma(float* output, int mode) {
    const int lane = threadIdx.x;
    const int row = lane % width;
    half_fragment a{}, b{};
    for(int k = 0; k < width; ++k) {
        a[k] = static_cast<_Float16>(a_value(mode, row, k));
        b[k] = static_cast<_Float16>(b_value(mode, k, row));
    }
    auto value = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32(b, a, float_fragment{});
    for(int i = 0; i < 8; ++i) {
        const int column = 2 * i + lane / width;
        output[column * width + row] = value[i];
    }
}

void check(hipError_t result) {
    if(result != hipSuccess) {
        std::fprintf(stderr, "%s\n", hipGetErrorString(result));
        std::exit(EXIT_FAILURE);
    }
}

int main() {
    hipDeviceProp_t device{};
    check(hipGetDeviceProperties(&device, 0));
    std::printf("device %s %s wave %d\n", device.name, device.gcnArchName, device.warpSize);
    if(device.warpSize != wave_size)
        return EXIT_FAILURE;

    float* output = nullptr;
    std::array<float, width * width> observed{};
    check(hipMalloc(&output, sizeof(observed)));
    const std::array names{"ones", "single-product", "signed-k0"};
    bool controls_passed = true;
    for(int mode = 0; mode < int(names.size()); ++mode) {
        signed_wmma<<<1, wave_size>>>(output, mode);
        check(hipGetLastError());
        check(hipMemcpy(observed.data(), output, sizeof(observed), hipMemcpyDeviceToHost));
        unsigned differing = 0, rounded_to_expected = 0;
        float max_error = 0;
        for(int column = 0; column < width; ++column)
            for(int row = 0; row < width; ++row) {
                int expected = 0;
                for(int k = 0; k < width; ++k)
                    expected += a_value(mode, row, k) * b_value(mode, k, column);
                const auto actual = observed[column * width + row];
                if(actual == expected)
                    continue;
                ++differing;
                rounded_to_expected += std::round(actual) == expected;
                max_error = std::fmax(max_error, std::abs(actual - expected));
            }
        std::printf("%s differing=%u rounded_to_expected=%u max_absolute_error=%g\n",
                    names[mode], differing, rounded_to_expected, max_error);
        if(mode != signed_k0 && differing)
            controls_passed = false;
    }
    check(hipFree(output));
    return controls_passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
