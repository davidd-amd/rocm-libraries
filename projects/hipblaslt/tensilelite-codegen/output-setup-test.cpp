// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-external-arguments.hpp"
#include "app/k0-launch-fields.hpp"
#include "optimized-output.hpp"
#include "output-setup-test-model.hpp"
#include "typed-assembly-test-model.hpp"

#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <cmath>
#include <map>
#include <tuple>

namespace {

namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;
using c::make_vector_register_operand;
using u32=std::uint32_t;
using u64=std::uint64_t;

constexpr c::output_setup_inputs input{
    {{"vgprSerial", make_vector_register_operand(register_index{26})}, {"sgprWorkGroup0", make_scalar_register_operand(register_index{2})}, {"sgprWorkGroup1", make_scalar_register_operand(register_index{3})},
        {"sgprStrideC1J", make_scalar_register_operand(register_index{44})}, {"sgprStrideD1J", make_scalar_register_operand(register_index{42})}},
    {"sgprKernArgAddress", make_scalar_register_operand(register_index{0}, register_count{2})}, {"sgprArgType", make_scalar_register_operand(register_index{5})}, {"sgprGSU", make_scalar_register_operand(register_index{46})},
    {{{"sgprSrdC", make_scalar_register_operand(register_index{20}, register_count{4})}, {"sgprSrdD", make_scalar_register_operand(register_index{16}, register_count{4})}}},
    c::output_setup_loads(app::k0_launch_argument_layout, app::k0_external_record),
    {"label_Summation_End_7", "label_LoadExternalEpilogueStruct_1", "label_LoadExternalEpilogueStructEnd_1", "label_GSU_4"},
    {"sgprWGM", "sgprLoopCounterL", "sgprOrigLoopCounter", "sgprAddressA", "sgprAddressB", "sgprStridesA", "sgprStridesB",
     "sgprStaggerUIter", "sgprSrdA", "sgprSrdB", "sgprShadowLimitA", "sgprShadowLimitB", "sgprWrapUA", "sgprWrapUB",
     "sgprGlobalReadIncsA", "sgprGlobalReadIncsB", "sgprScalarGlobalReadOffsetA", "sgprScalarGlobalReadOffsetB"},
    c::split_argument_encoding::version3};
constexpr c::output_setup_registers regs{{{make_vector_register_operand(register_index{0}), make_vector_register_operand(register_index{1}), make_vector_register_operand(register_index{2}), make_vector_register_operand(register_index{3})}, make_vector_register_operand(register_index{4}), make_vector_register_operand(register_index{5}), make_scalar_register_operand(register_index{8})},
    {{"sgprAddressScaleAlphaVec", make_scalar_register_operand(register_index{48}, register_count{2})}, {"sgprAddressBias", make_scalar_register_operand(register_index{50}, register_count{2})}, {"sgprBiasType", make_scalar_register_operand(register_index{52})}, {"sgprBiasStride", make_scalar_register_operand(register_index{53})},
     {"sgpractivationAlpha", make_scalar_register_operand(register_index{54})}, {"sgpractivationBeta", make_scalar_register_operand(register_index{55})}, {"sgprActivationType", make_scalar_register_operand(register_index{56})},
     {"sgprSrdScaleAlphaVec", make_scalar_register_operand(register_index{28}, register_count{4})}, {"sgprSrdBias", make_scalar_register_operand(register_index{32}, register_count{4})}}};
constexpr c::output_staging_inputs staging_input{
    {"vgprSerial", make_vector_register_operand(register_index{26})}, {"sgprWorkGroup0", make_scalar_register_operand(register_index{2})}, {"sgprWorkGroup1", make_scalar_register_operand(register_index{3})},
    {"sgprWorkGroup2", make_scalar_register_operand(register_index{4})}, {"sgprSizeI", make_scalar_register_operand(register_index{24})}, {"Srd127_96", 0x20000},
    {"label_Load_Biasf32_0_1", "label_Load_Biasf16_0_1", "label_Load_Bias_End_1"}};
constexpr c::output_staging_registers staging_regs{make_vector_register_operand(register_index{4}), make_vector_register_operand(register_index{5}), make_vector_register_operand(register_index{6}), make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{8}), make_scalar_register_operand(register_index{8})};

constexpr c::optimized_output_inputs store_args{
        {"sgprWorkGroup0", make_scalar_register_operand(register_index{2})}, {"sgprStrideD1J", make_scalar_register_operand(register_index{42})},
        {{"label_GW_B0_OptNLL_MB", "label_GW_B0_FD0_OptNLL_MB", "label_GW_B0_FD0_VW1_OptNLL_MB_Then"},
         "", "label_GW_End"}};
constexpr c::optimized_output_registers store_regs{{"vgprValuC", make_vector_register_operand(register_index{0}, register_count{26})},
        make_vector_register_operand(register_index{10}, register_count{2}), make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{12}), make_vector_register_operand(register_index{13}), make_vector_register_operand(register_index{4}), make_scalar_register_operand(register_index{12})};

using namespace tensilelite::test::output_setup;

instruction_machine lane(unsigned serial, unsigned tile_x, unsigned tile_y, c::register_operand serial_register=input.coordinates.serial.range) {
    instruction_machine m;
    m.reg(serial_register)=serial;
    m.reg(input.coordinates.mapped_x.range)=tile_x;
    m.reg(input.coordinates.mapped_y.range)=tile_y;
    m.reg(input.coordinates.stride_c.range)=64;
    m.reg(input.coordinates.stride_d.range)=80;
    return m;
}

std::array<u32, 4> coordinates(instruction_machine& machine, const c::output_lanes& lanes) {
    return {machine.reg(lanes.m), machine.reg(lanes.n), machine.reg(lanes.c_row), machine.reg(lanes.d_row)};
}

void check_coordinates(const c::output_setup& setup, const program& program) {
    std::array<unsigned, 1024> coverage{};
    for (unsigned serial=0;serial<256;++serial) {
        auto machine=lane(serial, 1, 2);
        machine.reg(input.packed_gsu.range)=2;
        machine.run(program);
        auto [m, n, c_row, d_row]=coordinates(machine, setup.lanes);
        UNSCOPED_INFO("out-of-tile lane mapping");
        REQUIRE((m>=32 && m<64 && n>=64 && n+3<96));
        UNSCOPED_INFO("row product must leave tile Y to the descriptor");
        REQUIRE((c_row==(n-64)*64 && d_row==(n-64)*80));
        for (unsigned j=0;j<4;++j) ++coverage.at((n-64+j)*32+(m-32));
    }
    for (unsigned count:coverage) {
        UNSCOPED_INFO("output coordinates must cover each element exactly once");
        REQUIRE(count==1);
    }

    constexpr std::array cases{
        std::tuple{79u, 1u, 2u, std::array<u32, 4>{63, 64, 0, 0}},
        std::tuple{255u, 1u, 0u, std::array<u32, 4>{63, 28, 1792, 2240}},
        std::tuple{0u, 1u, 1u, std::array<u32, 4>{32, 32, 0, 0}}};
    for (const auto& [serial, x, y, expected]:cases) {
        auto machine=lane(serial, x, y);
        machine.reg(input.packed_gsu.range)=2;
        machine.run(program);
        const auto actual=coordinates(machine, setup.lanes);
        UNSCOPED_INFO("pinned lane binding");
        REQUIRE(actual==expected);
        const auto [m, n, c_row, d_row]=actual;
        std::array<u32, 4> c_bytes{}, d_bytes{};
        std::array<bool, 4> visible{};
        for (unsigned i=0;i<4;++i) {
            c_bytes[i]=4*(m+c_row+i*64);
            d_bytes[i]=4*(m+d_row+i*80);
            visible[i]=m<33 && n+i<34;
        }
        if (serial==79) {
            UNSCOPED_INFO("descriptor relative D offsets");
            REQUIRE((d_bytes==std::array<u32, 4>{252, 572, 892, 1212}));
        }
        if (serial==255) {
            UNSCOPED_INFO("last lane D offsets");
            REQUIRE((d_bytes==std::array<u32, 4>{9212, 9532, 9852, 10172}));
        }
        if (serial==0) {
            UNSCOPED_INFO("descriptor relative C offsets");
            REQUIRE((c_bytes==std::array<u32, 4>{128, 384, 640, 896}));
            UNSCOPED_INFO("edge lane D offsets");
            REQUIRE((d_bytes==std::array<u32, 4>{128, 448, 768, 1088}));
            // Later store variants emit the actual EXEC mask. Setup supplies the coordinates.
            UNSCOPED_INFO("edge clipping inputs");
            REQUIRE((visible==std::array{true, true, false, false}));
        }
    }
    UNSCOPED_INFO("accumulator handoff");
    REQUIRE((setup.accumulators.first==0 && setup.accumulators.width==4));
    for (unsigned i=0;i<2;++i) {
        const auto actual=setup.store_descriptors[i].range, expected=input.store_descriptors[i].range;
        UNSCOPED_INFO("descriptor handoff");
        REQUIRE((actual.bank==expected.bank && actual.first==expected.first && actual.width==expected.width));
    }
}

void check_narrow_coordinates(const c::output_setup& setup, c::output_setup_entry entry, c::register_operand serial_register) {
    const program program(setup.instructions);
    std::array<unsigned, 512> coverage{};
    for (unsigned serial=0;serial<128;++serial) {
        auto m=lane(serial, 1, 2, serial_register);
        if (entry==c::output_setup_entry::ordinary) m.reg(input.packed_gsu.range)=2;
        else for (unsigned i=0;i<9;++i) m.memory.emplace(88+4*i, 0);
        m.run(program);
        const auto [x, y, c_row, d_row]=coordinates(m, setup.lanes);
        UNSCOPED_INFO("32x16 lane coordinates");
        REQUIRE((x>=32 && x<64 && y>=32 && y+3<48));
        UNSCOPED_INFO("32x16 descriptor relative rows");
        REQUIRE((c_row==(y-32)*64 && d_row==(y-32)*80));
        for (unsigned i=0;i<4;++i) ++coverage.at((y-32+i)*32+x-32);
    }
    for (unsigned count:coverage) {
        UNSCOPED_INFO("32x16 outputs cover the tile exactly once");
        REQUIRE(count==1);
    }
}

void check_arguments(const c::output_setup& setup, const program& program) {
    constexpr u64 launch=0x123400001000ull, grouped_payload=0x123400002000ull, record0=0x123400003000ull;
    constexpr u64 selected=record0+2*228;
    constexpr std::array ordinary{88u, 92u, 96u, 100u, 104u, 108u, 112u, 116u, 120u};
    constexpr std::array external{144u, 148u, 152u, 156u, 160u, 164u, 184u, 188u, 192u};
    for (unsigned type=0;type<3;++type) {
        const auto base=type==0 ? launch+16 : type==1 ? grouped_payload : selected;
        const auto& fields=type==2 ? external : ordinary;
        for (const auto split:{1u, 2u}) {
            auto m=lane(79, 1, 2);
            m.pair(input.argument_base.range, base);
            m.reg(input.argument_type.range)=0x8f00feedu&0xffffff00u;
            m.reg(input.argument_type.range)|=type;
            m.reg(input.packed_gsu.range)=0x22c00000u|0xc000u|split;
            for (unsigned i=0;i<fields.size();++i) {
                m.memory.emplace(base+fields[i], 0x91000000u|type<<16|i);
                m.memory.emplace(record0+fields[i], 0x88770000u|i);
                m.reg(make_scalar_register_operand(register_index{48+i}))=0x7e010000u|i;
            }
            m.run(program);
            const auto expected=split!=1 ? std::vector<entry>{} : type==2
                ? std::vector<entry>{{event::arguments, selected+144, 16}, {event::arguments, selected+160, 8},
                      {event::arguments, selected+184, 8}, {event::arguments, selected+192, 4}}
                : type==1 ? std::vector<entry>{{event::arguments, grouped_payload+88, 32}, {event::arguments, grouped_payload+120, 4}}
                : std::vector<entry>{{event::arguments, launch+104, 32}, {event::arguments, launch+136, 4}};
            UNSCOPED_INFO("epilogue load byte ranges and selected base");
            REQUIRE(m.events==expected);
            for (unsigned i=0;i<fields.size();++i) {
                UNSCOPED_INFO("epilogue scalar load results");
                REQUIRE(m.reg(make_scalar_register_operand(register_index{48+i}))==(split==1 ? (0x91000000u|type<<16|i) : (0x7e010000u|i)));
            }
            UNSCOPED_INFO("both split arms supply the lane bindings");
            REQUIRE((coordinates(m, setup.lanes)==std::array<u32, 4>{63, 64, 0, 0}));
        }
    }
}

void check_staging(const c::output_setup& setup, const c::output_staging& staging, const program& program,
    unsigned expected_scale=1024, c::register_operand serial_register=staging_input.serial.range) {
    UNSCOPED_INFO("staging LDS handoff");
    REQUIRE((staging.lds.bias==0 && staging.lds.scale==expected_scale));
    constexpr u64 bias_base=0x123400010000ull, scale_base=0x123400020000ull;
    // Tile X 1, batch 2, stride 96, serial 7: bias index 231, scale index 39.
    constexpr unsigned serial=7, b_index=231, a_index=39;
    const auto& extra=setup.epilogue;
    for (unsigned bias_type:{0, 4}) {
        for (bool has_scale:{false, true}) {
            const bool half=bias_type==4;
            auto m=lane(serial, 1, 2, serial_register);
            m.reg(staging_input.batch.range)=2;
            m.reg(staging_input.size_m.range)=64;
            m.pair(extra.bias.range, bias_base);
            m.pair(extra.scale.range, has_scale ? scale_base : 0);
            m.reg(extra.bias_stride.range)=96;
            m.reg(extra.bias_type.range)=bias_type;
            const auto bias_address=bias_base+(half ? 2 : 4)*b_index;
            m.memory.emplace(bias_address, half ? 0xfe00be00u : f32(3.25f)); // low half 0xbe00 = -1.5
            m.memory.emplace(scale_base+4*a_index, f32(0.75f));
            m.reg(staging_regs.bias)=0xbeef0000u;
            m.run(program);
            const std::vector<entry> expected{
                {event::buffer, bias_address, half ? 2u : 4u},
                {event::buffer, (has_scale ? scale_base : 0)+4*a_index, 4},
                {event::barrier, 0, 0}, {event::wait, 1, 0},
                {event::store, 4*serial, 4}, {event::wait, 0, 0}, {event::store, 4*serial+expected_scale, 4}};
            UNSCOPED_INFO("global read, barrier, wait and LDS store order");
            REQUIRE(m.events==expected);
            UNSCOPED_INFO("bias LDS value");
            REQUIRE(m.lds.at(4*serial)==f32(half ? -1.5f : 3.25f));
            UNSCOPED_INFO("scale LDS value and fallback");
            REQUIRE(m.lds.at(4*serial+expected_scale)==f32(has_scale ? 0.75f : 1.0f));
            UNSCOPED_INFO("bias descriptor byte bound");
            REQUIRE(m.reg(extra.bias_srd.range.part(2))==288u*(half ? 2u : 4u));
            UNSCOPED_INFO("scale descriptor byte bound");
            REQUIRE(m.reg(extra.scale_srd.range.part(2))==(has_scale ? 256u : 0u));
        }
    }
    // Bias with no batch stride uses the M bound and no batch offset.
    auto m=lane(serial, 1, 2, serial_register);
    m.reg(staging_input.batch.range)=2;
    m.reg(staging_input.size_m.range)=64;
    m.pair(extra.bias.range, bias_base);
    m.memory.emplace(bias_base+4*a_index, f32(2.0f));
    m.run(program);
    UNSCOPED_INFO("unstrided bias descriptor fallback");
    REQUIRE(m.reg(extra.bias_srd.range.part(2))==256);
    UNSCOPED_INFO("unstrided bias location");
    REQUIRE(m.lds.at(4*serial)==f32(2.0f));
}

void check_optimized(bool narrow) {
    auto optimized=input;
    optimized.labels={"label_Summation_End_OptNLL", "label_LoadExternalEpilogueStruct",
        "label_LoadExternalEpilogueStructEnd", "label_GSU_4"};
    auto staging_args=staging_input;
    staging_args.labels={"label_Load_Biasf32_0", "label_Load_Biasf16_0", "label_Load_Bias_End"};
    if (narrow) {
        optimized.coordinates.tile[1]=staging_args.tile[1]=16;
        optimized.coordinates.serial.range=staging_args.serial.range=make_vector_register_operand(register_index{30});
        staging_args.lds.scale=512;
    }

    const auto setup=c::emit_output_setup({0, 4}, optimized, regs, c::output_setup_entry::optimized);
    const auto staged=c::emit_output_staging(setup, staging_args, staging_regs, c::output_staging_entry::optimized);
    const auto stores=c::emit_optimized_output_stores(setup, staged.lds, store_args, store_regs);
    const program setup_program(setup.instructions), staging_program(staged.instructions), store_program(stores);
    if (narrow) {
        check_narrow_coordinates(setup, c::output_setup_entry::optimized, optimized.coordinates.serial.range);
        check_staging(setup, staged, staging_program, 512, staging_args.serial.range);
    }

    constexpr u64 payload=0x123400000000ull, bias=0x123400010000ull, scale=0x123400020000ull;
    constexpr u64 d=0x1234fffffe00ull; // Second D row advance carries into the upper SRD word.
    constexpr std::array<u64, 4> addresses{d+252, d+572, d+892, d+1212};
    const auto initial=[&](unsigned serial, unsigned type, unsigned bias_type) {
        auto m=lane(serial, 1, 2, optimized.coordinates.serial.range);
        m.reg(staging_args.size_m.range)=64;
        m.pair(input.argument_base.range, payload);
        m.reg(input.argument_type.range)=0x99000000u;
        m.reg(input.packed_gsu.range)=1;
        const std::array epilogue{static_cast<u32>(scale), static_cast<u32>(scale>>32),
            static_cast<u32>(bias), static_cast<u32>(bias>>32), bias_type, 0u, f32(-0.5f), f32(0.75f), type};
        for (unsigned i=0;i<epilogue.size();++i) m.memory.emplace(payload+88+4*i, epilogue[i]);
        m.memory.emplace(bias+(bias_type==4 ? 2 : 4)*63, bias_type==4 ? 0xc400u : f32(-4.0f));
        m.memory.emplace(scale+4*63, f32(2.0f));
        return m;
    };
    // Four distinct pre-activation values (-1,0,1,2) expose swapped accumulators.
    struct activation_case { unsigned code; std::array<float, 4> expected; };
    constexpr std::array cases{
        activation_case{0, {-1, 0, 1, 2}}, activation_case{3, {-0.158808f, 0, 0.841192f, 1.954598f}}, activation_case{5, {0, 0, 1, 2}},
        activation_case{6, {0.2689414f, 0.5f, 0.7310586f, 0.8807971f}}, activation_case{11, {-0.2689414f, 0, 0.7310586f, 1.7615942f}},
        activation_case{13, {-0.5f, 0, 0.75f, 0.75f}}, activation_case{0xcafeu, {-1, 0, 1, 2}}};
    for (unsigned i=0;i<cases.size();++i) {
        const auto& test=cases[i];
        // Lane 31 stages M=63 for lane 79; lane 79 writes its four consecutive N elements.
        const unsigned bias_type=i%2==0 ? 0 : 4;
        auto stager=initial(31, test.code, bias_type);
        stager.run(setup_program);
        stager.run(staging_program);
        auto m=initial(79, test.code, bias_type);
        m.run(setup_program);
        UNSCOPED_INFO("optimized lane bindings");
        REQUIRE((coordinates(m, setup.lanes)==std::array<u32, 4>{63, narrow ? 32u : 64u, 0, 0}));
        m.lds=std::move(stager.lds);
        m.pair(setup.store_descriptors[1].range, d);
        m.accumulators={f32(1.5f), f32(2.0f), f32(2.5f), f32(3.0f)};
        m.events.clear();
        m.run(store_program);
        UNSCOPED_INFO("optimized output reaches kernel end");
        REQUIRE(m.ended);
        UNSCOPED_INFO("optimized arm writes four D words");
        REQUIRE(m.d_stores.size()==4);
        for (unsigned j=0;j<4;++j) {
            UNSCOPED_INFO("optimized activation result");
            REQUIRE(std::abs(std::bit_cast<float>(m.d_stores.at(addresses[j]))-test.expected[j])<2e-6f);
        }
        const std::vector<entry> planned{
            {event::barrier, 0, 0}, {event::copy, 0, 10}, {event::copy, 1, 11},
            {event::output, addresses[0], 10}, {event::output, addresses[1], 11},
            {event::copy, 2, 10}, {event::copy, 3, 11}, {event::output, addresses[2], 10}, {event::output, addresses[3], 11}};
        UNSCOPED_INFO("optimized LDS barrier, accumulator copy and D store order");
        REQUIRE(m.events==planned);
        UNSCOPED_INFO("optimized D SRD advances by exactly three rows");
        REQUIRE(m.pair(setup.store_descriptors[1].range)==d+960);
    }
}

void check_narrow_ordinary() {
    auto args=input;
    args.coordinates.tile[1]=16;
    args.coordinates.serial.range=make_vector_register_operand(register_index{30});
    const auto setup=c::emit_output_setup({0, 4}, args, regs);
    check_narrow_coordinates(setup, c::output_setup_entry::ordinary, args.coordinates.serial.range);
    auto stage=staging_input;
    stage.tile[1]=16;
    stage.serial.range=make_vector_register_operand(register_index{30});
    stage.lds.scale=512;
    const auto staged=c::emit_output_staging(setup, stage, staging_regs, c::output_staging_entry::after_workspace_join);
    check_staging(setup, staged, program(staged.instructions), 512, stage.serial.range);
}

} // namespace

TEST_CASE("Ordinary output setup maps each lane and binds output descriptors", "[isolated-unit]") {
    const auto setup=c::emit_output_setup({0, 4}, input, regs);
    check_coordinates(setup, program(setup.instructions));
}

TEST_CASE("Output setup loads the epilogue fields for the selected argument route", "[isolated-unit]") {
    const auto setup=c::emit_output_setup({0, 4}, input, regs);
    check_arguments(setup, program(setup.instructions));
}

TEST_CASE("Ordinary output stages bias and alpha vector scale in LDS", "[isolated-unit][output-staging]") {
    const c::output_setup setup{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    const auto staging=c::emit_output_staging(setup, staging_input, staging_regs, c::output_staging_entry::after_workspace_join);
    check_staging(setup, staging, program(staging.instructions));
}

TEST_CASE("Optimized output combines accumulator, scale, bias and activation before storing", "[integration]") {
    check_optimized(false);
}

TEST_CASE("Optimized output uses the 32x16 tile bindings and LDS layout", "[integration]") {
    check_optimized(true);
}

TEST_CASE("Ordinary output uses the 32x16 tile bindings and LDS layout", "[integration]") {
    check_narrow_ordinary();
}

TEST_CASE("Output lane mapping honors the tile and separate C and D row strides", "[isolated-unit][output-setup]") {
    using tile_shape = std::array<unsigned, 2>;
    using lane_coordinates = std::array<u32, 4>;
    const auto& [tile, serial, expected] = GENERATE(Catch::Generators::table<tile_shape, unsigned, lane_coordinates>({
        {{32, 16}, 0, {32, 32, 0, 0}},
        {{32, 16}, 127, {63, 44, 768, 960}},
        {{32, 32}, 128, {32, 80, 1024, 1280}},
        {{32, 32}, 255, {63, 92, 1792, 2240}},
    }));
    CAPTURE(tile, serial);
    auto inputs=input.coordinates;
    inputs.tile=tile;
    auto machine=lane(serial, 1, 2);
    const auto emitted=c::emit_output_lane_mapping(inputs, regs.lane);
    machine.run(program(emitted));
    CHECK(coordinates(machine, regs.lane.lanes)==expected);
}

TEST_CASE("Output setup rejects unsupported tiles, accumulator ranges and packed loads", "[isolated-unit][output-setup]") {
    auto inputs=input;
    auto registers=regs;
    c::accumulator_range accumulators{0, 4};
    const char* diagnostic=nullptr;

    SECTION("Lane mapping requires two waves in M and one or two in N") {
        inputs.coordinates.tile=GENERATE((std::array<unsigned, 2>{16, 32}), (std::array<unsigned, 2>{32, 64}));
        diagnostic="unsupported ordinary output lane tile";
    }
    SECTION("Accumulator reads expect an aligned group of four") {
        accumulators=GENERATE(c::accumulator_range{1, 4}, c::accumulator_range{0, 3}, c::accumulator_range{128, 4});
        diagnostic="K0 output requires four aligned FP32 accumulators";
    }
    SECTION("The epilogue fields must fill one contiguous set of SGPRs") {
        registers.epilogue.bias_stride.range=make_scalar_register_operand(register_index{57});
        diagnostic="epilogue registers must be consecutive";
    }
    SECTION("There is no scalar load encoding for three dwords") {
        inputs.loads.external[0].bytes=12;
        diagnostic="invalid packed epilogue load width";
    }
    SECTION("Byte offsets must align to a dword") {
        inputs.loads.external[0].offset+=2;
        diagnostic="epilogue load destination or byte offset";
    }
    SECTION("The last load may not extend past activationType") {
        inputs.loads.ordinary.back().bytes=8;
        diagnostic="epilogue load destination or byte offset";
    }
    SECTION("The loads must also fill every destination word") {
        inputs.loads.ordinary.front().bytes=16;
        diagnostic="incomplete epilogue destination range";
    }
    REQUIRE_THROWS_MATCHES((void)c::emit_output_setup(accumulators, inputs, registers), std::invalid_argument,
        Catch::Matchers::Message(diagnostic));
}

TEST_CASE("Output setup derives the byte ranges from the launch layout", "[isolated-unit][output-setup]") {
    auto launch=app::k0_launch_argument_layout;
    const auto slots=c::output_setup_loads(launch, app::k0_external_record);
    CHECK(slots.ordinary[0].offset==88);
    CHECK(slots.ordinary[0].bytes==32);
    CHECK(slots.ordinary[1].offset==120);
    CHECK(slots.ordinary[1].bytes==4);
    CHECK(slots.external[0].offset==144);
    CHECK(slots.external[0].bytes==16);
    CHECK(slots.external[3].offset==192);
    CHECK(slots.external[3].bytes==4);

    const char* diagnostic=nullptr;
    SECTION("One disconnected field breaks the packed epilogue") {
        const auto bias=std::ranges::find_if(launch.slots, [](const auto& slot) { return slot.argument.name=="bias"; });
        REQUIRE(bias!=launch.slots.end());
        bias->offset+=4;
        diagnostic="noncontiguous ordinary epilogue";
    }
    SECTION("The packed block cannot start inside the header") {
        const auto header=std::ranges::find_if(launch.slots, [](const auto& slot) { return slot.argument.name=="numWG"; });
        REQUIRE(header!=launch.slots.end());
        header->offset=launch.find("AddressScaleAlphaVec").offset;
        diagnostic="ordinary epilogue not in payload";
    }
    REQUIRE_THROWS_MATCHES((void)c::output_setup_loads(launch, app::k0_external_record), std::invalid_argument,
        Catch::Matchers::Message(diagnostic));
}

TEST_CASE("Output staging validates LDS geometry before reading bias or scale", "[isolated-unit][output-staging]") {
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    auto inputs=staging_input;
    SECTION("A tile must have rows to stage") { inputs.tile[0]=0; }
    SECTION("Bias and scale cannot use the same zero offset") { inputs.lds.scale=0; }
    SECTION("FP32 planes must start on dword boundaries") { inputs.lds.scale+=2; }
    SECTION("The common base must start on a dword boundary") { inputs.lds.base=2; }
    REQUIRE_THROWS_MATCHES((void)c::emit_output_staging(bindings, inputs, staging_regs, c::output_staging_entry::after_workspace_join),
        std::invalid_argument, Catch::Matchers::Message("output staging geometry or LDS alignment"));
}

TEST_CASE("Output staging requires a separate label for each bias type", "[isolated-unit][output-staging]") {
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    auto inputs=staging_input;
    SECTION("The FP16 branch cannot jump to the FP32 branch") {
        inputs.labels.fp16=inputs.labels.fp32;
    }
    SECTION("The completion label must be present") {
        inputs.labels.done={};
    }
    REQUIRE_THROWS_WITH(
        (void)c::emit_output_staging(bindings, inputs, staging_regs, c::output_staging_entry::after_workspace_join),
        "invalid output staging labels");
}

TEST_CASE("Unsupported bias types leave LDS untouched", "[isolated-unit][output-staging]") {
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    const auto staged=c::emit_output_staging(bindings, staging_input, staging_regs,
        c::output_staging_entry::after_workspace_join);
    const auto bias_type=GENERATE(1u, 3u, 5u, std::numeric_limits<u32>::max());
    auto machine=lane(7, 1, 2);
    machine.reg(staging_input.size_m.range)=64;
    machine.reg(bindings.epilogue.bias_type.range)=bias_type;
    machine.pair(bindings.epilogue.bias.range, 0x123400010000ull);
    machine.pair(bindings.epilogue.scale.range, 0x123400020000ull);
    machine.run(program(staged.instructions));
    CHECK(machine.events.empty());
    CHECK(machine.lds.empty());
}

TEST_CASE("Output staging writes the relocatable bias and scale planes independently", "[isolated-unit][output-staging]") {
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    const auto half=GENERATE(false, true);
    auto inputs=staging_input;
    inputs.lds={.bias=0, .scale=512, .base=32};
    inputs.tile={32, 16};
    inputs.workgroup_barrier=false;
    const auto entry_path=GENERATE(c::output_staging_entry::optimized, c::output_staging_entry::after_workspace_join);
    const auto staged=c::emit_output_staging(bindings, inputs, staging_regs, entry_path);
    const auto& sections=staged.instructions.sections;
    const auto restores_scale=std::ranges::any_of(sections, [&](const auto& section) {
        const auto* alias=std::get_if<c::reference_alias>(&section);
        return alias && alias->name==bindings.epilogue.scale.name;
    });
    CHECK(restores_scale==(entry_path==c::output_staging_entry::after_workspace_join));

    constexpr u64 bias_base=0x123400010000ull, scale_base=0x123400020000ull;
    auto machine=lane(7, 1, 2);
    machine.reg(inputs.size_m.range)=64;
    machine.pair(bindings.epilogue.bias.range, bias_base);
    machine.pair(bindings.epilogue.scale.range, scale_base);
    machine.reg(bindings.epilogue.bias_type.range)=half ? 4 : 0;
    const auto bias_address=bias_base+(half ? 78 : 156); // M index 32 + 7.
    machine.memory.emplace(bias_address, half ? 0xbe00u : f32(3.25f));
    machine.memory.emplace(scale_base+156, f32(0.75f));
    machine.run(program(staged.instructions));
    CHECK(machine.events==std::vector<entry>{
        {event::buffer, bias_address, half ? 2u : 4u}, {event::buffer, scale_base+156, 4},
        {event::wait, 1, 0}, {event::store, 60, 4}, {event::wait, 0, 0}, {event::store, 572, 4}});
    CHECK(machine.lds.at(60)==f32(half ? -1.5f : 3.25f));
    CHECK(machine.lds.at(572)==f32(0.75f));
}

TEST_CASE("Optimized stores use LDS bias and scale, preserve row carry, and write each accumulator once", "[isolated-unit][optimized-output]") {
    using values = std::array<float, 4>;
    const auto& [activation, expected] = GENERATE(Catch::Generators::table<unsigned, values>({
        {0, {-1, 0, 1, 2}}, // Identity.
        {5, {0, 0, 1, 2}}, // ReLU.
        {13, {-0.5f, 0, 0.75f, 0.75f}}, // Clipped ReLU.
        {0xcafe, {-1, 0, 1, 2}}, // Unknown type falls back to identity.
    }));
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    constexpr c::output_lds_offsets lds{0, 512};
    const auto code=c::emit_optimized_output_stores(bindings, lds, store_args, store_regs);

    constexpr u64 d=0x1234fffffe00; // Advancing by two rows crosses the low-word limit.
    constexpr unsigned grid_x=1, row_m=63, local_n=2, stride_d=80;
    constexpr unsigned lane_m=row_m-grid_x*32;
    constexpr unsigned d_offset=(local_n*stride_d+row_m)*sizeof(float);
    instruction_machine machine;
    machine.reg(store_args.mapped_x.range)=grid_x;
    machine.reg(store_args.stride_d.range)=stride_d;
    machine.reg(bindings.lanes.m)=row_m;
    machine.reg(bindings.lanes.d_row)=local_n*stride_d;
    machine.reg(bindings.epilogue.activation_type.range)=activation;
    machine.reg(bindings.epilogue.activation_alpha.range)=f32(-0.5f);
    machine.reg(bindings.epilogue.activation_beta.range)=f32(0.75f);
    machine.pair(bindings.store_descriptors[1].range, d);
    machine.lds.emplace(lds.bias+lane_m*sizeof(float), f32(-4.0f));
    machine.lds.emplace(lds.scale+lane_m*sizeof(float), f32(2.0f));
    machine.accumulators={f32(1.5f), f32(2.0f), f32(2.5f), f32(3.0f)};

    machine.run(program(code));

    CHECK(machine.ended);
    CHECK(machine.d_stores==std::map<u64, u32>{
        {d+d_offset, f32(expected[0])}, {d+d_offset+320, f32(expected[1])},
        {d+d_offset+640, f32(expected[2])}, {d+d_offset+960, f32(expected[3])}});
    CHECK(machine.pair(bindings.store_descriptors[1].range)==d+960);
    REQUIRE_FALSE(machine.events.empty());
    CHECK(machine.events.front()==entry{event::barrier, 0, 0});
}

TEST_CASE("Optimized output applies the D cache policy to writes and leaves LDS reads unmarked",
    "[isolated-unit][optimized-output][d-store-cache]") {
    using c::reference_memory_cache;
    const bool non_temporal = GENERATE(false, true);
    CAPTURE(non_temporal);
    auto args = store_args;
    if (non_temporal) args.d_store_cache = reference_memory_cache::cdna_nt;
    const auto expected = non_temporal ? reference_memory_cache::cdna_nt : reference_memory_cache::none;

    // Supply a distinct D descriptor to check the emitted binding as well as the modifier.
    auto descriptors = input.store_descriptors;
    descriptors[1] = {"destination", make_scalar_register_operand(register_index{64}, register_count{4})};
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, descriptors, regs.epilogue};
    const auto output = c::emit_optimized_output_stores(bindings, {0, 512}, args, store_regs);
    // Four elements for each of six inline activations.
    tensilelite::test::typed_assembly::check_d_store_cache(output, descriptors[1].range, expected, 24);
}

TEST_CASE("Optimized stores keep their store delays without the activation waits",
    "[isolated-unit][optimized-output][cdna-emission]") {
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    auto args = store_args;
    args.transcendental_wait = c::activation_transcendental_wait::not_required;
    const auto output = c::emit_optimized_output_stores(bindings, {0, 512}, args, store_regs);
    tensilelite::test::typed_assembly::check_activation_waits(output, 24, 12, false);
}

TEST_CASE("Optimized stores reject scratch and result binds that would lose a live value", "[isolated-unit][optimized-output]") {
    const c::output_setup bindings{{}, {0, 4}, regs.lane.lanes, input.store_descriptors, regs.epilogue};
    auto registers=store_regs;
    const char* diagnostic=nullptr;
    SECTION("The symbolic result alias must include both accumulator copies") {
        registers.value_base.range=registers.value_pair.part(0);
        diagnostic="output value alias must contain the result pair";
    }
    SECTION("The D byte offset cannot overwrite a lane coordinate") {
        registers.d_address=bindings.lanes.m;
        diagnostic="grouped scalar roles overlap";
    }
    SECTION("The SGPR scratch cannot overwrite the D stride input") {
        registers.scratch=store_args.stride_d.range;
        diagnostic="grouped scalar roles overlap";
    }
    REQUIRE_THROWS_MATCHES((void)c::emit_optimized_output_stores(bindings, {0, 512}, store_args, registers),
        std::invalid_argument, Catch::Matchers::Message(diagnostic));
}
