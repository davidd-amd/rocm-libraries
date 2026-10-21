#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <type_traits>

namespace binding_example {

struct Hardware {
    double instruction_cycles;
};

struct Config {
    std::size_t instruction_count;
    bool overlap;
    double conversion_cycles;
};

struct Problem {
    double memory_cycles;
    std::size_t main_iterations;
    double tile_penalty;
    double efficiency_scale;
};

struct Request {
    Hardware hardware;
    Config config;
    Problem problem;
};

constexpr double phase(double compute_cycles, Config config, Problem problem) {
    const double memory = problem.memory_cycles * static_cast<double>(problem.main_iterations);
    const double compute = compute_cycles * static_cast<double>(problem.main_iterations);
    const double effective = compute * problem.tile_penalty;
    double main = config.overlap ? std::max(memory, effective) : memory + effective;
    main *= problem.efficiency_scale;
    main += config.conversion_cycles * static_cast<double>(problem.main_iterations) * problem.tile_penalty;
    return main;
}

template<class Value>
struct Runtime {
    static constexpr Value read(Value supplied) { return supplied; }
    static constexpr bool accepts(Value) { return true; }
};

struct StaticHardware {
    static constexpr Hardware read(Hardware) { return {10.0}; }
    static constexpr bool accepts(Hardware supplied) { return supplied.instruction_cycles == 10.0; }
};

struct StaticConfig {
    static constexpr Config read(Config) { return {8, true, 0.0}; }
    static constexpr bool accepts(Config supplied) {
        return supplied.instruction_count == 8 && supplied.overlap && supplied.conversion_cycles == 0.0;
    }
};

struct StaticProblem {
    static constexpr Problem read(Problem) { return {100.0, 4, 1.0, 1.0}; }
    static constexpr bool accepts(Problem supplied) {
        return supplied.memory_cycles == 100.0 && supplied.main_iterations == 4
               && supplied.tile_penalty == 1.0 && supplied.efficiency_scale == 1.0;
    }
};

template<class HardwareBinding, class ConfigBinding, class ProblemBinding>
struct Evaluator {
    static constexpr bool accepts(const Request& request) {
        return HardwareBinding::accepts(request.hardware) && ConfigBinding::accepts(request.config)
               && ProblemBinding::accepts(request.problem);
    }
    static constexpr double evaluate(const Request& request) {
        const auto hardware = HardwareBinding::read(request.hardware);
        const auto config = ConfigBinding::read(request.config);
        return phase(hardware.instruction_cycles * static_cast<double>(config.instruction_count),
                     config, ProblemBinding::read(request.problem));
    }
};

template<unsigned Mask>
using BindingMatrix = Evaluator<
    std::conditional_t<(Mask & 4) != 0, StaticHardware, Runtime<Hardware>>,
    std::conditional_t<(Mask & 2) != 0, StaticConfig, Runtime<Config>>,
    std::conditional_t<(Mask & 1) != 0, StaticProblem, Runtime<Problem>>>;

inline void validate(const Request& request) {
    for (double value : {request.hardware.instruction_cycles, request.config.conversion_cycles,
                         request.problem.memory_cycles, request.problem.tile_penalty,
                         request.problem.efficiency_scale}) {
        if (!std::isfinite(value) || value < 0.0) throw std::invalid_argument("invalid phase input");
    }
    if (!std::isfinite(BindingMatrix<0>::evaluate(request))) {
        throw std::invalid_argument("phase result overflows");
    }
}

template<class Specialized>
double checked_evaluate(const Request& request) {
    validate(request);
    return Specialized::accepts(request) ? Specialized::evaluate(request)
                                         : BindingMatrix<0>::evaluate(request);
}

struct Prepared {
    Hardware hardware;
    Config config;
    Problem cached_problem;
    double compute_cycles;
    double cached_result;
};

inline Prepared prepare(const Request& request) {
    validate(request);
    const double compute = request.hardware.instruction_cycles
                           * static_cast<double>(request.config.instruction_count);
    return {request.hardware, request.config, request.problem, compute,
            phase(compute, request.config, request.problem)};
}

inline double evaluate_prepared(const Prepared& prepared, Problem problem) {
    return phase(prepared.compute_cycles, prepared.config, problem);
}

}
