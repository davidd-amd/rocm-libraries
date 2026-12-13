// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string_view>

namespace tensilelite::codegen {

// Encoded in the upper two bits of the packed GEMM info word.
enum class argument_form { inline_arguments=0, grouped_packed=1, external=2, pointer_array=3 };
enum class batch_storage { strided, pointer_array };
enum class argument_type_bit_layout { tdm_wave_id, internal_flags };

constexpr std::string_view argument_type_mask_comment(argument_type_bit_layout layout) {
    return layout==argument_type_bit_layout::internal_flags
        ? "mask ArgType domain (bits 8+ are internal flags)"
        : "mask ArgType domain (bits 8+ = TDM wave id)";
}

struct solution_batch_predicates {
    bool grouped;
    bool strided_batched;
};

struct argument_batching {
    solution_batch_predicates problem;
    batch_storage storage;
};

enum class split_argument_encoding { version2, version3 };

struct host_argument_policy {
    solution_batch_predicates solution;
    bool universal_arguments;
    bool supports_device_user_arguments;
    bool supports_pointer_array;
    split_argument_encoding split_encoding;
};

enum class argument_form_decision {
    permitted,
    grouped_mode_mismatch,
    strided_predicate_mismatch,
    universal_arguments_required,
    wrong_form_for_batching,
    device_user_arguments_unsupported,
    pointer_array_unsupported,
    split_count_out_of_range,
};

struct packed_split_fields {
    std::uint32_t count;
    bool workgroup_round_robin;
    bool coalesced;
    bool non_temporal_a;
    bool non_temporal_b;
};

constexpr std::uint32_t split_count_mask(split_argument_encoding encoding) {
    return encoding == split_argument_encoding::version3 ? 0x0fff : 0x3fff;
}

constexpr packed_split_fields decode_packed_split_fields(std::uint32_t word, split_argument_encoding encoding) {
    const bool has_non_temporal_bits = encoding == split_argument_encoding::version3;
    return {word & split_count_mask(encoding),
            (word & 0x4000) != 0,
            (word & 0x8000) != 0,
            has_non_temporal_bits && (word & 0x1000) != 0,
            has_non_temporal_bits && (word & 0x2000) != 0};
}

constexpr argument_form_decision validate_argument_form(argument_form form,
                                                       argument_batching batching,
                                                       std::uint32_t split_count,
                                                       host_argument_policy policy) {
    if(batching.problem.grouped != policy.solution.grouped)
        return argument_form_decision::grouped_mode_mismatch;
    if(batching.problem.strided_batched != policy.solution.strided_batched)
        return argument_form_decision::strided_predicate_mismatch;
    if(!policy.universal_arguments)
        return argument_form_decision::universal_arguments_required;

    if(batching.problem.grouped) {
        if(form != argument_form::grouped_packed && form != argument_form::external)
            return argument_form_decision::wrong_form_for_batching;
        if(form == argument_form::external && !policy.supports_device_user_arguments)
            return argument_form_decision::device_user_arguments_unsupported;
    } else {
        const auto single_form = batching.storage == batch_storage::pointer_array
                                 ? argument_form::pointer_array : argument_form::inline_arguments;
        if(form != single_form)
            return argument_form_decision::wrong_form_for_batching;
        if(form == argument_form::pointer_array && !policy.supports_pointer_array)
            return argument_form_decision::pointer_array_unsupported;
    }

    // Validate the split count after the host has resolved an automatic request.
    if(split_count == 0 || split_count > split_count_mask(policy.split_encoding))
        return argument_form_decision::split_count_out_of_range;
    return argument_form_decision::permitted;
}

}
