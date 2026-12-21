// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../activation-kind.hpp"
#include "k0-inputs.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace k0_bench {

using tensilelite::codegen::Activation;

inline constexpr workload optional_epilogue_workload{"optional-epilogue", 19, 17, 7, 2, 1, 1, 0, 0, 1, 0.125f};

inline float reference_activation(Activation activation, float input)
{
    switch (activation) {
    case Activation::None: return input;
    case Activation::Relu: return std::max(0.0f, input);
    case Activation::Clamp: return std::clamp(input, -1.0f, 2.0f);
    case Activation::Gelu:
        return static_cast<float>(0.5 * input *
            (1 + std::tanh(0.7978845608028654 * input * (1 + 0.044715 * input * input))));
    case Activation::Sigmoid: return static_cast<float>(1 / (1 + std::exp(-double(input))));
    case Activation::Silu: return static_cast<float>(input / (1 + std::exp(-double(input))));
    }
    throw std::invalid_argument("unknown activation");
}

struct epilogue_fixture
{
    epilogue_arguments args;
    std::vector<float> scale, bias, expected;
    std::vector<std::uint16_t> half_bias;

    using bias_storage = tensilelite::codegen::k0_output_format;

    epilogue_fixture(const problem& data, Activation activation, bool use_half,
                     std::uint64_t scale_address, std::uint64_t bias_address, unsigned seed = 0,
                     std::optional<float> scalar_scale = {})
        : epilogue_fixture(data, activation, use_half ? bias_storage::f16 : bias_storage::f32,
                           scale_address, bias_address, seed, scalar_scale)
    {}

    epilogue_fixture(const problem& data, Activation activation, bias_storage format,
                     std::uint64_t scale_address, std::uint64_t bias_address, unsigned seed = 0,
                     std::optional<float> scalar_scale = {})
        : args{scale_address, bias_address, format == bias_storage::bf16 ? 7u : format == bias_storage::f16 ? 4u : 0u,
               data.args.m + 5, -1.0f, 2.0f, static_cast<unsigned>(activation)},
          scale(scalar_scale ? 1 : data.args.m), bias(args.bias_stride * data.args.batches, 5),
          expected(data.expected), half_bias(bias.size(), bias_bits(5, format))
    {
        const auto& packet = data.args;
        if (scalar_scale)
            scale.front() = *scalar_scale;
        for (unsigned row = 0; row < packet.m; ++row) {
            if (!scalar_scale)
                scale[row] = (row + seed) % 2 ? 0.5f : 2.0f;
            for (unsigned batch = 0; batch < packet.batches; ++batch) {
                const int value = static_cast<int>((row + 2 * batch + seed) % 5) - 2;
                const auto slot = batch * args.bias_stride + row;
                bias[slot] = static_cast<float>(value);
                half_bias[slot] = bias_bits(value, format);
            }
        }
        for (unsigned batch = 0; batch < packet.batches; ++batch)
            for (unsigned col = 0; col < packet.n; ++col)
                for (unsigned row = 0; row < packet.m; ++row) {
                    const auto d = batch * packet.batch_d + col * packet.stride_d + row;
                    const auto c = batch * packet.batch_c + col * packet.stride_c + row;
                    const auto addend = packet.beta * data.c[c];
                    const auto product = data.expected[d] - addend;
                    const auto preactivation = product * scale[scalar_scale ? 0 : row] + addend +
                        bias[batch * args.bias_stride + row];
                    expected[d] = reference_activation(activation, preactivation);
                }
    }

    static std::uint16_t bias_bits(float value, bias_storage format)
    {
        return encode_narrow(value, format == bias_storage::bf16 ? format : bias_storage::f16);
    }

    void upload_to(const auto& upload) const
    {
        upload(std::as_bytes(std::span(scale)), args.scale);
        upload(args.bias_type != 0 ? std::as_bytes(std::span(half_bias))
                                   : std::as_bytes(std::span(bias)), args.bias);
    }
};

} // namespace k0_bench
