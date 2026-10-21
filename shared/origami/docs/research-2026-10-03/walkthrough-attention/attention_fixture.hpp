#pragma once

#include "ranking.hpp"

namespace attention_owner {

struct AttentionProblem {
    std::size_t query_length;
    std::size_t kv_length;
    std::size_t query_heads;
    std::size_t kv_heads;
    std::size_t head_dimension;
};

struct AttentionConfig {
    std::size_t query_tile;
    std::size_t kv_tile;
};

struct FixtureEntry {
    AttentionConfig config;
    design_pilot::RelativeCost cost;
};

struct FixtureAttentionEvaluator {
    AttentionProblem problem;
    std::vector<FixtureEntry> table;

    std::optional<design_pilot::RelativeCost> operator()(const AttentionConfig& config) const {
        if (problem.query_length == 0 || problem.kv_length == 0 || problem.query_heads == 0
            || problem.kv_heads == 0 || problem.head_dimension == 0
            || problem.query_heads % problem.kv_heads != 0) {
            return std::nullopt;
        }
        for (const auto& entry : table) {
            if (entry.config.query_tile == config.query_tile
                && entry.config.kv_tile == config.kv_tile) {
                return entry.cost;
            }
        }
        return std::nullopt;
    }
};

struct NearBestLargerQueryTile {
    void operator()(std::vector<design_pilot::Scored<AttentionConfig>>& rows) const {
        design_pilot::LowestCost{}(rows);
        if (rows.empty()) return;
        const double best = rows.front().cost.value;
        const auto end = std::find_if(rows.begin(), rows.end(), [best](const auto& row) {
            return best == 0.0 ? row.cost.value != 0.0
                               : (row.cost.value - best) / best >= 0.01;
        });
        std::stable_sort(rows.begin(), end, [](const auto& left, const auto& right) {
            return left.config.query_tile > right.config.query_tile;
        });
    }
};

}
