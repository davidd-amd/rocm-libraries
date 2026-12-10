// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "output.hpp"
#include "entry.hpp"
#include <cassert>
int main() {
    using tensilelite::codegen::Argument;
    using tensilelite::codegen::BatchTensor;
    using tensilelite::codegen::OutputInputs;
    using tensilelite::codegen::OutputRegisters;
    using tensilelite::codegen::Value;
    using tensilelite::codegen::declarations;
    using tensilelite::codegen::output_effects;
    using tensilelite::codegen::output_tile;
    using tensilelite::codegen::make_packed_launch_argument_layout;
    using tensilelite::codegen::resources;
    using tensilelite::codegen::s;
    using tensilelite::codegen::strided_batch_bases;
    using tensilelite::codegen::v;
    using tensilelite::codegen::validate_output;
    const OutputInputs inputs{v(0),v(1),s(3),s(20),s(21),s(34,2),s(32,2),s(37),s(36),
                              s(30),s(31),s(38,2),s(40,2),s(42),s(43),s(4),s(46),s(44),s(45),s(69)};
    const OutputRegisters output{v(6),v(5),v(7),v(8,2),v(10,2),v(24),v(25),v(26),v(27),v(28),s(70,2),s(72,2),s(74),0};
    validate_output(inputs,output);
    auto bad=output; bad.exec_inner=s(44,2);
    bool rejected=false;
    try { validate_output(inputs,bad); } catch(const std::invalid_argument&) { rejected=true; }
    assert(rejected);
    bad=output; bad.address_scratch=v(0,2); rejected=false;
    try { validate_output(inputs,bad); } catch(const std::invalid_argument&) { rejected=true; }
    assert(rejected);
    bad=output; bad.old_c=v(24); rejected=false;
    try { validate_output(inputs,bad); } catch(const std::invalid_argument&) { rejected=true; }
    assert(rejected);
    bad=output; bad.column=v(6,2); rejected=false;
    try { validate_output(inputs,bad); } catch(const std::invalid_argument&) { rejected=true; }
    assert(rejected);
    const auto program=output_tile(inputs,output,"output");
    const auto usage=resources(program,0,4);
    assert(usage.vector==29 && usage.scalar==75 && usage.accumulator_offset==32 && usage.accumulator_count==4);
    const auto effects=output_effects(output);
    assert(effects.writes_vcc && effects.writes_scc && effects.writes_exec && effects.reads_global && effects.writes_global);
    const std::array valid_batch{BatchTensor{s(24,2),s(48),2},BatchTensor{s(32,2),s(50),4}};
    (void)strided_batch_bases(valid_batch,s(4),s(64,2));
    const std::array invalid_batch{BatchTensor{s(24,2),s(25),2}};
    rejected=false;
    try { (void)strided_batch_bases(invalid_batch,s(4),s(64,2)); } catch(const std::invalid_argument&) { rejected=true; }
    assert(rejected);
    constexpr std::array<Argument,2> small_arguments{{{"x",Value::U32},{"p",Value::F32Pointer}}};
    constexpr auto packed = make_packed_launch_argument_layout(small_arguments);
    static_assert(packed.find("x").offset == 0 && packed.find("p").offset == 4);
    static_assert(packed.payload_bytes == 12 && packed.segment_bytes == 16);
    auto small_layout = packed;
    small_layout.segment_alignment=16;
    std::ostringstream metadata;
    declarations(metadata,"layout_test",program,small_layout,usage);
    assert(metadata.str().find(".kernarg_segment_align: 16")!=std::string::npos);
    assert(metadata.str().find(".kernarg_segment_size: 16")!=std::string::npos);
}
