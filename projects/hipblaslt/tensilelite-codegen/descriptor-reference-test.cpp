// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reference-declarations.hpp"

#include <cassert>

namespace codegen=tensilelite::codegen;

int main() {
    constexpr auto layout=codegen::make_packed_launch_argument_layout(
        std::array{codegen::Argument{"length",codegen::Value::U32},
                   codegen::Argument{"data",codegen::Value::F16Pointer}});
    constexpr codegen::KernelDescriptor small{
        "small",{12,8,8,0},{true,false,false,0},256,0,64,codegen::KernelArgumentPreload{2,1}};
    static_assert((codegen::validate_descriptor(small,layout),true));
    std::ostringstream text;
    codegen::emit_descriptor_directives(text,small,layout,codegen::DescriptorStyle::Reference);
    constexpr std::string_view expected=
        ".amdhsa_kernel small\n"
        "  .amdhsa_user_sgpr_kernarg_segment_ptr 1\n"
        "  .amdhsa_accum_offset 8 // accvgpr offset\n"
        "  .amdhsa_next_free_vgpr 8 // vgprs\n"
        "  .amdhsa_next_free_sgpr 12 // sgprs\n"
        "  .amdhsa_group_segment_fixed_size 256 // lds bytes\n"
        "  .amdhsa_private_segment_fixed_size 0\n"
        "  .amdhsa_system_sgpr_workgroup_id_x 1\n"
        "  .amdhsa_system_sgpr_workgroup_id_y 0\n"
        "  .amdhsa_system_sgpr_workgroup_id_z 0\n"
        "  .amdhsa_system_vgpr_workitem_id 0\n"
        "  .amdhsa_float_denorm_mode_32 3\n"
        "  .amdhsa_float_denorm_mode_16_64 3\n"
        "  .amdhsa_user_sgpr_count 4\n"
        "  .amdhsa_user_sgpr_kernarg_preload_length 2\n"
        "  .amdhsa_user_sgpr_kernarg_preload_offset 1\n"
        ".end_amdhsa_kernel\n";
    assert(text.str()==expected);

    const auto declarations=codegen::k0::reference_declarations("k0_fixture");
    constexpr auto& k0=tensilelite::app::k0_launch_argument_layout;
    static_assert(k0.find("A").offset==32 && k0.segment_bytes==176);
    text.str("");
    codegen::emit_reference_metadata(text,declarations,k0);
    const auto metadata=text.str();
    assert(metadata.find("      - .name:            A\n"
                         "        .size:            8\n"
                         "        .offset:          32\n"
                         "        .value_kind:      global_buffer\n"
                         "        .value_type:      f16\n"
                         "        .address_space:   generic\n")!=metadata.npos);
    assert(metadata.find("    .kernarg_segment_size:       176\n")!=metadata.npos);

    const auto rejects=[](const auto& kernel,const auto& invalid_layout) {
        std::ostringstream output;
        try {
            codegen::emit_descriptor_directives(output,kernel,invalid_layout,codegen::DescriptorStyle::Reference);
        } catch(const std::invalid_argument&) {
            assert(output.str().empty());
            return;
        }
        assert(false && "invalid reference descriptor was accepted");
    };
    for(const auto preload:{codegen::KernelArgumentPreload{0,0},{4,1},{17,0},{1,512}}) {
        auto invalid=small;
        invalid.kernarg_preload=preload;
        rejects(invalid,layout);
    }
    auto invalid=declarations.kernel;
    invalid.registers.scalar=15;
    rejects(invalid,k0);
    auto wrong_a=k0;
    wrong_a.slots[8].offset=40;
    rejects(declarations.kernel,wrong_a);
}
