// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

namespace tensilelite::codegen {

struct reduction_read_layout {
    std::array<unsigned, 2> step_elements{16, 512}, step_bytes{32, 1152};
    unsigned b_lane_bytes=64;
    std::array<unsigned, 2> tile{32, 32};
};

} // namespace tensilelite::codegen

namespace tensilelite::codegen::reduction_detail {

using batch_detail::hex;
using batch_detail::named;
using batch_detail::styled_operand;

// The writer printed the same expression twice for a register pair, then
// added the lane delta at the end of the upper expression.
inline styled_operand range(register_name name, unsigned offset, unsigned width, unsigned extra_zeros=0) {
    auto op=named(name, offset, width, true);
    auto& format=std::get<symbolic_register>(op.format);
    format.additional_zero_terms=extra_zeros;
    format.range_end_from_start=true;
    return op;
}

struct writer : batch_detail::writer {
    template<class... arg_types>
    void memory(reference_memory_offset offset, std::string comment, std::string_view opcode, arg_types... args) {
        op(std::move(comment), opcode, args...);
        std::get<reference_instructions>(assembly.sections.back()).styles.back().memory_offset=offset;
    }
};

inline unsigned d16_staging_index(unsigned element, unsigned count) {
    return element/2+(element%2)*(count/2);
}

inline unsigned global_read_count(const batch_read_registers& reads) {
    if (!reads.vector_coordinates) {
        const auto offsets=reads.scalar_offsets.range;
        offsets.validate();
        if (offsets.bank!=operand_bank::scalar || !scalar_read_offset_width(offsets.width))
            throw std::invalid_argument("invalid scalar prefetch offsets");
        return offsets.width+1;
    }
    const auto slots=reads.lane_offset.range.width;
    reads.lane_offset.range.validate();
    if (reads.lane_offset.range.bank!=operand_bank::vector || (slots!=1 && slots!=2))
        throw std::invalid_argument("invalid vector prefetch offsets");
    return slots;
}

inline unsigned staging_width(const batch_read_registers& reads) {
    return reads.vector_coordinates ? 4 : global_read_count(reads);
}

struct half_load_bindings {
    register_name staging, lane_offset, descriptor, scalar_offsets;
};

struct half_load {
    assembly_instruction instruction;
    reference_node_style style;
};

inline half_load make_half_load(const half_load_bindings& bindings, unsigned element) {
    const auto staging_index=d16_staging_index(element, bindings.staging.range.width);
    const auto destination=named(bindings.staging, staging_index, 1, true);
    const auto lane=named(bindings.lane_offset, 0, 1, true);
    const auto descriptor=named(bindings.descriptor, 0, 4);
    const auto offset=element ? named(bindings.scalar_offsets, element-1, 1, true)
        : batch_detail::operand(std::int64_t{0});
    reference_node_style style{{destination.format, lane.format, descriptor.format, offset.format},
        "G -> Reg 0_0_"+std::to_string(element)+"_0"};
    style.memory_offset=reference_memory_offset{0, true};
    return {{element%2 ? "buffer_load_short_d16_hi" : "buffer_load_short_d16",
        {destination.value, lane.value, descriptor.value, offset.value}}, std::move(style)};
}

inline void input_load(writer& w, const batch_read_registers& reads, register_name staging, unsigned i) {
    if (!reads.vector_coordinates) {
        auto load=reduction_detail::make_half_load({staging, reads.lane_offset, reads.descriptor, reads.scalar_offsets}, i);
        w.append_instruction(std::move(load.instruction), std::move(load.style));
        return;
    }
    const unsigned dwords=4/global_read_count(reads);
    w.memory({0, true}, "G -> Reg 0_0_"+std::to_string(i)+"_0",
        dwords==2 ? "buffer_load_dwordx2" : "buffer_load_dwordx4",
        range(staging, i*dwords, dwords), named(reads.lane_offset, i, 1, true), named(reads.descriptor, 0, 4), 0);
}

inline void input_lds_write(writer& w, register_name address, register_name staging, unsigned tensor,
    unsigned i, unsigned pitch, unsigned bank, const batch_read_registers& reads) {
    const auto index=std::to_string(i);
    const auto offset=i*pitch;
    const auto terms=tensor==0 ? "(0*LSCA)*(MT0I+PAD) + ("+index+"*LSPA)"
                               : "(0*LSCB) + ("+index+"*LSPB)(*MT1J+PAD)";
    const auto comment=std::string(tensor==0 ? "lwoA" : "lwoB")+"_0_0_"+index+"_0 = "+terms+
        " = "+std::to_string(offset)+" sync LDS"+std::to_string(bank);
    const auto dst=named(address, 0, 1, true);
    if (reads.vector_coordinates) {
        const unsigned dwords=4/global_read_count(reads);
        w.memory({offset}, comment, dwords==2 ? "ds_write_b64" : "ds_write_b128",
            dst, range(staging, i*dwords, dwords));
    } else {
        w.memory({offset}, comment, i%2 ? "ds_write_b16_d16_hi" : "ds_write_b16",
            dst, named(staging, d16_staging_index(i, staging.range.width), 1, true));
    }
}

inline void lds_sync(writer& w, std::string_view message, unsigned threads, bool skip_force_wait_comment=true) {
    if (threads==64) {
        w.assembly.sections.emplace_back(reference_comment{"Skip barrier: NumThreads=64"+std::string(message),
            reference_comment_style::line});
        return;
    }
    if (skip_force_wait_comment)
        w.assembly.sections.emplace_back(reference_comment{"Skip force waitcnt0", reference_comment_style::line});
    w.op(std::string(message), "s_barrier");
}

inline void packed_local_reads(writer& w, register_name a, register_name b, register_name b_high,
    register_name read_a, register_name read_b, const reduction_read_layout& layout,
    unsigned buffer, unsigned lds_bank, std::string_view before_b={}) {
    if (buffer>1 || lds_bank>1) throw std::invalid_argument("LDS pipeline buffer");
    const auto desc=[&](unsigned tensor, unsigned i) {
        return "L -> Reg lro="+std::to_string(layout.step_elements[tensor]*buffer)+
            " swapByteOffset=0 ti="+std::to_string(layout.tile[tensor])+
            " vIdx=0 eIdx=0 rIdx="+std::to_string(i)+
            " oIdx=0 buffer="+std::to_string(buffer)+" iui=0 sync LDS"+std::to_string(lds_bank);
    };
    w.memory({layout.step_bytes[0]*buffer}, desc(0, 0), "ds_read_b64", range(a, 0, 2), named(read_a, 0, 1, true));
    if (!before_b.empty()) w.block(std::string(before_b));
    for (unsigned i=0;i<4;++i) {
        const bool high=i%2!=0;
        w.memory({layout.step_bytes[1]*buffer+i*layout.b_lane_bytes}, desc(1, i),
            high ? "ds_read_u16_d16_hi" : "ds_read_u16", named(high ? b_high : b, i/2, 1, true), named(read_b, 0, 1, true));
    }
}

} // namespace tensilelite::codegen::reduction_detail
