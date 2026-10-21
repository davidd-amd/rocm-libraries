#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <type_traits>
#include <vector>

namespace design_pilot {

struct RelativeCost {
    double value;
};

template<class Config>
struct Scored {
    Config config;
    RelativeCost cost;
    std::size_t input_index;
};

enum class Rejection { unsupported, invalid_score };

struct Rejected {
    std::size_t input_index;
    Rejection reason;
};

template<class Config>
struct Ranking {
    std::vector<Scored<Config>> accepted;
    std::vector<Rejected> rejected;
};

struct LowestCost {
    template<class Config>
    void operator()(std::vector<Scored<Config>>& rows) const {
        std::stable_sort(rows.begin(), rows.end(), [](const auto& left, const auto& right) {
            return left.cost.value < right.cost.value;
        });
    }
};

template<class Config, class Evaluate, class Order>
Ranking<Config> rank_candidates(const std::vector<Config>& configs,
                                Evaluate evaluate, Order order) {
    static_assert(std::is_same_v<std::invoke_result_t<Evaluate&, const Config&>,
                                 std::optional<RelativeCost>>);
    Ranking<Config> result;
    result.accepted.reserve(configs.size());
    result.rejected.reserve(configs.size());
    for (std::size_t index = 0; index < configs.size(); ++index) {
        const auto cost = std::invoke(evaluate, configs[index]);
        if (!cost) {
            result.rejected.push_back({index, Rejection::unsupported});
        } else if (!std::isfinite(cost->value) || cost->value < 0.0) {
            result.rejected.push_back({index, Rejection::invalid_score});
        } else {
            result.accepted.push_back({configs[index], *cost, index});
        }
    }
    std::invoke(order, result.accepted);
    return result;
}

}
