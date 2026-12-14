// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "descriptor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <sstream>

TEST_CASE("Descriptors render reference layout and reject invalid preload before writing", "[isolated-unit]") {
    namespace c=tensilelite::codegen;
    constexpr auto layout=c::make_packed_launch_argument_layout(std::array{
        c::launch_argument{"half ptr", c::argument_type::f16_pointer},
        c::launch_argument{"offset", c::argument_type::u64},
        c::launch_argument{"alpha", c::argument_type::f32},
    });
    constexpr c::kernel_descriptor reference{
        .symbol="test_launch",
        .registers={17, 9, 12, 4},
        .entry={true, false, true, 1},
        .group_segment_bytes=512,
        .max_workgroup_size=64,
        .style=c::declaration_style::tensile,
        .preload=c::kernarg_preload{2, 1},
        .kernargs_version=3,
    };

    std::ostringstream descriptor, args, metadata;
    c::emit_launch_descriptor(descriptor, reference, layout);
    REQUIRE(descriptor.str()==R"asm(.amdhsa_kernel test_launch
  .amdhsa_user_sgpr_kernarg_segment_ptr 1
  .amdhsa_accum_offset 12 // accvgpr offset
  .amdhsa_next_free_vgpr 16 // vgprs
  .amdhsa_next_free_sgpr 17 // sgprs
  .amdhsa_group_segment_fixed_size 512 // lds bytes
  .amdhsa_private_segment_fixed_size 0
  .amdhsa_system_sgpr_workgroup_id_x 1
  .amdhsa_system_sgpr_workgroup_id_y 0
  .amdhsa_system_sgpr_workgroup_id_z 1
  .amdhsa_system_vgpr_workitem_id 1
  .amdhsa_float_denorm_mode_32 3
  .amdhsa_float_denorm_mode_16_64 3
  .amdhsa_user_sgpr_count 4
  .amdhsa_user_sgpr_kernarg_preload_length 2
  .amdhsa_user_sgpr_kernarg_preload_offset 1
.end_amdhsa_kernel
)asm");

    c::argument_metadata(args, layout, c::declaration_style::tensile);
    REQUIRE(args.str()==R"yaml(    .args:
      - .name:            half ptr
        .size:            8
        .offset:          0
        .value_kind:      global_buffer
        .value_type:      f16
        .address_space:   generic
      - .name:            offset
        .size:            8
        .offset:          8
        .value_kind:      by_value
        .value_type:      u64
      - .name:            alpha
        .size:            4
        .offset:          16
        .value_kind:      by_value
        .value_type:      f32
)yaml");
    c::emit_launch_metadata(metadata, reference, layout);
    REQUIRE(metadata.str().find("    .kernarg_segment_size:       24\n")!=std::string::npos);
    REQUIRE(metadata.str().find("    KernArgsVersion: 3\n")!=std::string::npos);

    auto compact=reference;
    compact.style=c::declaration_style::probe;
    compact.preload=std::nullopt;
    compact.kernargs_version=0;
    std::ostringstream alternate;
    c::emit_descriptor(alternate, compact, layout);
    REQUIRE(alternate.str().find("  .amdhsa_kernarg_size 24\n")!=std::string::npos);
    REQUIRE(alternate.str().find("      - .name: 'half ptr'\n")!=std::string::npos);
    REQUIRE(alternate.str().find("preload")==std::string::npos);

    const auto reject=[&](auto invalid, const auto& launch) {
        std::ostringstream out;
        REQUIRE_THROWS_AS(c::emit_launch_descriptor(out, invalid, launch), std::invalid_argument);
        REQUIRE(out.str().empty());
    };
    for (auto invalid:{c::kernarg_preload{0, 0}, c::kernarg_preload{2, 5}, c::kernarg_preload{1, 7}}) {
        CAPTURE(invalid.dwords, invalid.dword_offset);
        auto bad=reference;
        bad.preload=invalid;
        reject(bad, layout);
    }
    auto bad=reference;
    bad.registers.scalar=5; // Four user registers and two group coordinates need six.
    reject(bad, layout);
}
