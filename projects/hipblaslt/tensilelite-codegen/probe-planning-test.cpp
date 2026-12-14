// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "probe-planning.hpp"
#include "app/k0-compute-probe-bindings.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace c = tensilelite::codegen;
using Catch::Matchers::Message;

TEST_CASE("Probe register plans preserve ABI pins and accept available guard registers",
          "[isolated-unit][probe-planning]") {
    using enum c::probe_register_role;
    using enum c::compute_probe_mode;
    const auto reg = [](c::probe_register_role role, const c::register_allocation& plan) {
        return plan.reg(static_cast<std::size_t>(role));
    };

    SECTION("Caller pins can move an ordinary argument without moving the launch registers") {
        const std::array pins{c::probe_register_pin{size_m, 20},
                              c::probe_register_pin{kernarg, 0}};
        const auto plan = c::plan_probe_registers(compute, pins);
        CHECK(reg(size_m, plan).first == 20);
        CHECK(reg(kernarg, plan).first == 0);
        CHECK(reg(kernarg, plan).width == 2);
        CHECK(reg(workgroup_x, plan).first == 2);
        CHECK(reg(workgroup_y, plan).first == 3);
        CHECK(reg(batch, plan).first == 4);
        CHECK(reg(lane_serial, plan).bank == c::operand_bank::vector);
        CHECK(reg(lane_serial, plan).first == 0);
    }
    SECTION("Guard pins can use both endpoints and interior registers") {
        const auto [decode, split] = GENERATE(std::pair{80u, 101u}, std::pair{84u, 85u});
        const c::batched_probe_registers guards{
            c::make_scalar_register_operand(c::register_index{decode}),
            c::make_scalar_register_operand(c::register_index{split})};
        const auto plan = c::plan_probe_registers(batched, {}, guards);
        CHECK(reg(decoded_argument_form, plan).first == decode);
        CHECK(reg(split_count_scratch, plan).first == split);
        CHECK(reg(decoded_argument_form, plan).width == 1);
    }
}

TEST_CASE("Probe register plans reject pins outside the probe mode or ABI",
          "[isolated-unit][probe-planning]") {
    using enum c::probe_register_role;
    using enum c::compute_probe_mode;
    SECTION("The ordinary probe has no batched guard role") {
        const std::array pins{c::probe_register_pin{decoded_argument_form, 80}};
        REQUIRE_THROWS_MATCHES(c::plan_probe_registers(compute, pins), std::invalid_argument,
                               Message("unknown probe register pin"));
    }
    SECTION("A pin cannot move the launch argument pair") {
        const std::array pins{c::probe_register_pin{kernarg, 2}};
        REQUIRE_THROWS_MATCHES(c::plan_probe_registers(compute, pins), std::invalid_argument,
                               Message("duplicate or incompatible probe register pin: kernarg"));
    }
    SECTION("Even identical caller pins for one role are ambiguous") {
        const std::array pins{c::probe_register_pin{size_m, 20},
                              c::probe_register_pin{size_m, 20}};
        REQUIRE_THROWS_MATCHES(c::plan_probe_registers(compute, pins), std::invalid_argument,
                               Message("duplicate or incompatible probe register pin: size_m"));
    }
    SECTION("First register outside either end of the guard window") {
        const auto first = GENERATE(79u, 102u);
        const c::batched_probe_registers guards{
            c::make_scalar_register_operand(c::register_index{first}),
            c::make_scalar_register_operand(c::register_index{84})};
        REQUIRE_THROWS_MATCHES(c::plan_probe_registers(batched, {}, guards), std::invalid_argument,
                               Message("batched probe guard requires an unreserved gfx950 scalar register"));
    }
    SECTION("A vector register cannot hold a scalar guard") {
        const c::batched_probe_registers guards{
            c::make_vector_register_operand(c::register_index{82}),
            c::make_scalar_register_operand(c::register_index{84})};
        REQUIRE_THROWS_MATCHES(c::plan_probe_registers(batched, {}, guards), std::invalid_argument,
                               Message("guard requires a single scalar register"));
    }
}

TEST_CASE("Probe loads bind launch slots by role instead of caller order",
          "[isolated-unit][probe-planning]") {
    using enum c::probe_register_role;
    auto slots = std::array<c::probe_argument_slot, c::probe_argument_count>{};
    for (unsigned index = 0; index < slots.size(); ++index)
        slots[index] = {static_cast<c::probe_register_role>(index), {{"arg", c::argument_type::u32}, 4*index}};
    slots.front().slot = {{"SizeI", c::argument_type::u32}, 8};
    slots[static_cast<unsigned>(matrix_b)].slot = {{"B", c::argument_type::f16_pointer}, 48};
    slots.back().slot = {{"BatchOffsetB", c::argument_type::u64}, 168};
    const auto plan = c::plan_probe_registers(c::compute_probe_mode::compute,
        c::reference_probe_register_pins(c::compute_probe_mode::compute));

    SECTION("An unordered list retains the first, interior, and last ABI assignments") {
        std::reverse(slots.begin(), slots.end());
        const auto loads = c::bind_probe_arguments(slots, plan);
        CHECK(loads.front().slot.argument.name == "SizeI");
        CHECK(loads.front().slot.offset == 8);
        CHECK(loads.front().destination.first == 20);
        CHECK(loads.front().destination.width == 1);
        const auto& b = loads[static_cast<unsigned>(matrix_b)];
        CHECK(b.slot.argument.type == c::argument_type::f16_pointer);
        CHECK(b.slot.offset == 48);
        CHECK(b.destination.first == 26);
        CHECK(b.destination.width == 2);
        CHECK(loads.back().slot.argument.name == "BatchOffsetB");
        CHECK(loads.back().slot.offset == 168);
        CHECK(loads.back().destination.first == 62);
    }
    SECTION("One missing slot is rejected before indexing") {
        REQUIRE_THROWS_MATCHES(c::bind_probe_arguments(std::span(slots).first(slots.size()-1), plan),
            std::invalid_argument, Message("compute probe requires one slot for each argument role"));
    }
    SECTION("A repeated role would leave another argument unbound") {
        slots.back().role = size_m;
        REQUIRE_THROWS_MATCHES(c::bind_probe_arguments(slots, plan), std::invalid_argument,
                               Message("invalid or repeated probe argument role"));
    }
    SECTION("The first role past the argument boundary is rejected") {
        slots.back().role = kernarg;
        REQUIRE_THROWS_MATCHES(c::bind_probe_arguments(slots, plan), std::invalid_argument,
                               Message("invalid or repeated probe argument role"));
    }
}

TEST_CASE("K0 compute loads follow the launch packet offsets by argument role",
          "[isolated-unit][probe-planning]") {
    namespace app=tensilelite::app;
    using enum c::probe_register_role;
    using Catch::Generators::table;

    auto fields=app::k0_launch_fields;
    const auto field=[&](std::string_view name) -> c::launch_argument& {
        const auto found=std::ranges::find(fields, name, &c::launch_argument::name);
        REQUIRE(found!=fields.end());
        return *found;
    };

    SECTION("The pinned K0 ABI and a packet with fields reordered") {
        // The offsets in the middle column are from the saved K0 kernel metadata.
        const auto [role, pinned, reordered] = GENERATE(table<c::probe_register_role, unsigned, unsigned>({
            {size_m, 16, 20}, {size_n, 20, 16}, {batch_count, 24, 24}, {size_k, 28, 28},
            {matrix_a, 32, 32}, {matrix_b, 40, 40}, {stride_a_m, 48, 48}, {stride_b_k, 56, 56},
            {alpha, 64, 64}, {beta, 68, 68}, {matrix_d, 72, 72}, {matrix_c, 80, 80},
            {stride_d_n, 88, 88}, {stride_c_n, 96, 96}, {scale_alpha, 104, 104}, {bias, 112, 112},
            {bias_type, 120, 120}, {bias_stride, 124, 124}, {activation_alpha, 128, 128},
            {activation_beta, 132, 132}, {activation_type, 136, 136},
            {stride_a_batch, 52, 52}, {stride_b_batch, 60, 60}, {stride_d_batch, 92, 92},
            {stride_c_batch, 100, 100}, {gemm_info, 0, 0}, {kernel_info, 4, 4}, {kernel_info1, 8, 8},
            {workgroup_count, 12, 12}, {batch_offset_d, 140, 140}, {batch_offset_c, 148, 148},
            {batch_offset_a, 156, 164}, {batch_offset_b, 164, 156},
        }));
        const auto use_reordered_packet=GENERATE(false, true);
        if (use_reordered_packet) {
            std::swap(field("SizesFree0"), field("SizesFree1"));
            std::swap(field("batchOffsetA"), field("batchOffsetB"));
        }
        CAPTURE(static_cast<unsigned>(role), use_reordered_packet);
        const auto layout=c::make_packed_launch_argument_layout(fields);
        const auto slots=app::select_k0_compute_probe_argument_slots(layout);
        static_assert(slots.size()==c::probe_argument_count);
        const auto matches=std::ranges::count(slots, role, &c::probe_argument_slot::role);
        REQUIRE(matches==1);
        const auto selected=std::ranges::find(slots, role, &c::probe_argument_slot::role);
        CHECK(selected->slot.offset==(use_reordered_packet ? reordered : pinned));
    }
    SECTION("Missing required fields cannot silently bind a different launch slot") {
        const auto missing=GENERATE(std::string_view{"SizesFree0"}, std::string_view{"batchOffsetB"});
        CAPTURE(missing);
        field(missing).name="unrelated";
        const auto layout=c::make_packed_launch_argument_layout(fields);
        REQUIRE_THROWS_MATCHES(app::select_k0_compute_probe_argument_slots(layout),
                               std::invalid_argument, Message("unknown argument"));
    }
}
