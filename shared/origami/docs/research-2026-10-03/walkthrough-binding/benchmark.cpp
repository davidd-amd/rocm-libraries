#include "bindings.hpp"

#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using namespace binding_example;
using Batch = double (*)(const Request*, std::size_t, const Prepared*);

extern "C" {
double batch_0(const Request*, std::size_t, const Prepared*);
double batch_1(const Request*, std::size_t, const Prepared*);
double batch_2(const Request*, std::size_t, const Prepared*);
double batch_3(const Request*, std::size_t, const Prepared*);
double batch_4(const Request*, std::size_t, const Prepared*);
double batch_5(const Request*, std::size_t, const Prepared*);
double batch_6(const Request*, std::size_t, const Prepared*);
double batch_7(const Request*, std::size_t, const Prepared*);
double batch_8(const Request*, std::size_t, const Prepared*);
double batch_9(const Request*, std::size_t, const Prepared*);
}

volatile double consumed = 0.0;

int main(int argc, char** argv) {
    const std::size_t repeats = argc > 1 ? std::stoul(argv[1]) : 8192;
    const std::size_t rounds = argc > 2 ? std::stoul(argv[2]) : 9;
    if (repeats == 0 || rounds == 0) return 2;
    const std::array<Batch, 10> functions{{batch_0, batch_1, batch_2, batch_3, batch_4,
                                         batch_5, batch_6, batch_7, batch_8, batch_9}};
    const std::array<const char*, 10> names{{"RRR", "RRS", "RSR", "RSS", "SRR", "SRS", "SSR", "SSS",
                                          "prepared_runtime", "cached_runtime"}};
    std::mt19937 random(20261003);
    std::cout << "scenario,variant,round,ns_per_evaluation,checksum\n" << std::setprecision(17);
    for (bool varying : {true, false}) {
        std::vector<Request> requests(256, Request{{10.0}, {8, true, 0.0}, {100.0, 4, 1.0, 1.0}});
        if (varying) {
            for (std::size_t index = 0; index < requests.size(); ++index) {
                requests[index].problem = {64.0 + static_cast<double>(index % 65), 1 + index % 7,
                                          1.0 + static_cast<double>(index % 4) * 0.125,
                                          0.5 + static_cast<double>(index % 3) * 0.25};
            }
        }
        for (const auto& request : requests) validate(request);
        const auto prepared = prepare(requests.front());
        const double expected = batch_0(requests.data(), requests.size(), &prepared);
        std::vector<std::size_t> order;
        for (std::size_t variant = 0; variant < functions.size(); ++variant) {
            if (varying && ((variant < 8 && (variant & 1) != 0) || variant == 9)) continue;
            if (functions[variant](requests.data(), requests.size(), &prepared) != expected) return 3;
            order.push_back(variant);
            for (std::size_t warmup = 0; warmup < 32; ++warmup) {
                consumed = functions[variant](requests.data(), requests.size(), &prepared);
            }
        }
        for (std::size_t round = 0; round < rounds; ++round) {
            std::shuffle(order.begin(), order.end(), random);
            for (auto variant : order) {
                double checksum = 0.0;
                const auto begin = std::chrono::steady_clock::now();
                for (std::size_t repetition = 0; repetition < repeats; ++repetition) {
                    checksum += functions[variant](requests.data(), requests.size(), &prepared);
                }
                const auto end = std::chrono::steady_clock::now();
                consumed = checksum;
                const double ns = std::chrono::duration<double, std::nano>(end - begin).count();
                std::cout << (varying ? "varying_problem" : "fixed_problem") << ',' << names[variant]
                          << ',' << round << ',' << ns / static_cast<double>(repeats * requests.size())
                          << ',' << checksum << '\n';
            }
        }
    }
}
