// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "launch-arguments.hpp"

#include <cstdint>
#include <limits>

namespace tensilelite::codegen {

struct PackedRecordLayout {
    unsigned size, table_entry_bytes, first_load_offset, second_load_offset;

    constexpr void validate() const {
        constexpr unsigned first_load_bytes=16*4;
        constexpr unsigned second_load_bytes=2*4;
        if(table_entry_bytes!=4 || size%4 || first_load_offset%4 || second_load_offset%4 ||
           first_load_offset>size || first_load_bytes>size-first_load_offset ||
           second_load_offset>size || second_load_bytes>size-second_load_offset ||
           second_load_offset<first_load_offset+first_load_bytes)
            throw std::invalid_argument("grouped packed record layout");
    }
};

enum class ExternalField {
    m,n,batch_count,k,d,c,a,b,strides_d,strides_c,strides_a,strides_b,alpha,beta,
    scale_alpha_vector,bias,bias_type,stride_bias,activation_alpha,activation_beta,activation_type,count
};

struct ExternalRecordLayout {
    unsigned stride;
    std::array<Slot,static_cast<std::size_t>(ExternalField::count)> slots;

    constexpr Slot field(ExternalField field) const {
        return slots.at(static_cast<std::size_t>(field));
    }

    constexpr void validate() const {
        constexpr std::array widths{4u,4u,4u,4u,8u,8u,8u,8u,8u,8u,8u,8u,4u,4u,8u,8u,4u,4u,4u,4u,4u};
        static_assert(widths.size()==static_cast<std::size_t>(ExternalField::count));
        if(stride%4)
            throw std::invalid_argument("external record stride must be a multiple of a dword");
        unsigned end=0;
        for(std::size_t i=0;i<slots.size();++i) {
            const auto slot=slots[i];
            if(bytes(slot.argument.type)!=widths[i] || slot.offset%4 ||
               slot.offset<end || slot.offset>stride || widths[i]>stride-slot.offset)
                throw std::invalid_argument("invalid external record field width, range or order");
            if(i<4 && slot.offset!=4*i)
                throw std::invalid_argument("external record dimensions must occupy the first four dwords");
            end=slot.offset+widths[i];
        }
    }

    constexpr std::uint64_t field_address(unsigned index, ExternalField argument) const {
        validate();
        const auto offset=std::uint64_t(index)*stride;
        if(offset>std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("external record index exceeds the 32-bit address offset");
        return offset+field(argument).offset;
    }
};

}
