// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "ordinary-output-fixture.hpp"
#include "output-lane-test-model.hpp"

namespace tensilelite::test::ordinary_output {

inline constexpr std::array activation_codes{0u, 3u, 5u, 6u, 11u, 13u};
inline constexpr std::array activation_values{-1.0f, -0.158808f, 0.0f, 0.2689414f, -0.2689414f, -0.5f};

inline void check_stores(const lane_result& result, bool edge, float expected) {
    REQUIRE(result.stores.size()==(edge ? 2u : 4u));
    for (unsigned i=0;i<result.stores.size();++i) {
        REQUIRE(result.stores[i].first==0x200000+320*i+(edge ? 128 : 0));
        REQUIRE(std::abs(result.stores[i].second-expected)<2e-6f);
    }
}

inline void check_narrow_tile(const fixture& fixture, bool beta_active) {
    auto entry=fixture.entry.bindings;
    entry.serial.range=c::make_vector_register_operand(c::register_index{30});
    const auto setup=app::emit_k0_output_setup(entry, fixture.route, fixture.traversal, fixture.batch, narrow_output_config);
    const auto inputs=app::k0_output_variant_inputs(fixture.route, fixture.traversal, setup);
    REQUIRE((inputs.bias_lds==0 && inputs.scale_lds==512));
    const auto output=app::emit_k0_ordinary_output(fixture.route, fixture.traversal, setup);
    auto program=c::emit_output_lane_mapping(
        {entry.serial, inputs.mapped_x, inputs.mapped_y, inputs.stride_c_n, inputs.stride_d_n, narrow_output_config.tile},
        {inputs.lanes, c::make_vector_register_operand(c::register_index{4}), c::make_vector_register_operand(c::register_index{5}), c::make_scalar_register_operand(c::register_index{8})});
    program.sections.insert(program.sections.end(), output.beta_zero.sections.begin(), output.beta_zero.sections.end());
    program.sections.insert(program.sections.end(), output.beta_active.sections.begin(), output.beta_active.sections.end());
    const auto run=[&](lane_grid grid) {
        return run_lane(program, inputs, {.beta_bits=beta_active ? 0x3f000000u : 0u, .grid=grid},
            app::k0_beta_active_labels.output_end, {}, entry.serial.range);
    };
    const auto full=run({{64, 48}, {2, 3}, {1, 2}});
    const auto before_edge=run({{64, 17}, {2, 2}, {1, 0}});
    const auto m_edge=run({{48, 48}, {2, 3}, {1, 2}});
    const auto n_edge=run({{64, 17}, {2, 2}, {1, 1}});
    REQUIRE((full.edge_offsets.empty() && full.stores.size()==4));
    REQUIRE((before_edge.edge_offsets.empty() && before_edge.stores.size()==4));
    REQUIRE((!m_edge.edge_offsets.empty() && m_edge.stores.size()==4));
    REQUIRE((n_edge.d_offsets==std::vector<std::uint64_t>{128, 0xfffff000, 0xfffff000, 0xfffff000}));
    REQUIRE((n_edge.stores==std::vector<std::pair<std::uint64_t, float>>{{0x200080, beta_active ? 2.0f : -1.0f}}));
    if (beta_active) {
        REQUIRE((n_edge.c_offsets==std::vector<std::uint64_t>{128, 0xfffff000, 0xfffff000, 0xfffff000}));
        REQUIRE((n_edge.read_c==std::vector<std::uint64_t>{0x100080}));
    } else REQUIRE((n_edge.c_offsets.empty() && n_edge.read_c.empty()));
}

} // namespace tensilelite::test::ordinary_output
