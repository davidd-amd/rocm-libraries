#include <cassert>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <tuple>

struct Tile {
    std::size_t rows;
    std::size_t columns;
    std::size_t depth;
};

struct FixedRequest {
    Tile tile;
    int mapping;
};

struct AutomaticRequest {
    Tile tile;
};

class ResolvedPlan {
public:
    static ResolvedPlan fixed(FixedRequest request) {
        if (request.tile.rows == 0 || request.tile.columns == 0 || request.tile.depth == 0) {
            throw std::invalid_argument("zero tile dimension");
        }
        if (request.mapping != 1 && request.mapping != 4 && request.mapping != 8) {
            throw std::invalid_argument("mapping outside this example's domain");
        }
        return ResolvedPlan(request.tile, request.mapping);
    }

    int mapping() const { return mapping_; }

    auto execution_key() const {
        return std::make_tuple(tile_.rows, tile_.columns, tile_.depth, mapping_);
    }

private:
    ResolvedPlan(Tile tile, int mapping) : tile_(tile), mapping_(mapping) {}
    Tile tile_;
    int mapping_;
};

template<class ChooseMapping>
ResolvedPlan prepare(AutomaticRequest request, ChooseMapping choose_mapping) {
    return ResolvedPlan::fixed({request.tile, choose_mapping(request.tile)});
}

double fixture_prediction(const ResolvedPlan& plan) {
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 1)) return 120.0;
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 4)) return 110.0;
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 8)) return 100.0;
    throw std::invalid_argument("plan absent from fixture");
}

int main() {
    const Tile tile{128, 128, 64};
    const auto first = ResolvedPlan::fixed({tile, 1});
    const auto second = ResolvedPlan::fixed({tile, 8});
    assert(first.execution_key() != second.execution_key());
    assert(first.execution_key() == ResolvedPlan::fixed({tile, 1}).execution_key());
    assert(first.mapping() == 1 && second.mapping() == 8);
    assert(fixture_prediction(first) == 120.0 && fixture_prediction(second) == 100.0);
    std::cout << "fixed: mapping=" << first.mapping() << " cost=" << fixture_prediction(first)
              << "; mapping=" << second.mapping() << " cost=" << fixture_prediction(second) << '\n';

    std::size_t planning_calls = 0;
    const auto automatic = prepare(AutomaticRequest{tile}, [&planning_calls](Tile) {
        ++planning_calls;
        return 4;
    });
    assert(fixture_prediction(automatic) == fixture_prediction(automatic));
    assert(automatic.mapping() == 4 && planning_calls == 1);
    std::cout << "automatic: mapping=" << automatic.mapping() << " cost="
              << fixture_prediction(automatic) << " planning_calls=" << planning_calls << '\n';

    for (auto request : {FixedRequest{{0, 128, 64}, 1}, FixedRequest{tile, -4}}) {
        bool rejected = false;
        try {
            ResolvedPlan::fixed(request);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        assert(rejected);
    }
    bool missing = false;
    try {
        fixture_prediction(ResolvedPlan::fixed({{64, 64, 64}, 1}));
    } catch (const std::invalid_argument&) {
        missing = true;
    }
    assert(missing);
    std::cout << "plan identity retains mapping; unsupported fixture inputs are rejected\n";
}
