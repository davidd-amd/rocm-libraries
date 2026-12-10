// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string_view>

namespace tensilelite::codegen {

// Encoded in the upper two bits of the packed GEMM info word.
enum class ArgumentForm { Inline=0, GroupedPacked=1, External=2, PointerArray=3 };
enum class BatchStorage { Strided, PointerArray };
enum class ArgumentTypeBits { tdm_wave_id, internal_flags };

constexpr std::string_view argument_type_mask_comment(ArgumentTypeBits layout) {
    return layout==ArgumentTypeBits::internal_flags
        ? "mask ArgType domain (bits 8+ are internal flags)"
        : "mask ArgType domain (bits 8+ = TDM wave id)";
}

struct SolutionBatchPredicates {
    bool grouped;
    bool strided_batched;
};

struct ArgumentBatching {
    SolutionBatchPredicates problem;
    BatchStorage storage;
};

enum class SplitEncoding { Version2, Version3 };

struct HostArgumentPolicy {
    SolutionBatchPredicates solution;
    bool universal_arguments;
    bool supports_device_user_arguments;
    bool supports_pointer_array;
    SplitEncoding split_encoding;
};

enum class ArgumentFormDecision {
    Permitted,
    GroupedModeMismatch,
    StridedPredicateMismatch,
    UniversalArgumentsRequired,
    WrongFormForBatching,
    DeviceUserArgumentsUnsupported,
    PointerArrayUnsupported,
    SplitCountOutOfRange,
};

struct PackedSplitFields {
    std::uint32_t count;
    bool workgroup_round_robin;
    bool coalesced;
    bool non_temporal_a;
    bool non_temporal_b;
};

constexpr std::uint32_t split_count_mask(SplitEncoding encoding) {
    return encoding == SplitEncoding::Version3 ? 0x0fff : 0x3fff;
}

constexpr PackedSplitFields decode_packed_split_fields(std::uint32_t word, SplitEncoding encoding) {
    const bool has_non_temporal_bits = encoding == SplitEncoding::Version3;
    return {word & split_count_mask(encoding),
            (word & 0x4000) != 0,
            (word & 0x8000) != 0,
            has_non_temporal_bits && (word & 0x1000) != 0,
            has_non_temporal_bits && (word & 0x2000) != 0};
}

constexpr ArgumentFormDecision validate_argument_form(ArgumentForm form,
                                                       ArgumentBatching batching,
                                                       std::uint32_t split_count,
                                                       HostArgumentPolicy policy) {
    if(batching.problem.grouped != policy.solution.grouped)
        return ArgumentFormDecision::GroupedModeMismatch;
    if(batching.problem.strided_batched != policy.solution.strided_batched)
        return ArgumentFormDecision::StridedPredicateMismatch;
    if(!policy.universal_arguments)
        return ArgumentFormDecision::UniversalArgumentsRequired;

    if(batching.problem.grouped) {
        if(form != ArgumentForm::GroupedPacked && form != ArgumentForm::External)
            return ArgumentFormDecision::WrongFormForBatching;
        if(form == ArgumentForm::External && !policy.supports_device_user_arguments)
            return ArgumentFormDecision::DeviceUserArgumentsUnsupported;
    } else {
        const auto single_form = batching.storage == BatchStorage::PointerArray
                                 ? ArgumentForm::PointerArray : ArgumentForm::Inline;
        if(form != single_form)
            return ArgumentFormDecision::WrongFormForBatching;
        if(form == ArgumentForm::PointerArray && !policy.supports_pointer_array)
            return ArgumentFormDecision::PointerArrayUnsupported;
    }

    // Validate the split count after the host has resolved an automatic request.
    if(split_count == 0 || split_count > split_count_mask(policy.split_encoding))
        return ArgumentFormDecision::SplitCountOutOfRange;
    return ArgumentFormDecision::Permitted;
}

}
