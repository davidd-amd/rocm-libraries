// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "probe.hpp"
#include "register-allocation.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <array>
#include <stdexcept>
#include <type_traits>

namespace codegen = tensilelite::codegen;

namespace {
using codegen::register_role;
using codegen::register_bank;
using codegen::allocate_registers;
constexpr codegen::register_limits limits{102, 128, 128};

void require_rejection(const auto& run, std::initializer_list<std::string_view> fragments) {
    try {
        run();
        FAIL("Expected register allocation to reject the request");
    } catch (const std::invalid_argument& error) {
        const std::string_view message=error.what();
        CAPTURE(message);
        for (const auto fragment:fragments) {
            CAPTURE(fragment);
            REQUIRE(message.find(fragment)!=std::string_view::npos);
        }
    }
}

}

TEST_CASE("Register operands preserve trivial value properties", "[isolated-unit][register_operand]") {
    using codegen::make_scalar_register_operand;
    using codegen::make_vector_register_operand;
    using codegen::register_count;
    using codegen::register_index;
    using codegen::register_operand;

    STATIC_REQUIRE(std::is_trivial_v<register_index>);
    STATIC_REQUIRE(std::is_trivially_copyable_v<register_index>);
    STATIC_REQUIRE(std::is_standard_layout_v<register_index>);
    STATIC_REQUIRE(sizeof(register_index) == sizeof(unsigned));
    STATIC_REQUIRE(alignof(register_index) == alignof(unsigned));

    STATIC_REQUIRE(std::is_trivial_v<register_count>);
    STATIC_REQUIRE(std::is_trivially_copyable_v<register_count>);
    STATIC_REQUIRE(std::is_standard_layout_v<register_count>);
    STATIC_REQUIRE(sizeof(register_count) == sizeof(unsigned));
    STATIC_REQUIRE(alignof(register_count) == alignof(unsigned));

    STATIC_REQUIRE(std::is_trivially_copyable_v<register_operand>);
    STATIC_REQUIRE(std::is_standard_layout_v<register_operand>);
    STATIC_REQUIRE(register_operand{}.width == 1);

    using scalar_factory = decltype(&make_scalar_register_operand);
    using vector_factory = decltype(&make_vector_register_operand);
    STATIC_REQUIRE_FALSE(std::is_invocable_v<scalar_factory, unsigned, unsigned>);
    STATIC_REQUIRE_FALSE(std::is_invocable_v<vector_factory, unsigned, unsigned>);
    STATIC_REQUIRE_FALSE(std::is_invocable_v<scalar_factory, register_count, register_index>);
    STATIC_REQUIRE_FALSE(std::is_invocable_v<vector_factory, register_count, register_index>);

    SECTION("A scalar operand defaults to one register") {
        const auto operand = make_scalar_register_operand(register_index{28});
        CHECK(operand.bank == codegen::operand_bank::scalar);
        CHECK(operand.first == 28);
        CHECK(operand.width == 1);
    }

    SECTION("A vector operand uses the supplied range") {
        const auto operand = make_vector_register_operand(register_index{40}, register_count{4});
        CHECK(operand.bank == codegen::operand_bank::vector);
        CHECK(operand.first == 40);
        CHECK(operand.width == 4);
    }
}

SCENARIO("A scalar register can be reused only after its last read", "[isolated-unit][register-allocation][liveness]") {
    GIVEN("a value in s80 is live through instruction 30") {
        constexpr register_role decoded_argument{
            "decoded_argument_form", register_bank::sgpr, 1, 1, {10, 30}, 80};

        WHEN("another value requests s80 at instruction 29") {
            constexpr std::array roles{
                decoded_argument, register_role{"temporary", register_bank::sgpr, 1, 1, {29, 33}, 80}};

            THEN("the allocator reports an overlap at instructions 29 and 30") {
                REQUIRE_THROWS_MATCHES(
                    allocate_registers(roles, limits), std::invalid_argument,
                    Catch::Matchers::Message(
                        "temporary conflicts with decoded_argument_form at s80 during points 29–30"));
            }
        }

        WHEN("another value requests s80 at instruction 30") {
            constexpr std::array roles{
                decoded_argument, register_role{"temporary", register_bank::sgpr, 1, 1, {30, 34}, 80}};

            THEN("the allocator rejects the overlap at instruction 30") {
                REQUIRE_THROWS_MATCHES(
                    allocate_registers(roles, limits), std::invalid_argument,
                    Catch::Matchers::Message(
                        "temporary conflicts with decoded_argument_form at s80 during points 30–30"));
            }
        }

        WHEN("another value requests s80 at instruction 31") {
            constexpr std::array roles{
                decoded_argument, register_role{"temporary", register_bank::sgpr, 1, 1, {31, 35}, 80}};
            const auto result = allocate_registers(roles, limits);

            THEN("both values can share s80") {
                CHECK(result.reg("decoded_argument_form").first == 80);
                CHECK(result.reg("temporary").first == 80);
                CHECK(result.usage().scalar == 81);
                CHECK(result.usage().vector == 0);
                CHECK(result.usage().accumulator_count == 0);
            }
        }
    }
}

TEST_CASE("Register allocation respects occupied and reserved ranges", "[isolated-unit]") {
    constexpr register_role decoded_argument{"decoded_argument_form", register_bank::sgpr, 1, 1, {10, 30}, 80};
    static_assert((codegen::validate_register_request(decoded_argument, limits), true));
    constexpr std::array pair_overlap{decoded_argument, register_role{"pair", register_bank::sgpr, 2, 2, {30, 34}, 80}};
    require_rejection([&]{ allocate_registers(pair_overlap, limits); }, {"decoded_argument_form", "pair", "s80"});
    constexpr std::array reserved{codegen::reserved_range{register_bank::sgpr, 80, 2, {25, 27}}};
    require_rejection([&]{ allocate_registers(std::span(&decoded_argument, 1), limits, {reserved, {}, {}}); },
                      {"decoded_argument_form", "reserved", "s80", "25"});

    constexpr std::array placements{
        register_role{"scratch", register_bank::sgpr, 2, 2, {0, 5}, std::nullopt},
        register_role{"fixed", register_bank::sgpr, 1, 1, {0, 4}, 2}};
    constexpr std::array clobber{codegen::reserved_range{register_bank::sgpr, 0, 1, {5, 5}}};
    const auto result=allocate_registers(placements, limits, {clobber, {}, {}});
    REQUIRE(result.reg("scratch").first==4);
    REQUIRE(result.reg("fixed").first==2);
    REQUIRE(allocate_registers(placements, limits, {clobber, {}, {}}).reg("scratch").first==4);
}

TEST_CASE("Register allocation honors aliases and join constraints", "[isolated-unit]") {
    constexpr std::array roles{
        register_role{"first", register_bank::vgpr, 4, 4, {1, 10}, std::nullopt},
        register_role{"high_pair", register_bank::vgpr, 2, 2, {1, 10}, 10},
        register_role{"incoming", register_bank::sgpr, 1, 1, {1, 5}, 12},
        register_role{"joined", register_bank::sgpr, 1, 1, {5, 8}, std::nullopt}};
    constexpr std::array aliases{codegen::relative_alias{"high_pair", "first", 2}};
    constexpr std::array joins{codegen::join_binding{"incoming", "joined"}};
    const auto result=allocate_registers(roles, limits, {{}, aliases, joins});
    REQUIRE(result.reg("first").first==8);
    REQUIRE(result.reg("high_pair").first==10);
    REQUIRE(result.reg("incoming").first==12);
    REQUIRE(result.reg("joined").first==12);

    auto conflicting=roles;
    conflicting.back().fixed_first=13;
    require_rejection([&]{ allocate_registers(conflicting, limits, {{}, aliases, joins}); },
                      {"incoming", "joined", "conflicting pins"});
    conflicting=roles;
    conflicting.back().live.first_write=4;
    require_rejection([&]{ allocate_registers(conflicting, limits, {{}, aliases, joins}); }, {"invalid join"});
    constexpr std::array outside_alias{codegen::relative_alias{"high_pair", "first", 3}};
    require_rejection([&]{ allocate_registers(roles, limits, {{}, outside_alias, {}}); }, {"invalid relative alias"});
    constexpr std::array inconsistent{codegen::relative_alias{"high_pair", "first", 2},
                                      codegen::relative_alias{"high_pair", "first", 0}};
    require_rejection([&]{ allocate_registers(roles, limits, {{}, inconsistent, {}}); }, {"inconsistent alias/join"});
}

TEST_CASE("Register allocation rejects invalid register requests", "[isolated-unit][register-allocation][validation]") {
    using Catch::Generators::table;
    const auto& [role, diagnostic] = GENERATE(table<register_role, const char*>({
        {register_role{"alignment", register_bank::sgpr, 2, 2, {0, 3}, 3},
         "misaligned or out-of-bounds pin: alignment"},
        {register_role{"bounds", register_bank::sgpr, 2, 1, {0, 3}, 101},
         "misaligned or out-of-bounds pin: bounds"},
        {register_role{"zero width", register_bank::sgpr, 0, 1, {0, 3}, 0},
         "invalid register role: zero width"},
        {register_role{"backwards interval", register_bank::sgpr, 1, 1, {3, 0}, 0},
         "invalid register role: backwards interval"},
        {register_role{"unknown bank", static_cast<register_bank>(17), 1, 1, {0, 1}, 0},
         "unknown register bank"},
    }));
    CAPTURE(role.name);

    REQUIRE_THROWS_MATCHES(
        allocate_registers(std::span(&role, 1), limits), std::invalid_argument,
        Catch::Matchers::Message(diagnostic));
}

TEST_CASE("An aligned allocation can end exactly at the register limit", "[register-allocation][isolated-unit]") {
    constexpr std::array roles{
        register_role{"pinned", register_bank::sgpr, 4, 4, {0, 3}, 0},
        register_role{"scratch", register_bank::sgpr, 2, 2, {2, 4}, std::nullopt},
    };
    SECTION("The last aligned pair fits when both registers are available") {
        const auto allocation = allocate_registers(roles, {6, 0, 0});
        const auto scratch = allocation.reg("scratch");
        CHECK(scratch.bank == codegen::operand_bank::scalar);
        CHECK(scratch.first == 4);
        CHECK(scratch.width == 2);
        CHECK(allocation.usage().scalar == 6);
    }
    SECTION("One fewer register exhausts the available range") {
        REQUIRE_THROWS_MATCHES(allocate_registers(roles, {5, 0, 0}), std::invalid_argument,
            Catch::Matchers::Message("no register range available for scratch"));
    }
}

TEST_CASE("Register constraints require uniquely declared role names", "[register-allocation][isolated-unit]") {
    constexpr std::array roles{
        register_role{"part", register_bank::sgpr, 1, 1, {0, 1}, std::nullopt},
    };

    SECTION("A name must be unique even across different register banks") {
        constexpr std::array duplicate{
            roles.front(), register_role{"part", register_bank::vgpr, 1, 1, {3, 4}, std::nullopt},
        };
        REQUIRE_THROWS_MATCHES(allocate_registers(duplicate, limits), std::invalid_argument,
            Catch::Matchers::Message("duplicate register role: part"));
    }
    SECTION("An alias cannot use an undeclared base role") {
        constexpr std::array aliases{codegen::relative_alias{"part", "missing_base", 0}};
        REQUIRE_THROWS_MATCHES(allocate_registers(roles, limits, {{}, aliases, {}}), std::invalid_argument,
            Catch::Matchers::Message("unknown register role in constraint: missing_base"));
    }
    SECTION("A join cannot use an undeclared destination role") {
        constexpr std::array joins{codegen::join_binding{"part", "missing_join"}};
        REQUIRE_THROWS_MATCHES(allocate_registers(roles, limits, {{}, {}, joins}), std::invalid_argument,
            Catch::Matchers::Message("unknown register role in constraint: missing_join"));
    }
}

TEST_CASE("Allocation exposes banks and resource high water marks by role", "[isolated-unit][register-allocation]") {
    const std::array roles{
        register_role{"lane", register_bank::vgpr, 2, 1, {0, 1}, 7},
        register_role{"scalar", register_bank::sgpr, 2, 2, {0, 1}, 4},
        register_role{"accumulator", register_bank::agpr, 4, 4, {0, 1}, 8}
    };
    const auto allocation=allocate_registers(roles, limits);

    SECTION("Request order is preserved for numeric access across banks") {
        const auto lane=allocation.reg(std::size_t{0});
        REQUIRE(lane.bank==codegen::operand_bank::vector);
        REQUIRE(lane.first==7);
        REQUIRE(lane.width==2);
        const auto scalar=allocation.reg(std::size_t{1});
        REQUIRE(scalar.bank==codegen::operand_bank::scalar);
        REQUIRE(scalar.first==4);
        const auto accumulator=allocation.accumulator(std::size_t{2});
        REQUIRE(accumulator.first==8);
        REQUIRE(accumulator.width==4);
    }
    SECTION("An accumulator name selects its own range and cannot resolve another bank") {
        const auto accumulator=allocation.accumulator("accumulator");
        REQUIRE(accumulator.first==8);
        REQUIRE(accumulator.width==4);
        REQUIRE_THROWS_MATCHES(allocation.accumulator("lane"), std::invalid_argument,
            Catch::Matchers::Message("expected an accumulator register"));
    }
    SECTION("Resource sizes include holes and align the accumulator offset") {
        const auto usage=allocation.usage();
        REQUIRE(usage.scalar==6);
        REQUIRE(usage.vector==9);
        REQUIRE(usage.accumulator_count==12);
        REQUIRE(usage.accumulator_offset==12);
    }
    SECTION("An index cannot select a role in the wrong bank") {
        REQUIRE_THROWS_MATCHES(allocation.accumulator(std::size_t{0}), std::invalid_argument,
            Catch::Matchers::Message("expected an accumulator register"));
        REQUIRE_THROWS_MATCHES(allocation.reg(std::size_t{2}), std::invalid_argument,
            Catch::Matchers::Message("expected a scalar or vector register"));
    }
    SECTION("The first index after the last role is rejected") {
        REQUIRE_THROWS_AS(allocation.reg(roles.size()), std::out_of_range);
        REQUIRE_THROWS_AS(allocation.accumulator(roles.size()), std::out_of_range);
    }
}

TEST_CASE("Conflicts identify the register bank and overlapping registers", "[isolated-unit][register-allocation]") {
    auto roles=std::array{
        register_role{"producer", register_bank::vgpr, 4, 1, {0, 2}, 4},
        register_role{"consumer", register_bank::vgpr, 4, 1, {2, 3}, 6}
    };
    SECTION("Overlapping vector pins report the vector range") {
        require_rejection([&] { (void)allocate_registers(roles, limits); }, {"producer", "consumer", "v6:7"});
    }
    SECTION("Overlapping accumulator pins report the accumulator range") {
        roles[0].bank=roles[1].bank=register_bank::agpr;
        require_rejection([&] { (void)allocate_registers(roles, limits); }, {"producer", "consumer", "acc6:7"});
    }
}

TEST_CASE("The allocator accepts the prototype bank bound but rejects a larger bank", "[isolated-unit][register-allocation]") {
    constexpr auto bound=codegen::prototype_register_bound;
    const std::array roles{register_role{"last_vector", register_bank::vgpr, 1, 1, {0, 0}, bound-1}};
    REQUIRE(allocate_registers(roles, {0, bound, 0}).reg("last_vector").first==bound-1);
    REQUIRE_THROWS_MATCHES(allocate_registers(roles, (codegen::register_limits{0, bound+1, 0})),
        std::invalid_argument, Catch::Matchers::Message("register limits exceed the prototype register bound"));
}

TEST_CASE("Probe register bindings drive assembly and declared resources", "[integration]") {
    constexpr auto mode=codegen::compute_probe_mode::batched;
    constexpr auto wave=codegen::wavefront_size::wave64;
    constexpr auto slots=tensilelite::app::k0_compute_probe_argument_slots;
    const auto reference=codegen::reference_probe_register_pins(mode);
    auto reordered=slots;
    std::reverse(reordered.begin(), reordered.end());
    std::ostringstream reference_assembly, reordered_assembly;
    reference_assembly<<codegen::build_compute_probe(mode, slots, reference, wave).body;
    reordered_assembly<<codegen::build_compute_probe(mode, reordered, reference, wave).body;
    REQUIRE(reference_assembly.str()==reordered_assembly.str());

    auto pins=std::vector(reference.begin(), reference.end());
    using probe_role_id=codegen::probe_register_role;
    const auto pin=[&](probe_role_id role, unsigned first) {
        for (auto& value:pins)
            if (value.role==role) value.first=first;
    };
    pin(probe_role_id::accumulators, 4);
    pin(probe_role_id::decoded_argument_form, 84);
    pin(probe_role_id::split_count_scratch, 85);
    pin(probe_role_id::reduction_index, 84);
    const auto probe=codegen::build_compute_probe(mode, slots, pins, wave);
    std::ostringstream text;
    text<<probe.body;
    const auto assembly=text.str();
    REQUIRE(assembly.find("s_lshr_b32 s84, s52, 30\n")!=std::string::npos);
    const auto last_read=assembly.find("s_cmp_eq_u32 s84, 3\n  s_cbranch_scc0 batch_strided");
    const auto reuse=assembly.find("s_mov_b32 s84, 0");
    REQUIRE(last_read!=std::string::npos);
    REQUIRE(reuse!=std::string::npos);
    REQUIRE(last_read<reuse);
    REQUIRE(assembly.find("v_accvgpr_write_b32 acc4, 0")!=std::string::npos);
    REQUIRE(assembly.find("v_accvgpr_read_b32 v24, acc4")!=std::string::npos);
    REQUIRE(probe.usage.accumulator_count==8);
    REQUIRE(probe.usage.accumulator_offset==32);
    std::ostringstream kernel;
    codegen::declarations(kernel, probe.symbol, probe.body, tensilelite::app::k0_launch_argument_layout, probe.usage);
    REQUIRE(kernel.str().find(".agpr_count: 8\n")!=std::string::npos);
    REQUIRE(kernel.str().find(".amdhsa_next_free_vgpr 40\n")!=std::string::npos);

    pin(probe_role_id::split_count_scratch, 84);
    require_rejection([&]{ codegen::build_compute_probe(mode, slots, pins, wave); },
                      {"decoded_argument_form", "split_count_scratch", "s84", "41"});
    pin(probe_role_id::split_count_scratch, 85);
    pin(probe_role_id::reduction_index, 68);
    pin(probe_role_id::size_m, 84);
    require_rejection([&]{ codegen::build_compute_probe(mode, slots, pins, wave); },
                      {"size_m", "decoded_argument_form", "s84", "35"});
    const auto first=codegen::build_compute_probe(mode, slots, {}, wave);
    const auto next=codegen::build_compute_probe(mode, slots, {}, wave);
    std::ostringstream first_text, next_text;
    first_text<<first.body;
    next_text<<next.body;
    REQUIRE(first_text.str()==next_text.str());
    REQUIRE(first.usage.scalar<probe.usage.scalar);
}
