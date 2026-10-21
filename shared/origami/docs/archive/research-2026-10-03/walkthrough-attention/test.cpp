#include "attention_fixture.hpp"

#include <cassert>
#include <iostream>
#include <limits>

struct ReductionConfig {
    std::size_t elements_per_block;
};

int main() {
    using namespace design_pilot;
    using namespace attention_owner;

    static_assert(std::is_invocable_v<FixtureAttentionEvaluator, const AttentionConfig&>);
    static_assert(!std::is_invocable_v<FixtureAttentionEvaluator, const ReductionConfig&>);

    const AttentionProblem problem{2048, 2048, 32, 8, 128};
    const FixtureAttentionEvaluator evaluate{
        problem, {{{64, 64}, {100.0}}, {{128, 64}, {100.5}}, {{256, 64}, {103.0}}}};
    std::vector<AttentionConfig> candidates{{64, 64}, {128, 64}, {256, 64}, {32, 32}};
    const auto cheapest = rank_candidates(candidates, evaluate, LowestCost{});
    const auto preferred = rank_candidates(candidates, evaluate, NearBestLargerQueryTile{});
    assert(cheapest.accepted.size() == 3 && cheapest.rejected.size() == 1);
    assert(cheapest.accepted.front().config.query_tile == 64);
    assert(preferred.accepted.front().config.query_tile == 128);
    assert(preferred.accepted.back().config.query_tile == 256);
    assert(preferred.accepted.front().cost.value == 100.5);
    assert(cheapest.rejected.front().input_index == 3);
    assert(cheapest.rejected.front().reason == Rejection::unsupported);

    std::size_t calls = 0;
    auto same_cost = [&calls](const AttentionConfig&) -> std::optional<RelativeCost> {
        ++calls;
        return RelativeCost{10.0};
    };
    const auto tied = rank_candidates(candidates, same_cost, LowestCost{});
    assert(calls == candidates.size());
    for (std::size_t index = 0; index < tied.accepted.size(); ++index) {
        assert(tied.accepted[index].input_index == index);
    }
    candidates.front().query_tile = 999;
    assert(cheapest.accepted.front().config.query_tile == 64);

    const std::vector<AttentionConfig> empty;
    assert(rank_candidates(empty, evaluate, LowestCost{}).accepted.empty());
    const std::vector<AttentionConfig> unknown{{32, 32}};
    const auto rejected = rank_candidates(unknown, evaluate, NearBestLargerQueryTile{});
    assert(rejected.accepted.empty() && rejected.rejected.size() == 1);

    for (double invalid : {std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity(), -1.0}) {
        const auto bad_score = [invalid](const AttentionConfig&) -> std::optional<RelativeCost> {
            return RelativeCost{invalid};
        };
        const auto result = rank_candidates(unknown, bad_score, LowestCost{});
        assert(result.accepted.empty());
        assert(result.rejected.front().reason == Rejection::invalid_score);
    }

    const FixtureAttentionEvaluator boundary{
        problem, {{{64, 64}, {100.0}}, {{128, 64}, {101.0}}}};
    const std::vector<AttentionConfig> pair{{64, 64}, {128, 64}};
    assert(rank_candidates(pair, boundary, NearBestLargerQueryTile{})
               .accepted.front().config.query_tile == 64);
    const FixtureAttentionEvaluator zero{
        problem, {{{64, 64}, {0.0}}, {{128, 64}, {0.0}}}};
    assert(rank_candidates(pair, zero, NearBestLargerQueryTile{})
               .accepted.front().config.query_tile == 128);
    auto unsupported_problem = evaluate;
    unsupported_problem.problem.kv_heads = 0;
    assert(!unsupported_problem(pair.front()));

    const std::vector<ReductionConfig> reductions{{256}, {512}};
    const auto fixture_reduction = [](const ReductionConfig& config) -> std::optional<RelativeCost> {
        return RelativeCost{config.elements_per_block == 256 ? 7.0 : 5.0};
    };
    const auto reduction_ranking = rank_candidates(reductions, fixture_reduction, LowestCost{});
    assert(reduction_ranking.accepted.front().config.elements_per_block == 512);
    std::cout << "PASS: typed extension, policy replacement, stable ties, one evaluation per candidate, "
                 "owned results, empty/all-rejected, invalid scores, band boundary, zero cost, "
                 "unsupported problem\n";
}
