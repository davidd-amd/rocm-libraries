// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT
// Design experiment only: declarations, not a shipped or implemented API.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace origami_design {
struct bytes { std::uint64_t value; };
struct cycles { double value; };
struct candidate_id { std::uint64_t value; };
struct shape { std::uint64_t m, n, k; };
enum class data_type { bf16, f16, f32 };
enum class transpose { no, yes };
struct gemm_problem {
    shape size;
    std::uint64_t batch;
    transpose a_transpose, b_transpose;
    data_type a, b, c, d, accumulation;
};
struct kernel_description {
    shape tile, matrix_instruction;
    std::uint32_t occupancy;
    bool non_temporal_a, non_temporal_b;
    bool supports_split_reduction;
};
struct candidate { candidate_id id; kernel_description kernel; };
struct hardware_profile {
    std::string id, revision;
    std::uint32_t compute_units;
    bytes l2_capacity, local_memory_capacity;
};
struct execution_limits {
    std::uint32_t requested_cus; // 0 means all profile CUs; normalize once.
    bytes workspace;
};
struct request {
    gemm_problem problem;
    hardware_profile hardware;
    execution_limits limits;
    std::vector<candidate> candidates;
};
enum class error_code {
    invalid_input, unsupported, resource_limit, model_failure
};
struct diagnostic { error_code code; std::string message; };

class normalized_request;
using normalization_result = std::variant<normalized_request, diagnostic>;
normalization_result normalize(const request&);

// Only normalize() constructs this immutable owned snapshot.
class normalized_request {
public:
    const gemm_problem& problem() const;
    const hardware_profile& hardware() const;
    const execution_limits& limits() const;
    const std::vector<candidate>& candidates() const;
    bool non_temporal_a_available() const;
    bool non_temporal_b_available() const;
private:
    struct impl;
    std::shared_ptr<const impl> data_;
    explicit normalized_request(std::shared_ptr<const impl>);
    friend normalization_result normalize(const request&);
};

enum class reduction { none, workspace };
struct launch_plan {
    std::uint64_t grid_workgroups;
    std::uint32_t split;
    reduction reduction_strategy;
    bytes workspace_required;
};
struct launch_options { std::uint32_t maximum_split; };
struct rejected_candidate { candidate_id id; diagnostic reason; };
struct planned_candidate { candidate_id id; kernel_description kernel; launch_plan plan; };
class planned_request;
using planning_result = std::variant<planned_request, diagnostic>;
planning_result propose_plans(const normalized_request&, launch_options);

// Only the planner constructs this; the owned request keeps plan inputs alive.
class planned_request {
public:
    const normalized_request& context() const;
    const std::vector<planned_candidate>& plans() const;
    const std::vector<rejected_candidate>& rejections() const;
private:
    struct impl;
    std::shared_ptr<const impl> data_;
    explicit planned_request(std::shared_ptr<const impl>);
    friend planning_result propose_plans(const normalized_request&, launch_options);
};

using prediction = std::variant<cycles, diagnostic>;
struct predictor {
    std::string model_id, model_revision;
    std::string calibration_id, calibration_revision;
    // Synchronous; rank checks finite nonnegative scores and captures exceptions.
    // Must depend only on explicit inputs and immutable model/calibration state.
    // Captured-state determinism cannot be enforced by std::function.
    std::function<prediction(const normalized_request&, const planned_candidate&)> evaluate;
};
struct ranking_options {
    // Finite [0,1]. Pick each ID's cheapest plan (ties: enumeration order).
    // Exact-cost stable sort, then group c-b <= fraction*b relative to best b.
    // If b==0, group only zeros. Reorder this prefix by original candidate order.
    // Keep the remaining suffix cost-sorted. Not the legacy tie-break policy.
    double near_best_fraction;
};
struct scored_candidate { candidate_id id; launch_plan plan; cycles cost; };
struct rejected_plan { candidate_id id; launch_plan plan; diagnostic reason; };
struct ranking_result {
    std::string model_id, model_revision, hardware_id, hardware_revision;
    std::string calibration_id, calibration_revision;
    std::vector<scored_candidate> ranked; // One winning plan per modeled candidate.
    std::vector<rejected_candidate> candidate_rejections;
    std::vector<rejected_plan> plan_rejections;
};
// Must not mutate prediction inputs or captured model state; exceptions isolated.
using observer = std::function<void(candidate_id, const diagnostic&)>;
// No fallback kernel is manufactured when ranked is empty.
// Request-level errors (e.g. invalid ranking options) use the diagnostic alternative.
using selection_result = std::variant<ranking_result, diagnostic>;
selection_result rank(const planned_request&, const predictor&, ranking_options,
                      const observer& = {});
} // namespace origami_design
