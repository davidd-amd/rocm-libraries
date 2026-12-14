// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "app/k0-external-arguments.hpp"
#include "app/k0-reduction-geometry.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;

constexpr c::register_operand scalar(unsigned first, unsigned width=1) {
    return c::make_scalar_register_operand(c::register_index{first}, c::register_count{width});
}

constexpr c::register_operand vector(unsigned first) {
    return c::make_vector_register_operand(c::register_index{first});
}

constexpr c::kernel_entry_bindings entered{
    {"Arguments", scalar(0, 2)}, {"Workgroups", scalar(2, 3)}, {"WGM", scalar(11)},
    {"Stagger", scalar(10)}, {"GSU", scalar(46)}, {"ArgumentType", scalar(5)}, {"Serial", vector(26)},
    scalar(20), scalar(21), scalar(23), scalar(24, 22)
};

constexpr auto narrow_k0=[] {
    auto config=app::ordinary_gfx950;
    config.tile[1]=16;
    config.wave_group[1]=1;
    config.workgroup.x=16;
    return config;
}();

void check_register(c::register_operand actual, c::register_operand expected) {
    CHECK(actual.bank==expected.bank);
    CHECK(actual.first==expected.first);
    CHECK(actual.width==expected.width);
}

} // namespace

TEST_CASE("K0 grouped arguments preserve the selected dimensions and pinned load windows",
    "[isolated-unit][k0][bindings]") {
    SECTION("The selected dimensions reach the packed and external joins in order") {
        const auto regs=app::resolve_k0_grouped_registers(entered);
        const auto& fields=regs.packed.fields;
        check_register(regs.selection.prefetched_dimensions, scalar(24, 4));
        check_register(fields.m, scalar(24));
        check_register(fields.n, scalar(25));
        check_register(fields.batch, scalar(26));
        check_register(fields.k, scalar(27));
    }
    SECTION("Pointers and strides use the pinned windows of the packed ABI") {
        const auto regs=app::resolve_k0_grouped_registers(entered);
        const auto& fields=regs.packed.fields;
        check_register(regs.selection.walk_base, scalar(48, 2));
        check_register(fields.a, scalar(28, 2));
        check_register(fields.b, scalar(30, 2));
        check_register(fields.d, scalar(38, 2));
        check_register(fields.c, scalar(40, 2));
        check_register(fields.stride_a, scalar(32, 2));
        check_register(fields.stride_b, scalar(34, 2));
        check_register(fields.stride_d, scalar(42, 2));
        check_register(fields.stride_c, scalar(44, 2));
        check_register(fields.alpha, scalar(36));
        check_register(fields.beta, scalar(37));
    }
    SECTION("The selected dimensions cannot overwrite a live entry register") {
        auto conflicting=entered;
        conflicting.gsu.range=scalar(24);
        REQUIRE_THROWS_MATCHES(app::resolve_k0_grouped_registers(conflicting), std::invalid_argument,
            Catch::Matchers::MessageMatches(Catch::Matchers::ContainsSubstring(
                "dimensions conflicts with reserved register at s24")));
    }
}

TEST_CASE("K0 batch scratch starts after both sets of live read offsets", "[isolated-unit][k0][bindings]") {
    const auto* config=&app::ordinary_gfx950;
    unsigned a_offsets=3, b_first=69, store_first=72;
    SECTION("The square tile has three extra read offsets for each tensor") {}
    SECTION("The narrow tile adds four A offsets before the B offsets") {
        config=&narrow_k0;
        a_offsets=7;
        b_first=73;
        store_first=76;
    }
    const auto geometry=app::resolve_k0_reduction_geometry(*config);
    const auto regs=config==&narrow_k0 ? app::resolve_k0_batch_registers(geometry)
                                      : app::resolve_k0_batch_registers();
    check_register(regs.reads[0].scalar_offsets.range, scalar(66, a_offsets));
    check_register(regs.reads[1].scalar_offsets.range, scalar(b_first, 3));
    check_register(regs.store_scratch, scalar(store_first, 2));
    check_register(regs.store_coordinate, scalar(store_first+2));
    check_register(regs.store_guard, scalar(store_first+3));
    check_register(regs.reads[0].descriptor.range, scalar(48, 4));
    check_register(regs.reads[1].descriptor.range, scalar(52, 4));
    // Store descriptors may safely reuse pairs once the read setup is done.
    check_register(regs.stores[1].descriptor.range, scalar(16, 4));
    check_register(regs.split_offset, scalar(16, 2));
    CHECK(geometry.staging(0).first==18); // Twelve MFMA VGPRs precede the staging ranges.
    CHECK(geometry.staging(0).width==a_offsets+1);
    CHECK(geometry.staging(1).first==18+a_offsets+1);
    CHECK(geometry.staging(1).width==4);
    check_register(geometry.serial(), vector(config==&narrow_k0 ? 30 : 26));
}

TEST_CASE("K0 index geometry adapts B's LDS layout to the N tile",
    "[isolated-unit][k0][geometry]") {
    auto entry=entered;
    entry.serial.range=vector(42);
    entry.inline_payload=scalar(80, 22);
    const auto* config=&app::ordinary_gfx950;
    unsigned n=32, b_k_stride_elements=128, waves=4, wave_columns=2;
    SECTION("A square tile has two wave columns and a B stride of 128 elements") {}
    SECTION("A narrow tile halves the B stride and wave count") {
        config=&narrow_k0;
        n=16;
        b_k_stride_elements=64;
        waves=2;
        wave_columns=1;
    }
    const auto result=app::configure_k0_indices(entry, *config);
    check_register(result.serial.range, vector(42));
    check_register(result.free_sizes.range, scalar(80, 3));
    CHECK(result.macro_tile[0].value==32);
    CHECK(result.macro_tile[1].value==n);
    CHECK(result.layouts[0].write_stride==32);
    CHECK(result.layouts[1].k_stride==b_k_stride_elements);
    CHECK(result.layouts[1].write_columns==n);
    CHECK(result.layouts[1].write_stride==n);
    CHECK(result.layouts[1].base_bytes==2176);
    CHECK(result.waves_per_axis[1]==wave_columns);
    CHECK(result.waves_per_lsu==waves);
}

TEST_CASE("Ordinary reduction geometry rejects the grouped vector load configuration", "[isolated-unit][k0][geometry]") {
    REQUIRE_THROWS_MATCHES(app::resolve_k0_reduction_geometry(app::grouped_gfx950), std::invalid_argument,
        Catch::Matchers::Message("unsupported ordinary reduction geometry"));
}

TEST_CASE("Ordinary and grouped external records preserve their own ABI strides",
    "[isolated-unit][k0][bindings]") {
    using enum c::launch_abi;
    auto abi=ordinary_offsets;
    unsigned stride=228;
    SECTION("Ordinary records retain the space for the historical batch offsets") {}
    SECTION("Grouped records omit the 32 bytes of ordinary offsets") {
        abi=grouped_external;
        stride=196;
    }
    const auto& layout=app::external_layout(abi);
    CHECK(layout.record_bytes==stride);
    CHECK(layout.slot(c::external_field::d).offset==16);
    CHECK(layout.slot(c::external_field::activation_type).offset==192);
}

TEST_CASE("External layout rejects the first unsupported ABI selector", "[isolated-unit][k0][bindings]") {
    const auto invalid=static_cast<c::launch_abi>(2);
    REQUIRE_THROWS_MATCHES(app::external_layout(invalid), std::invalid_argument,
        Catch::Matchers::Message("unsupported argument layout"));
}

TEST_CASE("K0 external loads reuse the packed route's live destinations", "[isolated-unit][k0][bindings]") {
    const c::routed_argument_fields packed{
        scalar(20), scalar(21), scalar(22), scalar(23),
        scalar(60, 2), scalar(62, 2), scalar(64, 2), scalar(66, 2),
        scalar(68, 2), scalar(70, 2), scalar(72, 2), scalar(74, 2), scalar(76), scalar(77)
    };
    const auto external=app::k0_external_registers(packed);
    const auto check=[&](c::register_name alias, std::string_view name, c::register_operand expected) {
        CAPTURE(name);
        CHECK(alias.name==name);
        check_register(alias.range, expected);
    };
    check(external.a, "sgprAddressA", packed.a);
    check(external.b, "sgprAddressB", packed.b);
    check(external.c, "sgprAddressC", packed.c);
    check(external.d, "sgprAddressD", packed.d);
    check(external.stride_a, "sgprStridesA", packed.stride_a);
    check(external.stride_b, "sgprStridesB", packed.stride_b);
    check(external.stride_c, "sgprStridesC", packed.stride_c);
    check(external.stride_d, "sgprStridesD", packed.stride_d);
    check(external.alpha, "sgprAlpha", packed.alpha);
    check_register(external.beta, packed.beta);
}

TEST_CASE("Launch descriptor geometry follows the selected kernel", "[isolated-unit][k0][geometry]") {
    const c::kernel_configuration* config=&app::ordinary_gfx950;
    unsigned threads=256, local_memory=12672, scalar_count=76, vector_count=27, accumulator_offset=32;
    SECTION("K0 declares a 256-thread workgroup and its ordinary resources") {}
    SECTION("K1 declares its own 64-thread workgroup and grouped resources") {
        config=&app::grouped_gfx950;
        threads=64;
        local_memory=6528;
        scalar_count=70;
        vector_count=44;
        accumulator_offset=48;
    }
    const c::kernel_descriptor original{"recorded_symbol", {5, 1, 4, 0}, {true, false, false, 0},
        32, 64};
    const auto result=app::configure_descriptor(original, *config);
    CHECK(result.max_workgroup_size==threads);
    CHECK(result.group_segment_bytes==local_memory);
    CHECK(result.registers.scalar==scalar_count);
    CHECK(result.registers.vector==vector_count);
    CHECK(result.registers.accumulator_offset==accumulator_offset);
    CHECK(result.registers.accumulator_count==4);
    CHECK(result.wavefront==64);
    CHECK(result.private_segment_bytes==64);
    CHECK(result.symbol=="recorded_symbol");
}
