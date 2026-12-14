// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "tensilelite/kernel/launch/split-traversal.hpp"
#include "app/k1-bindings.hpp"
#include "typed-assembly-test-model.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <cstdint>
#include <stdexcept>
#include <type_traits>

namespace {

namespace app = tensilelite::app;
namespace codegen = tensilelite::codegen;
namespace launch = tensilelite::kernel::launch;
using Catch::Matchers::Message;
using tensilelite::test::typed_assembly::check_op;
using tensilelite::test::typed_assembly::check_reg;
using tensilelite::test::typed_assembly::program;
using tensilelite::test::typed_assembly::sgpr;

// The binding carries values only. Its members have default initializers,
// so it need not have a trivial default constructor to copy trivially.
static_assert(std::is_trivially_copyable_v<launch::split_traversal_bindings>);

struct decoded_launch {
    codegen::raw_grid grid;
    codegen::routed_arguments route;
    codegen::batch_address_registers registers;
    launch::split_traversal_bindings bindings;
};

decoded_launch make_decoded_launch() {
    // Supply only the live roles at this stage. The fixture emits no entry
    // or argument loading code before calling the unit under test.
    codegen::kernel_entry_bindings entry{};
    entry.workgroups = {"sgprWorkGroup0", sgpr(2, 3)};
    entry.wgm = {"sgprWGM", sgpr(11)};
    entry.stagger = {"sgprStaggerU", sgpr(10)};
    entry.gsu = {"sgprGSU", sgpr(46)};
    entry.arg_type = {"sgprArgType", sgpr(5)};
    entry.inline_payload = sgpr(24, 22);
    const codegen::raw_grid grid{{}, {"sgprWorkGroup0", sgpr(2)},
                                 {"sgprWorkGroup1", sgpr(3)}, {"sgprWorkGroup2", sgpr(4)}};
    const codegen::register_name tiles_m{"sgprNumWorkGroups0", sgpr(14)};
    const codegen::register_name tiles_n{"sgprNumWorkGroups1", sgpr(15)};
    const auto route = app::k0_ordinary_routed_arguments(entry, codegen::argument_form::inline_arguments);
    const auto registers = app::bind_k1_batch_registers();
    return {grid, route, registers,
        app::bind_k1_split_traversal(entry, route.fields, grid, tiles_m, tiles_n, registers)};
}

} // namespace

TEST_CASE("Split traversal uses the mapped N tile and preserves the batch coordinate",
          "[isolated-unit][split-traversal]") {
    const auto [grid, route, registers, bindings] = make_decoded_launch();
    const auto [partition, batch] = launch::emit_split_traversal(grid, route, bindings, registers);

    check_reg(partition.coordinates.normalized_y.binding.range, grid.y.range);
    check_reg(partition.mapped.x.range, grid.x.range);
    check_reg(partition.mapped.y.range, grid.y.range);
    check_reg(partition.mapped.batch.range, grid.batch.range);
    check_reg(batch.batch_index, grid.batch.range);

    // Mapping must read the requested workgroup factor before interpreting its sign.
    const program mapping(partition.mapped.instructions);
    check_op(mapping.ops.at(mapping.next("s_mov_b32")), "s_mov_b32",
             {bindings.map_registers.factor, bindings.mapping.packed_wgm.range});

    // The N tile spans 16 columns. Store address setup scales the mapped
    // workgroup's N coordinate before it applies the C and D strides.
    const program stores(batch.cd);
    check_op(stores.ops.at(stores.next("s_mul_i32")), "s_mul_i32",
             {registers.store_coordinate, std::int64_t{16}, partition.mapped.y.range});
    check_reg(batch.argument_addresses[2], route.fields.c);
    check_reg(batch.argument_addresses[3], route.fields.d);
}

TEST_CASE("Stagger setup uses the saved loop count for the split",
          "[isolated-unit][split-traversal]") {
    const auto [grid, route, registers, bindings] = make_decoded_launch();
    const auto traversal = launch::emit_split_traversal(grid, route, bindings, registers);
    const auto& loop = traversal.partition.loop;
    const auto& stagger = traversal.partition.stagger;
    const auto remaining = loop.count.remaining.range;
    const auto saved = loop.count.original.range;

    // K1 issues whole steps of 32 K elements. Save that local counter
    // for stagger setup. The tail can reuse the remaining counter.
    CHECK(loop.elements_per_step == 32);
    const program count(loop.full_count);
    check_op(count.ops.at(count.next("s_lshr_b32")), "s_lshr_b32",
             {remaining, route.fields.k, std::int64_t{5}});
    check_op(count.ops.at(count.label(bindings.loop.labels.single_count)), "s_mov_b32",
             {saved, remaining});

    const program start(stagger.initialize);
    check_reg(start.ops.at(start.next("s_cmp_ge_u32")).reg(0), saved);
    check_reg(stagger.count.remaining.range, remaining);
    check_reg(loop.start_offset_elements, registers.split_offset);
}

TEST_CASE("Split traversal rejects invalid stage inputs",
          "[isolated-unit][split-traversal]") {
    auto [grid, route, registers, bindings] = make_decoded_launch();
    const auto emit = [&] { return launch::emit_split_traversal(grid, route, bindings, registers); };

    SECTION("The Y coordinate must be normalized in place") {
        bindings.coordinate_registers.normalized_y.range = sgpr(45);
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
                               Message("split coordinate normalization must replace raw Y in place"));
    }
    SECTION("The pointer array route requires its offset ABI") {
        route.form = codegen::argument_form::pointer_array;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch pointer-array offset ABI"));
    }
    SECTION("The split count cannot use a reduction step of 31 elements") {
        bindings.loop.depth_u = 31;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
                               Message("split loop requires a power-of-two depth and representable byte increment"));
    }
}
