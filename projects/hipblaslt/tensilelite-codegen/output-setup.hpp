// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"
#include "external-arguments.hpp"
#include "output-lanes.hpp"
#include "register-allocation.hpp"

namespace tensilelite::codegen {

struct output_setup_load_slots {
    std::array<external_byte_range, 2> ordinary;
    std::array<external_byte_range, 4> external;
};

template<std::size_t slot_count>
constexpr output_setup_load_slots output_setup_loads(const argument_layout<slot_count>& launch, const external_record_layout& external) {
    validate_external_record_layout(external);
    const auto last_header=launch.find("numWG");
    const auto payload=last_header.offset+bytes(last_header.argument.type);
    const auto scale=launch.find("AddressScaleAlphaVec").offset, activation=launch.find("activationType").offset;
    const std::array packed_epilogue{std::pair{"bias", 8u}, std::pair{"biasType", 16u},
        std::pair{"StrideBias", 20u}, std::pair{"activationAlpha", 24u}, std::pair{"activationBeta", 28u}};
    for (const auto& [field, relative]:packed_epilogue)
        if (launch.find(field).offset!=scale+relative) throw std::invalid_argument("noncontiguous ordinary epilogue");
    if (scale<payload || activation!=scale+32) throw std::invalid_argument("ordinary epilogue not in payload");
    return {{{{scale-payload, 32}, {activation-payload, 4}}}, external.epilogue_loads()};
}

struct output_lane_inputs {
    register_name serial; // One VGPR.
    register_name mapped_x, mapped_y, stride_c, stride_d; // Read-only SGPRs. Strides are in elements.
    std::array<unsigned, 2> tile{32, 32};
};

struct output_lane_registers {
    output_lanes lanes;
    register_operand wave, scratch, scalar; // Two distinct VGPRs and one SGPR.
};

struct output_epilogue_registers {
    register_name scale, bias; // Two aligned SGPRs per pointer.
    register_name bias_type, bias_stride, activation_alpha, activation_beta, activation_type; // Single SGPRs.
    register_name scale_srd, bias_srd; // Aligned four-SGPR ranges, distinct from the TL-05 C/D SRDs.

    auto arguments() const {
        return std::array{scale, bias, bias_type, bias_stride, activation_alpha, activation_beta, activation_type};
    }
};

struct output_setup_labels {
    std::string_view summation_end, external, epilogue_done, split_join;
};

struct output_setup_inputs {
    output_lane_inputs coordinates;
    register_name argument_base, argument_type, packed_gsu; // Aligned pair, single, single.
    std::array<register_name, 2> store_descriptors; // Aligned C/D SGPR quartets, already adjusted for tile Y and batch.
    output_setup_load_slots loads;
    output_setup_labels labels;
    std::array<std::string_view, 18> retired_read_aliases; // Last use is TL-07 reduction/tail.
    split_argument_encoding split_encoding;
    argument_type_bit_layout argument_type_bits=argument_type_bit_layout::tdm_wave_id;
};

struct output_setup_registers {
    output_lane_registers lane;
    output_epilogue_registers epilogue;
};

enum class output_setup_entry { ordinary, optimized };

struct output_setup {
    kernel_assembly instructions;
    accumulator_range accumulators;
    output_lanes lanes;
    std::array<register_name, 2> store_descriptors;
    output_epilogue_registers epilogue;
};

namespace output_setup_detail {

using batch_detail::writer;
using batch_detail::hex;
using batch_detail::named;
using batch_detail::no_overlap;
using batch_detail::shape;

inline void validate_lanes(const output_lane_inputs& in, const output_lane_registers& r) {
    // The ordinary lane mapping below assigns two waves to M and one or two to N.
    if (in.tile[0]!=32 || (in.tile[1]!=16 && in.tile[1]!=32))
        throw std::invalid_argument("unsupported ordinary output lane tile");
    const auto& o=r.lanes;
    const std::array writes{o.m, o.n, o.c_row, o.d_row, r.wave, r.scratch};
    for (auto value:writes) shape(value, operand_bank::vector, 1);
    shape(in.serial.range, operand_bank::vector, 1);
    no_overlap(writes, std::array{in.serial.range});
    shape(r.scalar, operand_bank::scalar, 1);
    const std::array live{in.mapped_x.range, in.mapped_y.range, in.stride_c.range, in.stride_d.range};
    for (auto value:live) shape(value, operand_bank::scalar, 1);
    no_overlap(std::array{r.scalar}, live);
}

inline void validate(const output_setup_inputs& in, const output_setup_registers& r, accumulator_range accumulators) {
    validate_lanes(in.coordinates, r.lane);
    if (accumulators.width!=4 || accumulators.first%4 || accumulators.first>prototype_register_bound-4)
        throw std::invalid_argument("K0 output requires four aligned FP32 accumulators");
    if (in.split_encoding!=split_argument_encoding::version3) throw std::invalid_argument("K0 output requires version 3 arguments");
    shape(in.argument_base.range, operand_bank::scalar, 2, 2);
    shape(in.argument_type.range, operand_bank::scalar, 1);
    shape(in.packed_gsu.range, operand_bank::scalar, 1);
    for (auto descriptor:in.store_descriptors) shape(descriptor.range, operand_bank::scalar, 4, 4);
    const auto epilogue=r.epilogue.arguments();
    constexpr std::array starts{0u, 2u, 4u, 5u, 6u, 7u, 8u};
    for (unsigned i=0;i<epilogue.size();++i) {
        shape(epilogue[i].range, operand_bank::scalar, i<2 ? 2:1, i==0 ? 8 : i==1 ? 2:1);
        if (epilogue[i].range.first!=epilogue[0].range.first+starts[i])
            throw std::invalid_argument("epilogue registers must be consecutive");
    }
    shape(r.epilogue.scale_srd.range, operand_bank::scalar, 4, 4);
    shape(r.epilogue.bias_srd.range, operand_bank::scalar, 4, 4);
    const std::array live{in.argument_base.range, in.argument_type.range, in.packed_gsu.range,
        in.store_descriptors[0].range, in.store_descriptors[1].range, in.coordinates.mapped_x.range,
        in.coordinates.mapped_y.range, in.coordinates.stride_c.range, in.coordinates.stride_d.range};
    const std::array writes{make_scalar_register_operand(register_index{epilogue[0].range.first}, register_count{9}), r.epilogue.scale_srd.range, r.epilogue.bias_srd.range, r.lane.scalar};
    no_overlap(writes, live);
    const auto& l=in.labels;
    const std::array labels{l.summation_end, l.external, l.epilogue_done, l.split_join};
    for (auto p=labels.begin();p!=labels.end();++p)
        if (p->empty() || std::find(labels.begin(), p, *p)!=p) throw std::invalid_argument("invalid output setup label");
    for (auto name:in.retired_read_aliases)
        if (name.empty()) throw std::invalid_argument("invalid retired output role");
}

inline void lane_mapping(writer& w, const output_lane_inputs& in, const output_lane_registers& r, output_setup_entry entry) {
    const auto serial=named(in.serial);
    const auto& o=r.lanes;
    const auto wave=r.wave, t=r.scratch, k=r.scalar;
    w.block("Mapping of Acc register -> C Vgpr register");
    const bool ordinary=entry==output_setup_entry::ordinary;
    if (ordinary) w.block("not-LocalSplitU: global write indices");
    w.comment("computeStoreVgprs");
    const auto wave_name=std::to_string(wave.first), tmp_name=std::to_string(t.first), n_name=std::to_string(o.n.first);
    w.op(wave_name+" = Serial / 64", "v_lshrrev_b32", wave, 6, serial);
    w.op(tmp_name+" = "+wave_name+" / 2", "v_lshrrev_b32", t, 1, wave);
    w.op("wave coordination offset 1", "v_mul_lo_u32", t, hex(16), t);
    w.op("v"+n_name+" = v["+std::string(in.serial.name)+"] % 64", "v_and_b32", o.n, 63, serial);
    w.op(n_name+" = "+n_name+" / 16", "v_lshrrev_b32", o.n, 4, o.n);
    w.op("thread0 * continuous_output", "v_lshlrev_b32", o.n, 2, o.n);
    w.op("coordination 1 = vwB *(wave_id1 + tid1)", "v_add_lshl_u32", o.n, t, o.n, 0);
    w.op(" offset 1", "v_mul_lo_u32", o.c_row, o.n, named(in.stride_c));
    w.op(" offset 1", "v_mul_lo_u32", o.d_row, o.n, named(in.stride_d));
    w.op("v"+std::to_string(o.m.first)+" = v"+wave_name+" % 2", "v_and_b32", o.m, 1, wave);
    w.op("wave coordination offset 0", "v_mul_lo_u32", o.m, hex(16), o.m);
    w.op("v"+tmp_name+" = v["+std::string(in.serial.name)+"] % 16", "v_and_b32", t, 15, serial);
    w.op("coordination 0 = vwA * (wave_id0 + tid0)", "v_add_lshl_u32", o.m, t, o.m, 0);
    w.op("wgp0 * MT0", "s_mul_i32", k, in.tile[0], named(in.mapped_x));
    w.op("coord 0 = (tid0/MI_m)*4 + waveG0*MIB_m + MT0*SG0", "v_add_u32", o.m, k, o.m);
    w.op("wgp1 * MT1", "s_mul_i32", k, in.tile[1], named(in.mapped_y));
    w.op("coord 1 = (tid0%MI_m) + waveG1*MIB_n + MT1*SG1", "v_add_u32", o.n, k, o.n);
    if (ordinary) w.block("not-LocalSplitU: global write");
    w.blank();
}

inline void epilogue_arguments(writer& w, const output_setup_inputs& in, const output_setup_registers& r, output_setup_entry entry) {
    const auto scalar=r.lane.scalar;
    const auto& l=in.labels;
    const auto arg_widths=[](unsigned size) -> std::string_view {
        switch (size) {
        case 32: return "s_load_dwordx8";
        case 16: return "s_load_dwordx4";
        case 8: return "s_load_dwordx2";
        case 4: return "s_load_dword";
        default: throw std::invalid_argument("invalid packed epilogue load width");
        }
    };
    const auto loads=[&](const auto& reads) {
        unsigned first=r.epilogue.scale.range.first;
        for (auto range:reads) {
            if (range.offset%4 || range.bytes>(r.epilogue.activation_type.range.first+1-first)*4)
                throw std::invalid_argument("epilogue load destination or byte offset");
            w.op(std::to_string(range.offset), arg_widths(range.bytes), make_scalar_register_operand(register_index{first}, register_count{range.bytes/4}),
                named(in.argument_base, 0, 2), range.offset);
            first+=range.bytes/4;
        }
        if (first!=r.epilogue.activation_type.range.first+1)
            throw std::invalid_argument("incomplete epilogue destination range");
    };
    w.comment("load store sgprs");
    for (auto item:r.epilogue.arguments()) w.assembly.sections.emplace_back(reference_alias{item.name, item.range});
    const bool ordinary=entry==output_setup_entry::ordinary;
    if (ordinary) {
        w.op("Restore GSU", "s_and_b32", scalar, named(in.packed_gsu), hex(split_count_mask(in.split_encoding)));
        w.op("GSU == 1 ?", "s_cmp_eq_u32", scalar, 1);
        w.op("branch if GSU != 1", "s_cbranch_scc0", l.split_join);
    }
    w.comment("Check if custom structure pointer is null");
    w.op(std::string(argument_type_mask_comment(in.argument_type_bits)),
        "s_and_b32", scalar, named(in.argument_type), hex(0xff));
    w.op("ArgType == 2 ?", "s_cmp_eq_u32", scalar, int(argument_form::external));
    w.op("branch if ArgType == 2", "s_cbranch_scc1", l.external);
    loads(in.loads.ordinary);
    w.branch("s_branch", l.epilogue_done);
    w.label(l.external);
    loads(in.loads.external);
    w.label(l.epilogue_done);
    if (ordinary) w.label(l.split_join);
    for (auto desc:{r.epilogue.scale_srd, r.epilogue.bias_srd})
        w.assembly.sections.emplace_back(reference_alias{desc.name, desc.range});
}

} // namespace output_setup_detail

inline kernel_assembly emit_output_lane_mapping(const output_lane_inputs& in, const output_lane_registers& r,
    output_setup_entry entry=output_setup_entry::ordinary) {
    using namespace output_setup_detail;
    validate_lanes(in, r);
    writer w;
    lane_mapping(w, in, r, entry);
    return std::move(w.assembly);
}

inline output_setup emit_output_setup(accumulator_range accumulators, const output_setup_inputs& in,
    const output_setup_registers& r, output_setup_entry entry=output_setup_entry::ordinary) {
    using namespace output_setup_detail;
    validate(in, r, accumulators);
    writer w;
    if (entry==output_setup_entry::optimized) w.comment("Stores for OptNLL");
    w.label(in.labels.summation_end);
    w.op("optimization store", "s_setprio", 0);
    if (entry==output_setup_entry::ordinary)
        for (auto name:in.retired_read_aliases) w.assembly.sections.emplace_back(reference_alias_undef{name});
    else w.comment("endSummation: add vgpr [0..."+std::to_string(in.coordinates.serial.range.first)+") to pool");
    epilogue_arguments(w, in, r, entry);
    lane_mapping(w, in.coordinates, r.lane, entry);
    return {std::move(w.assembly), accumulators, r.lane.lanes, in.store_descriptors, r.epilogue};
}

} // namespace tensilelite::codegen
