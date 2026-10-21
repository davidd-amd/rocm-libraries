#include "bindings.hpp"

#include <array>
#include <cassert>
#include <iostream>
#include <limits>

int main() {
    using namespace binding_example;
    using Checked = double (*)(const Request&);
    const std::array<Checked, 8> variants{{
        checked_evaluate<BindingMatrix<0>>, checked_evaluate<BindingMatrix<1>>,
        checked_evaluate<BindingMatrix<2>>, checked_evaluate<BindingMatrix<3>>,
        checked_evaluate<BindingMatrix<4>>, checked_evaluate<BindingMatrix<5>>,
        checked_evaluate<BindingMatrix<6>>, checked_evaluate<BindingMatrix<7>>,
    }};
    std::size_t requests = 0;
    for (double instruction : {0.0, 10.0, 12.0})
        for (std::size_t count : {0u, 8u, 16u})
            for (bool overlap : {false, true})
                for (double conversion : {0.0, 2.0})
                    for (double memory : {0.0, 60.0, 100.0})
                        for (std::size_t iterations : {0u, 1u, 4u})
                            for (double penalty : {1.0, 1.25})
                                for (double scale : {0.5, 1.0}) {
                                    const Request request{{instruction}, {count, overlap, conversion},
                                                          {memory, iterations, penalty, scale}};
                                    const double expected = BindingMatrix<0>::evaluate(request);
                                    for (auto evaluate : variants) assert(evaluate(request) == expected);
                                    assert(evaluate_prepared(prepare(request), request.problem) == expected);
                                    ++requests;
                                }
    assert(requests == 1296);
    const Request request{{10.0}, {8, true, 0.0}, {100.0, 4, 1.0, 1.0}};
    static_assert(BindingMatrix<7>::evaluate(Request{}) == 400.0);
    assert(BindingMatrix<7>::accepts(request));
    auto changed = request;
    changed.hardware.instruction_cycles = 20.0;
    assert(!BindingMatrix<7>::accepts(changed));
    assert(checked_evaluate<BindingMatrix<7>>(changed) == 640.0);
    changed = request;
    changed.config.overlap = false;
    assert(checked_evaluate<BindingMatrix<7>>(changed) == 720.0);
    changed = request;
    changed.problem.memory_cycles = 60.0;
    assert(checked_evaluate<BindingMatrix<7>>(changed) == 320.0);
    for (double invalid : {-1.0, std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()}) {
        changed = request;
        changed.hardware.instruction_cycles = invalid;
        bool rejected = false;
        try { checked_evaluate<BindingMatrix<7>>(changed); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    const auto prepared = prepare(request);
    std::cout << "binding_combinations=8 parity_requests=" << requests << '\n';
    std::cout << "changed hardware/config/problem: specialized requests fall back to runtime\n";
    std::cout << "prepared phase=" << evaluate_prepared(prepared, request.problem)
              << " cached result=" << prepared.cached_result << '\n';
}
