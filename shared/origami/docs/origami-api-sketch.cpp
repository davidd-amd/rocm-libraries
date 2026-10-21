// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT
// Compile-only caller. Constants below illustrate dispatch, not a performance model.
#include "origami-api-sketch.hpp"
#include <type_traits>

namespace od = origami_design;
static_assert(!std::is_default_constructible<od::normalized_request>::value,
              "A request must pass normalization");
static_assert(!std::is_default_constructible<od::planned_request>::value,
              "Plans must pass the planner boundary");
static_assert(!std::is_convertible<od::bytes, od::cycles>::value,
              "Capacity and latency have distinct units");

od::selection_result demonstrate_selection()
{
    od::request input{
        {{1024, 1024, 4096}, 1, od::transpose::yes, od::transpose::no,
         od::data_type::bf16, od::data_type::bf16, od::data_type::bf16,
         od::data_type::bf16, od::data_type::f32},
        {"illustrative-profile", "1", 304, {256 * 1024 * 1024}, {64 * 1024}},
        {0, {16 * 1024 * 1024}},
        {{{17}, {{64, 64, 64}, {16, 16, 16}, 4, false, false, true}}}
    };
    auto normalized = od::normalize(input);
    if (auto* error = std::get_if<od::diagnostic>(&normalized)) return *error;
    auto planned = od::propose_plans(std::get<od::normalized_request>(normalized), {2});
    if (auto* error = std::get_if<od::diagnostic>(&planned)) return *error;

    od::predictor illustrative_model{
        "illustrative-constant-model", "1", "illustrative-calibration", "1",
        [](const od::normalized_request&, const od::planned_candidate& candidate)
            -> od::prediction {
            return od::cycles{candidate.plan.split == 2 ? 95.0 : 120.0};
        }
    };
    return od::rank(std::get<od::planned_request>(planned), illustrative_model, {0.0});
}
