#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

struct FixedInputs {
    double instruction_cycles;
    std::size_t instruction_count;
    bool overlap;
    double conversion_cycles;
};

struct PreparedPhase {
    double compute_cycles;
    bool overlap;
    double conversion_cycles;
};

PreparedPhase prepare(FixedInputs fixed) {
    const double compute = fixed.instruction_cycles * static_cast<double>(fixed.instruction_count);
    if (!std::isfinite(compute) || compute < 0.0
        || !std::isfinite(fixed.conversion_cycles) || fixed.conversion_cycles < 0.0) {
        throw std::invalid_argument("invalid fixed phase costs");
    }
    return {compute, fixed.overlap, fixed.conversion_cycles};
}

struct DynamicInputs {
    double memory_cycles;
    std::size_t main_iterations;
    double tile_penalty;
    double efficiency_scale;
};

struct Numeric {
    double constant(double value) const { return value; }
    double add(double left, double right) const { return left + right; }
    double multiply(double left, double right) const { return left * right; }
    double maximum(double left, double right) const { return std::max(left, right); }
};

struct TraceValue {
    double value;
    std::string expression;
};

struct Explain {
    TraceValue constant(double value) const {
        std::ostringstream text;
        text << value;
        return {value, text.str()};
    }
    TraceValue add(TraceValue left, TraceValue right) const {
        return {left.value + right.value, "(" + left.expression + "+" + right.expression + ")"};
    }
    TraceValue multiply(TraceValue left, TraceValue right) const {
        return {left.value * right.value, "(" + left.expression + "*" + right.expression + ")"};
    }
    TraceValue maximum(TraceValue left, TraceValue right) const {
        return {std::max(left.value, right.value), "max(" + left.expression + "," + right.expression + ")"};
    }
};

template<class Algebra>
auto evaluate(const PreparedPhase& fixed, DynamicInputs dynamic, Algebra algebra) {
    if (!std::isfinite(dynamic.memory_cycles) || dynamic.memory_cycles < 0.0
        || !std::isfinite(dynamic.tile_penalty) || dynamic.tile_penalty < 0.0
        || !std::isfinite(dynamic.efficiency_scale) || dynamic.efficiency_scale < 0.0) {
        throw std::invalid_argument("invalid dynamic phase inputs");
    }
    const auto iterations = algebra.constant(static_cast<double>(dynamic.main_iterations));
    const auto penalty = algebra.constant(dynamic.tile_penalty);
    const auto memory = algebra.multiply(algebra.constant(dynamic.memory_cycles), iterations);
    const auto compute = algebra.multiply(
        algebra.multiply(algebra.constant(fixed.compute_cycles), iterations), penalty);
    auto main = fixed.overlap ? algebra.maximum(memory, compute) : algebra.add(memory, compute);
    main = algebra.multiply(main, algebra.constant(dynamic.efficiency_scale));
    return algebra.add(main, algebra.multiply(
        algebra.multiply(algebra.constant(fixed.conversion_cycles), iterations), penalty));
}

double reference(const PreparedPhase& fixed, DynamicInputs dynamic) {
    const double memory = dynamic.memory_cycles * static_cast<double>(dynamic.main_iterations);
    const double compute = fixed.compute_cycles * static_cast<double>(dynamic.main_iterations);
    const double effective = compute * dynamic.tile_penalty;
    double main = fixed.overlap ? std::max(memory, effective) : memory + effective;
    main *= dynamic.efficiency_scale;
    main += fixed.conversion_cycles * static_cast<double>(dynamic.main_iterations) * dynamic.tile_penalty;
    return main;
}

int main() {
    const auto fixed = prepare({10.0, 8, true, 0.0});
    const DynamicInputs dynamic{100.0, 4, 1.0, 1.0};
    const auto trace = evaluate(fixed, dynamic, Explain{});
    const double numeric = evaluate(fixed, dynamic, Numeric{});
    const auto serial = prepare({10.0, 8, false, 0.0});
    assert(numeric == 400.0 && trace.value == numeric);
    assert(evaluate(serial, dynamic, Numeric{}) == 720.0);
    assert(evaluate(fixed, {60.0, 4, 1.0, 1.0}, Numeric{}) == 320.0);
    std::cout << "overlap=" << numeric << " serial=" << evaluate(serial, dynamic, Numeric{})
              << " changed_memory=" << evaluate(fixed, {60.0, 4, 1.0, 1.0}, Numeric{}) << '\n';
    std::cout << "trace=" << trace.expression << '\n';

    std::size_t cases = 0;
    for (double memory : {0.0, 60.0, 100.0})
        for (double compute : {0.0, 80.0, 160.0})
            for (std::size_t iterations : {0u, 1u, 4u})
                for (double penalty : {1.0, 1.25})
                    for (double scale : {0.5, 1.0})
                        for (bool overlap : {false, true})
                            for (double conversion : {0.0, 2.0}) {
                                const auto prepared = prepare({compute, 1, overlap, conversion});
                                const DynamicInputs inputs{memory, iterations, penalty, scale};
                                const double expected = reference(prepared, inputs);
                                assert(evaluate(prepared, inputs, Numeric{}) == expected);
                                assert(evaluate(prepared, inputs, Explain{}).value == expected);
                                ++cases;
                            }
    assert(cases == 432);
    bool rejected = false;
    try {
        evaluate(fixed, {-1.0, 4, 1.0, 1.0}, Numeric{});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
    std::cout << "parity_cases=" << cases << "; numeric and explanation follow the same phase formula\n";
}
