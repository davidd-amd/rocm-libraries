// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "descriptor-probe.hpp"
#include "target-architecture.hpp"

#include <charconv>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

unsigned read_unsigned(std::string_view input)
{
    unsigned value{};
    const auto end = input.data() + input.size();
    const auto [position, error] = std::from_chars(input.data(), end, value);
    if (error != std::errc{} || position != end)
        throw std::invalid_argument("expected an unsigned integer");
    return value;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 4) {
        std::cerr << "Usage: target-descriptor-fixture TARGET WAVEFRONT ACCUMULATOR_OFFSET\n";
        return 2;
    }

    try {
        namespace codegen = tensilelite::codegen;
        constexpr unsigned kernarg_pointer_sgprs = 2;
        constexpr unsigned workitem_id_vgprs = 1;
        const auto wavefront = read_unsigned(argv[2]);
        const auto accumulator_offset = read_unsigned(argv[3]);
        codegen::kernel_descriptor descriptor{
            "target_descriptor_probe",
            {kernarg_pointer_sgprs, workitem_id_vgprs, accumulator_offset, 0},
            {false, false, false, 0}};
        descriptor.target = codegen::amdgpu_target{argv[1]};
        descriptor.wavefront = wavefront;
        descriptor.max_workgroup_size = wavefront;

        codegen::instruction_sequence body;
        body.emit("s_endpgm");
        codegen::emit_kernel(std::cout, body, tensilelite::test::alternate_descriptor_layout, descriptor);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return std::cout ? 0 : 1;
}
