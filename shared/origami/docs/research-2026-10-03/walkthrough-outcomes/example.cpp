#include <cassert>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>
#include <optional>
#include <variant>
#include <vector>

struct Cycles {
    double value;
};

struct Estimate {
    Cycles cost;
};

enum class CannotEstimate { capacity, unsupported, invalid_number };
using Evaluation = std::variant<Estimate, CannotEstimate>;

enum class SelectionRule { allow, exclude_by_policy };

struct CandidateReport {
    std::size_t id;
    Evaluation evaluation;
    SelectionRule selection;
};

Evaluation estimate_cycles(double value) {
    if (!std::isfinite(value) || value < 0.0) {
        return CannotEstimate::invalid_number;
    }
    return Estimate{Cycles{value}};
}

std::optional<std::size_t> choose_lowest(const std::vector<CandidateReport>& reports) {
    const CandidateReport* best = nullptr;
    for (const auto& report : reports) {
        const auto* estimate = std::get_if<Estimate>(&report.evaluation);
        if (!estimate || report.selection != SelectionRule::allow) continue;
        if (!best || estimate->cost.value < std::get<Estimate>(best->evaluation).cost.value) {
            best = &report;
        }
    }
    return best ? std::optional<std::size_t>{best->id} : std::nullopt;
}

int main() {
    std::vector<CandidateReport> reports{
        {10, estimate_cycles(100.0), SelectionRule::allow},
        {20, estimate_cycles(90.0), SelectionRule::exclude_by_policy},
        {30, CannotEstimate::capacity, SelectionRule::allow},
        {40, CannotEstimate::unsupported, SelectionRule::allow},
    };
    assert(choose_lowest(reports) == 10);
    assert(std::get<Estimate>(reports[1].evaluation).cost.value == 90.0);
    assert(std::get<CannotEstimate>(reports[2].evaluation) == CannotEstimate::capacity);
    assert(std::get<CannotEstimate>(reports[3].evaluation) == CannotEstimate::unsupported);
    std::cout << "policy enabled: selected=" << *choose_lowest(reports)
              << " excluded_cost=" << std::get<Estimate>(reports[1].evaluation).cost.value << '\n';

    reports[1].selection = SelectionRule::allow;
    assert(choose_lowest(reports) == 20);
    std::cout << "policy disabled: selected=" << *choose_lowest(reports) << '\n';

    const std::vector<CandidateReport> unavailable{
        {30, CannotEstimate::capacity, SelectionRule::allow},
        {40, CannotEstimate::unsupported, SelectionRule::allow},
    };
    assert(!choose_lowest(unavailable));
    assert(!choose_lowest({}));
    assert(choose_lowest({{10, estimate_cycles(0.0), SelectionRule::allow},
                          {20, estimate_cycles(0.0), SelectionRule::allow}}) == 10);
    for (double value : {-1.0, std::numeric_limits<double>::quiet_NaN(),
                          std::numeric_limits<double>::infinity()}) {
        assert(std::get<CannotEstimate>(estimate_cycles(value)) == CannotEstimate::invalid_number);
    }
    std::cout << "all unavailable: no selection; capacity and unsupported remain distinct\n";
}
