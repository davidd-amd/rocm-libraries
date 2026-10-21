#include "attention_fixture.hpp"

#include <iostream>

int main() {
    using attention_owner::AttentionConfig;
    using attention_owner::AttentionProblem;
    using attention_owner::FixtureAttentionEvaluator;
    using attention_owner::NearBestLargerQueryTile;
    using design_pilot::LowestCost;
    using design_pilot::rank_candidates;

    const AttentionProblem problem{2048, 2048, 32, 8, 128};
    const std::vector<AttentionConfig> candidates{{64, 64}, {128, 64}, {256, 64}, {32, 32}};
    const FixtureAttentionEvaluator evaluate{
        problem, {{{64, 64}, {100.0}}, {{128, 64}, {100.5}}, {{256, 64}, {103.0}}}};

    const auto cheapest = rank_candidates(candidates, evaluate, LowestCost{});
    const auto near_best = rank_candidates(candidates, evaluate, NearBestLargerQueryTile{});

    const auto print = [](const char* name, const auto& ranking) {
        std::cout << name << ':';
        for (const auto& row : ranking.accepted) {
            std::cout << ' ' << row.config.query_tile << '@' << row.cost.value;
        }
        std::cout << " | rejected=" << ranking.rejected.size() << '\n';
    };
    print("lowest cost", cheapest);
    print("near-best larger query tile", near_best);
}
