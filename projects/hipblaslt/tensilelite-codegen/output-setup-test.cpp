// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-external-arguments.hpp"
#include "app/k0-launch-fields.hpp"
#include "optimized-output.hpp"
#include "output-setup-test-model.hpp"

#include <bit>
#include <catch2/catch_test_macros.hpp>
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
    {{"vgprSerial",make_vector_register_operand(register_index{26})},{"sgprWorkGroup0",make_scalar_register_operand(register_index{2})},{"sgprWorkGroup1",make_scalar_register_operand(register_index{3})},
        {"sgprStrideC1J",make_scalar_register_operand(register_index{44})},{"sgprStrideD1J",make_scalar_register_operand(register_index{42})}},
    {"sgprKernArgAddress",make_scalar_register_operand(register_index{0},register_count{2})},{"sgprArgType",make_scalar_register_operand(register_index{5})},{"sgprGSU",make_scalar_register_operand(register_index{46})},
    {{{"sgprSrdC",make_scalar_register_operand(register_index{20},register_count{4})},{"sgprSrdD",make_scalar_register_operand(register_index{16},register_count{4})}}},
    c::output_setup_loads(app::k0_launch_argument_layout,app::k0_external_record),
    {"label_Summation_End_7","label_LoadExternalEpilogueStruct_1","label_LoadExternalEpilogueStructEnd_1","label_GSU_4"},
    {"sgprWGM","sgprLoopCounterL","sgprOrigLoopCounter","sgprAddressA","sgprAddressB","sgprStridesA","sgprStridesB",
     "sgprStaggerUIter","sgprSrdA","sgprSrdB","sgprShadowLimitA","sgprShadowLimitB","sgprWrapUA","sgprWrapUB",
     "sgprGlobalReadIncsA","sgprGlobalReadIncsB","sgprScalarGlobalReadOffsetA","sgprScalarGlobalReadOffsetB"},
    c::split_argument_encoding::version3};
constexpr c::output_setup_registers regs{{{make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{1}),make_vector_register_operand(register_index{2}),make_vector_register_operand(register_index{3})},make_vector_register_operand(register_index{4}),make_vector_register_operand(register_index{5}),make_scalar_register_operand(register_index{8})},
    {{"sgprAddressScaleAlphaVec",make_scalar_register_operand(register_index{48},register_count{2})},{"sgprAddressBias",make_scalar_register_operand(register_index{50},register_count{2})},{"sgprBiasType",make_scalar_register_operand(register_index{52})},{"sgprBiasStride",make_scalar_register_operand(register_index{53})},
     {"sgpractivationAlpha",make_scalar_register_operand(register_index{54})},{"sgpractivationBeta",make_scalar_register_operand(register_index{55})},{"sgprActivationType",make_scalar_register_operand(register_index{56})},
     {"sgprSrdScaleAlphaVec",make_scalar_register_operand(register_index{28},register_count{4})},{"sgprSrdBias",make_scalar_register_operand(register_index{32},register_count{4})}}};
constexpr c::output_staging_inputs staging_input{
    {"vgprSerial",make_vector_register_operand(register_index{26})},{"sgprWorkGroup0",make_scalar_register_operand(register_index{2})},{"sgprWorkGroup1",make_scalar_register_operand(register_index{3})},
    {"sgprWorkGroup2",make_scalar_register_operand(register_index{4})},{"sgprSizeI",make_scalar_register_operand(register_index{24})},{"Srd127_96",0x20000},
    {"label_Load_Biasf32_0_1","label_Load_Biasf16_0_1","label_Load_Bias_End_1"}};
constexpr c::output_staging_registers staging_regs{make_vector_register_operand(register_index{4}),make_vector_register_operand(register_index{5}),make_vector_register_operand(register_index{6}),make_vector_register_operand(register_index{7}),make_vector_register_operand(register_index{8}),make_scalar_register_operand(register_index{8})};

using namespace tensilelite::test::output_setup;

instruction_machine lane(unsigned serial,unsigned tile_x,unsigned tile_y,c::register_operand serial_register=input.coordinates.serial.range) {
    instruction_machine m;
    m.reg(serial_register)=serial;
    m.reg(input.coordinates.mapped_x.range)=tile_x;
    m.reg(input.coordinates.mapped_y.range)=tile_y;
    m.reg(input.coordinates.stride_c.range)=64;
    m.reg(input.coordinates.stride_d.range)=80;
    return m;
}

std::array<u32,4> coordinates(instruction_machine& machine,const c::output_lanes& lanes) {
    return {machine.reg(lanes.m),machine.reg(lanes.n),machine.reg(lanes.c_row),machine.reg(lanes.d_row)};
}

void check_coordinates(const c::output_setup& setup,const program& program) {
    std::array<unsigned,1024> coverage{};
    for (unsigned serial=0;serial<256;++serial) {
        auto machine=lane(serial,1,2);
        machine.reg(input.packed_gsu.range)=2;
        machine.run(program);
        auto [m,n,c_row,d_row]=coordinates(machine,setup.lanes);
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
        std::tuple{79u,1u,2u,std::array<u32,4>{63,64,0,0}},
        std::tuple{255u,1u,0u,std::array<u32,4>{63,28,1792,2240}},
        std::tuple{0u,1u,1u,std::array<u32,4>{32,32,0,0}}};
    for (const auto& [serial,x,y,expected]:cases) {
        auto machine=lane(serial,x,y);
        machine.reg(input.packed_gsu.range)=2;
        machine.run(program);
        const auto actual=coordinates(machine,setup.lanes);
        UNSCOPED_INFO("pinned lane binding");
        REQUIRE(actual==expected);
        const auto [m,n,c_row,d_row]=actual;
        std::array<u32,4> c_bytes{},d_bytes{};
        std::array<bool,4> visible{};
        for (unsigned i=0;i<4;++i) {
            c_bytes[i]=4*(m+c_row+i*64);
            d_bytes[i]=4*(m+d_row+i*80);
            visible[i]=m<33 && n+i<34;
        }
        if (serial==79) {
            UNSCOPED_INFO("descriptor relative D offsets");
            REQUIRE((d_bytes==std::array<u32,4>{252,572,892,1212}));
        }
        if (serial==255) {
            UNSCOPED_INFO("last lane D offsets");
            REQUIRE((d_bytes==std::array<u32,4>{9212,9532,9852,10172}));
        }
        if (serial==0) {
            UNSCOPED_INFO("descriptor relative C offsets");
            REQUIRE((c_bytes==std::array<u32,4>{128,384,640,896}));
            UNSCOPED_INFO("edge lane D offsets");
            REQUIRE((d_bytes==std::array<u32,4>{128,448,768,1088}));
            // Later store variants emit the actual EXEC mask. Setup supplies the coordinates.
            UNSCOPED_INFO("edge clipping inputs");
            REQUIRE((visible==std::array{true,true,false,false}));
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

void check_narrow_coordinates(const c::output_setup& setup,c::output_setup_entry entry,c::register_operand serial_register) {
    const program program(setup.instructions);
    std::array<unsigned,512> coverage{};
    for (unsigned serial=0;serial<128;++serial) {
        auto m=lane(serial,1,2,serial_register);
        if (entry==c::output_setup_entry::ordinary) m.reg(input.packed_gsu.range)=2;
        else for (unsigned i=0;i<9;++i) m.memory.emplace(88+4*i,0);
        m.run(program);
        const auto [x,y,c_row,d_row]=coordinates(m,setup.lanes);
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

void check_arguments(const c::output_setup& setup,const program& program) {
    constexpr u64 launch=0x123400001000ull, grouped_payload=0x123400002000ull, record0=0x123400003000ull;
    constexpr u64 selected=record0+2*228;
    constexpr std::array ordinary{88u,92u,96u,100u,104u,108u,112u,116u,120u};
    constexpr std::array external{144u,148u,152u,156u,160u,164u,184u,188u,192u};
    for (unsigned type=0;type<3;++type) {
        const auto base=type==0 ? launch+16 : type==1 ? grouped_payload : selected;
        const auto& fields=type==2 ? external : ordinary;
        for (const auto split:{1u,2u}) {
            auto m=lane(79,1,2);
            m.pair(input.argument_base.range,base);
            m.reg(input.argument_type.range)=0x8f00feedu&0xffffff00u;
            m.reg(input.argument_type.range)|=type;
            m.reg(input.packed_gsu.range)=0x22c00000u|0xc000u|split;
            for (unsigned i=0;i<fields.size();++i) {
                m.memory.emplace(base+fields[i],0x91000000u|type<<16|i);
                m.memory.emplace(record0+fields[i],0x88770000u|i);
                m.reg(make_scalar_register_operand(register_index{48+i}))=0x7e010000u|i;
            }
            m.run(program);
            const auto expected=split!=1 ? std::vector<entry>{} : type==2
                ? std::vector<entry>{{event::arguments,selected+144,16},{event::arguments,selected+160,8},
                      {event::arguments,selected+184,8},{event::arguments,selected+192,4}}
                : type==1 ? std::vector<entry>{{event::arguments,grouped_payload+88,32},{event::arguments,grouped_payload+120,4}}
                : std::vector<entry>{{event::arguments,launch+104,32},{event::arguments,launch+136,4}};
            UNSCOPED_INFO("epilogue load byte ranges and selected base");
            REQUIRE(m.events==expected);
            for (unsigned i=0;i<fields.size();++i) {
                UNSCOPED_INFO("epilogue scalar load results");
                REQUIRE(m.reg(make_scalar_register_operand(register_index{48+i}))==(split==1 ? (0x91000000u|type<<16|i) : (0x7e010000u|i)));
            }
            UNSCOPED_INFO("both split arms supply the lane bindings");
            REQUIRE((coordinates(m,setup.lanes)==std::array<u32,4>{63,64,0,0}));
        }
    }
}

void check_staging(const c::output_setup& setup,const c::output_staging& staging,const program& program,
    unsigned expected_scale=1024,c::register_operand serial_register=staging_input.serial.range) {
    UNSCOPED_INFO("staging LDS handoff");
    REQUIRE((staging.lds.bias==0 && staging.lds.scale==expected_scale));
    constexpr u64 bias_base=0x123400010000ull,scale_base=0x123400020000ull;
    // Tile X 1, batch 2, stride 96, serial 7: bias index 231, scale index 39.
    constexpr unsigned serial=7, b_index=231, a_index=39;
    const auto& extra=setup.epilogue;
    for (unsigned bias_type:{0,4}) {
        for (bool has_scale:{false,true}) {
            const bool half=bias_type==4;
            auto m=lane(serial,1,2,serial_register);
            m.reg(staging_input.batch.range)=2;
            m.reg(staging_input.size_m.range)=64;
            m.pair(extra.bias.range,bias_base);
            m.pair(extra.scale.range,has_scale ? scale_base : 0);
            m.reg(extra.bias_stride.range)=96;
            m.reg(extra.bias_type.range)=bias_type;
            const auto bias_address=bias_base+(half ? 2 : 4)*b_index;
            m.memory.emplace(bias_address,half ? 0xfe00be00u : f32(3.25f)); // low half 0xbe00 = -1.5
            m.memory.emplace(scale_base+4*a_index,f32(0.75f));
            m.reg(staging_regs.bias)=0xbeef0000u;
            m.run(program);
            const std::vector<entry> expected{
                {event::buffer,bias_address,half ? 2u : 4u},
                {event::buffer,(has_scale ? scale_base : 0)+4*a_index,4},
                {event::barrier,0,0},{event::wait,1,0},
                {event::store,4*serial,4},{event::wait,0,0},{event::store,4*serial+expected_scale,4}};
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
    auto m=lane(serial,1,2,serial_register);
    m.reg(staging_input.batch.range)=2;
    m.reg(staging_input.size_m.range)=64;
    m.pair(extra.bias.range,bias_base);
    m.memory.emplace(bias_base+4*a_index,f32(2.0f));
    m.run(program);
    UNSCOPED_INFO("unstrided bias descriptor fallback");
    REQUIRE(m.reg(extra.bias_srd.range.part(2))==256);
    UNSCOPED_INFO("unstrided bias location");
    REQUIRE(m.lds.at(4*serial)==f32(2.0f));
}

void check_optimized(bool narrow) {
    auto optimized=input;
    optimized.labels={"label_Summation_End_OptNLL","label_LoadExternalEpilogueStruct",
        "label_LoadExternalEpilogueStructEnd","label_GSU_4"};
    auto staging_args=staging_input;
    staging_args.labels={"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"};
    if (narrow) {
        optimized.coordinates.tile[1]=staging_args.tile[1]=16;
        optimized.coordinates.serial.range=staging_args.serial.range=make_vector_register_operand(register_index{30});
        staging_args.lds.scale=512;
    }
    constexpr c::optimized_output_inputs store_args{
        {"sgprWorkGroup0",make_scalar_register_operand(register_index{2})},{"sgprStrideD1J",make_scalar_register_operand(register_index{42})},
        {{"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB","label_GW_B0_FD0_VW1_OptNLL_MB_Then"},
         "","label_GW_End"}};
    constexpr c::optimized_output_registers store_regs{{"vgprValuC",make_vector_register_operand(register_index{0},register_count{26})},
        make_vector_register_operand(register_index{10},register_count{2}),make_vector_register_operand(register_index{7}),make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{12}),make_vector_register_operand(register_index{13}),make_vector_register_operand(register_index{4}),make_scalar_register_operand(register_index{12})};

    const auto setup=c::emit_output_setup({0,4},optimized,regs,c::output_setup_entry::optimized);
    const auto staged=c::emit_output_staging(setup,staging_args,staging_regs,c::output_staging_entry::optimized);
    const auto stores=c::emit_optimized_output_stores(setup,staged.lds,store_args,store_regs);
    const program setup_program(setup.instructions),staging_program(staged.instructions),store_program(stores);
    if (narrow) {
        check_narrow_coordinates(setup,c::output_setup_entry::optimized,optimized.coordinates.serial.range);
        check_staging(setup,staged,staging_program,512,staging_args.serial.range);
    }

    constexpr u64 payload=0x123400000000ull,bias=0x123400010000ull,scale=0x123400020000ull;
    constexpr u64 d=0x1234fffffe00ull; // Second D row advance carries into the upper SRD word.
    constexpr std::array<u64,4> addresses{d+252,d+572,d+892,d+1212};
    const auto initial=[&](unsigned serial,unsigned type,unsigned bias_type) {
        auto m=lane(serial,1,2,optimized.coordinates.serial.range);
        m.reg(staging_args.size_m.range)=64;
        m.pair(input.argument_base.range,payload);
        m.reg(input.argument_type.range)=0x99000000u;
        m.reg(input.packed_gsu.range)=1;
        const std::array epilogue{static_cast<u32>(scale),static_cast<u32>(scale>>32),
            static_cast<u32>(bias),static_cast<u32>(bias>>32),bias_type,0u,f32(-0.5f),f32(0.75f),type};
        for (unsigned i=0;i<epilogue.size();++i) m.memory.emplace(payload+88+4*i,epilogue[i]);
        m.memory.emplace(bias+(bias_type==4 ? 2 : 4)*63,bias_type==4 ? 0xc400u : f32(-4.0f));
        m.memory.emplace(scale+4*63,f32(2.0f));
        return m;
    };
    // Four distinct pre-activation values (-1,0,1,2) expose swapped accumulators.
    struct activation_case { unsigned code; std::array<float,4> expected; };
    constexpr std::array cases{
        activation_case{0,{-1,0,1,2}},activation_case{3,{-0.158808f,0,0.841192f,1.954598f}},activation_case{5,{0,0,1,2}},
        activation_case{6,{0.2689414f,0.5f,0.7310586f,0.8807971f}},activation_case{11,{-0.2689414f,0,0.7310586f,1.7615942f}},
        activation_case{13,{-0.5f,0,0.75f,0.75f}},activation_case{0xcafeu,{-1,0,1,2}}};
    for (unsigned i=0;i<cases.size();++i) {
        const auto& test=cases[i];
        // Lane 31 stages M=63 for lane 79; lane 79 writes its four consecutive N elements.
        const unsigned bias_type=i%2==0 ? 0 : 4;
        auto stager=initial(31,test.code,bias_type);
        stager.run(setup_program);
        stager.run(staging_program);
        auto m=initial(79,test.code,bias_type);
        m.run(setup_program);
        UNSCOPED_INFO("optimized lane bindings");
        REQUIRE((coordinates(m,setup.lanes)==std::array<u32,4>{63,narrow ? 32u : 64u,0,0}));
        m.lds=std::move(stager.lds);
        m.pair(setup.store_descriptors[1].range,d);
        m.accumulators={f32(1.5f),f32(2.0f),f32(2.5f),f32(3.0f)};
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
            {event::barrier,0,0},{event::copy,0,10},{event::copy,1,11},
            {event::output,addresses[0],10},{event::output,addresses[1],11},
            {event::copy,2,10},{event::copy,3,11},{event::output,addresses[2],10},{event::output,addresses[3],11}};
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
    const auto setup=c::emit_output_setup({0,4},args,regs);
    check_narrow_coordinates(setup,c::output_setup_entry::ordinary,args.coordinates.serial.range);
    auto stage=staging_input;
    stage.tile[1]=16;
    stage.serial.range=make_vector_register_operand(register_index{30});
    stage.lds.scale=512;
    const auto staged=c::emit_output_staging(setup,stage,staging_regs,c::output_staging_entry::after_workspace_join);
    check_staging(setup,staged,program(staged.instructions),512,stage.serial.range);
}

} // namespace

TEST_CASE("Ordinary output setup maps each lane and binds output descriptors") {
    const auto setup=c::emit_output_setup({0,4},input,regs);
    check_coordinates(setup,program(setup.instructions));
}

TEST_CASE("Output setup loads the epilogue fields for the selected argument route") {
    const auto setup=c::emit_output_setup({0,4},input,regs);
    check_arguments(setup,program(setup.instructions));
}

TEST_CASE("Ordinary output stages bias and alpha vector scale in LDS") {
    const auto setup=c::emit_output_setup({0,4},input,regs);
    const auto staging=c::emit_output_staging(setup,staging_input,staging_regs,c::output_staging_entry::after_workspace_join);
    check_staging(setup,staging,program(staging.instructions));
}

TEST_CASE("Optimized output combines accumulator, scale, bias and activation before storing") {
    check_optimized(false);
}

TEST_CASE("Optimized output uses the 32x16 tile bindings and LDS layout") {
    check_optimized(true);
}

TEST_CASE("Ordinary output uses the 32x16 tile bindings and LDS layout") {
    check_narrow_ordinary();
}
