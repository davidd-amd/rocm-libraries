// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "reference-metadata.hpp"

#include <cassert>

int main() {
    namespace codegen=tensilelite::codegen;
    constexpr auto layout=codegen::make_packed_launch_argument_layout(
        std::array{codegen::Argument{"length",codegen::Value::U32},
                   codegen::Argument{"matrix pointer",codegen::Value::F16Pointer}});
    constexpr codegen::ReferenceMetadata metadata{
        {"other_kernel",{12,8,8,0},{},256,0,64},2,codegen::WavefrontSize::wave32};
    std::ostringstream output;
    codegen::emit_reference_metadata(output,metadata,layout);
    const auto text=output.str();
    assert(text.find("    KernArgsVersion: 2\n")!=text.npos);
    assert(text.find("  - .name: other_kernel\n    .symbol: 'other_kernel.kd'\n")!=text.npos);
    assert(text.find("      - .name:            matrix pointer\n"
        "        .size:            8\n"
        "        .offset:          4\n"
        "        .value_kind:      global_buffer\n"
        "        .value_type:      f16\n"
        "        .address_space:   generic\n")!=text.npos);
    assert(text.find("    .kernarg_segment_size:       16\n")!=text.npos);
    assert(text.find("    .wavefront_size:             32\n")!=text.npos);

    auto invalid=metadata;
    invalid.kernel.symbol="other:kernel";
    std::ostringstream rejected;
    try {
        codegen::emit_reference_metadata(rejected,invalid,layout);
        assert(false);
    } catch(const std::invalid_argument&) {
        assert(rejected.str().empty());
    }
}
