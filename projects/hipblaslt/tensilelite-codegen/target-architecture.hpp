// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <ostream>
#include <stdexcept>
#include <string_view>

namespace tensilelite::codegen {

enum class wavefront_mode { fixed_64, selectable, fixed_32 };
enum class accumulator_file { none, separate, unified };

struct descriptor_capabilities {
    wavefront_mode waves;
    accumulator_file accumulators;
    unsigned scalar_register_limit, vector_register_limit, kernarg_preload_dwords;
};

namespace target_detail {

// Descriptor facts from rocisa's initArchCaps/initRegisterCaps and the
// PreloadKernArgs ISA gate in Solution.py. Preload counts exclude the
// kernarg pointer. The build still has to select a toolchain that supports it.
inline constexpr descriptor_capabilities legacy_wave64{
    wavefront_mode::fixed_64, accumulator_file::none, 102, 256, 0};
inline constexpr descriptor_capabilities split_accumulator_wave64{
    wavefront_mode::fixed_64, accumulator_file::separate, 102, 256, 0};
inline constexpr descriptor_capabilities unified_accumulator_wave64{
    wavefront_mode::fixed_64, accumulator_file::unified, 102, 256, 14};
inline constexpr descriptor_capabilities selectable_wave_size{
    wavefront_mode::selectable, accumulator_file::none, 106, 256, 0};
inline constexpr descriptor_capabilities gfx12_5_descriptor{
    wavefront_mode::fixed_32, accumulator_file::none, 106, 1024, 30};

struct processor {
    std::string_view name;
    const descriptor_capabilities& descriptor;
    bool xnack = false;
};

// Processor names from Common/Architectures.py. Steppings retain their
// identities even when they share these particular descriptor capabilities.
inline constexpr processor processors[]{
    {"gfx803", legacy_wave64},
    {"gfx900", legacy_wave64},
    {"gfx906", legacy_wave64, true},
    {"gfx908", split_accumulator_wave64, true},
    {"gfx90a", unified_accumulator_wave64, true},
    {"gfx942", unified_accumulator_wave64, true},
    {"gfx950", unified_accumulator_wave64, true},
    {"gfx1010", selectable_wave_size},
    {"gfx1011", selectable_wave_size},
    {"gfx1012", selectable_wave_size},
    {"gfx1030", selectable_wave_size},
    {"gfx1100", selectable_wave_size},
    {"gfx1101", selectable_wave_size},
    {"gfx1102", selectable_wave_size},
    {"gfx1103", selectable_wave_size},
    {"gfx1150", selectable_wave_size},
    {"gfx1151", selectable_wave_size},
    {"gfx1152", selectable_wave_size},
    {"gfx1153", selectable_wave_size},
    {"gfx1170", selectable_wave_size},
    {"gfx1171", selectable_wave_size},
    {"gfx1200", selectable_wave_size},
    {"gfx1201", selectable_wave_size},
    {"gfx1250", gfx12_5_descriptor, true},
    {"gfx1250-strict", gfx12_5_descriptor, true},
};

} // namespace target_detail

class amdgpu_target {
public:
    explicit constexpr amdgpu_target(std::string_view target_id) {
        const auto colon = target_id.find(':');
        const auto name = target_id.substr(0, colon);
        processor_ = std::ranges::find(target_detail::processors, name, &target_detail::processor::name);
        if (processor_ == std::ranges::end(target_detail::processors))
            throw std::invalid_argument("unknown AMDGPU processor");
        if (colon == std::string_view::npos)
            return;

        const auto suffix = target_id.substr(colon);
        if (!processor_->xnack || (suffix != ":xnack+" && suffix != ":xnack-"))
            throw std::invalid_argument("unsupported AMDGPU target qualifier");
        // Store a canonical spelling rather than a view into the caller's input.
        suffix_ = suffix == ":xnack+" ? ":xnack+" : ":xnack-";
    }

    constexpr std::string_view processor() const { return processor_->name; }
    constexpr std::string_view suffix() const { return suffix_; }
    constexpr const descriptor_capabilities& descriptor() const { return processor_->descriptor; }

private:
    const target_detail::processor* processor_;
    std::string_view suffix_;
};

inline constexpr amdgpu_target gfx950_target{"gfx950"};

inline constexpr bool supports_wavefront(wavefront_mode mode, unsigned wavefront) {
    return (wavefront == 64 && mode != wavefront_mode::fixed_32)
        || (wavefront == 32 && mode != wavefront_mode::fixed_64);
}

inline void emit_target_directive(std::ostream& out, amdgpu_target target) {
    out << ".amdgcn_target \"amdgcn-amd-amdhsa--" << target.processor() << target.suffix() << "\"\n";
}

} // namespace tensilelite::codegen
