// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-external-arguments.hpp"
#include "app/k0-launch-fields.hpp"
#include "optimized-output.hpp"
#include "output-setup-test-model.hpp"

#include <bit>
#include <cmath>
#include <iostream>
#include <map>
#include <tuple>

namespace {

namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
using c::s;
using c::v;
using U32=std::uint32_t;
using U64=std::uint64_t;

constexpr c::OutputSetupInputs input{
    {{"vgprSerial",v(26)},{"sgprWorkGroup0",s(2)},{"sgprWorkGroup1",s(3)},
        {"sgprStrideC1J",s(44)},{"sgprStrideD1J",s(42)}},
    {"sgprKernArgAddress",s(0,2)},{"sgprArgType",s(5)},{"sgprGSU",s(46)},
    {{{"sgprSrdC",s(20,4)},{"sgprSrdD",s(16,4)}}},
    c::output_setup_loads(app::k0_launch_argument_layout,app::k0_external_record),
    {"label_Summation_End_7","label_LoadExternalEpilogueStruct_1","label_LoadExternalEpilogueStructEnd_1","label_GSU_4"},
    {"sgprWGM","sgprLoopCounterL","sgprOrigLoopCounter","sgprAddressA","sgprAddressB","sgprStridesA","sgprStridesB",
     "sgprStaggerUIter","sgprSrdA","sgprSrdB","sgprShadowLimitA","sgprShadowLimitB","sgprWrapUA","sgprWrapUB",
     "sgprGlobalReadIncsA","sgprGlobalReadIncsB","sgprScalarGlobalReadOffsetA","sgprScalarGlobalReadOffsetB"},
    c::SplitEncoding::Version3};
constexpr c::OutputSetupRegisters regs{{{v(0),v(1),v(2),v(3)},v(4),v(5),s(8)},
    {{"sgprAddressScaleAlphaVec",s(48,2)},{"sgprAddressBias",s(50,2)},{"sgprBiasType",s(52)},{"sgprBiasStride",s(53)},
     {"sgpractivationAlpha",s(54)},{"sgpractivationBeta",s(55)},{"sgprActivationType",s(56)},
     {"sgprSrdScaleAlphaVec",s(28,4)},{"sgprSrdBias",s(32,4)}}};
constexpr c::OutputStagingInputs staging_input{
    {"vgprSerial",v(26)},{"sgprWorkGroup0",s(2)},{"sgprWorkGroup1",s(3)},
    {"sgprWorkGroup2",s(4)},{"sgprSizeI",s(24)},{"Srd127_96",0x20000},
    {"label_Load_Biasf32_0_1","label_Load_Biasf16_0_1","label_Load_Bias_End_1"}};
constexpr c::OutputStagingRegisters staging_regs{v(4),v(5),v(6),v(7),v(8),s(8)};

using namespace tensilelite::test::output_setup;

Machine lane(unsigned serial,unsigned tile_x,unsigned tile_y,c::Reg serial_register=input.coordinates.serial.range) {
    Machine m;
    m.reg(serial_register)=serial;
    m.reg(input.coordinates.mapped_x.range)=tile_x;
    m.reg(input.coordinates.mapped_y.range)=tile_y;
    m.reg(input.coordinates.stride_c.range)=64;
    m.reg(input.coordinates.stride_d.range)=80;
    return m;
}

std::array<U32,4> coordinates(Machine& machine,const c::OutputLanes& lanes) {
    return {machine.reg(lanes.m),machine.reg(lanes.n),machine.reg(lanes.c_row),machine.reg(lanes.d_row)};
}

void check_coordinates(const c::OutputSetup& setup,const Program& program) {
    std::array<unsigned,1024> coverage{};
    for (unsigned serial=0;serial<256;++serial) {
        auto machine=lane(serial,1,2);
        machine.reg(input.packed_gsu.range)=2;
        machine.run(program);
        auto [m,n,c_row,d_row]=coordinates(machine,setup.lanes);
        require(m>=32 && m<64 && n>=64 && n+3<96,"out-of-tile lane mapping");
        require(c_row==(n-64)*64 && d_row==(n-64)*80,"row product must leave tile Y to the descriptor");
        for (unsigned j=0;j<4;++j) ++coverage.at((n-64+j)*32+(m-32));
    }
    for (unsigned count:coverage) require(count==1,"output coordinates must cover each element exactly once");

    constexpr std::array cases{
        std::tuple{79u,1u,2u,std::array<U32,4>{63,64,0,0}},
        std::tuple{255u,1u,0u,std::array<U32,4>{63,28,1792,2240}},
        std::tuple{0u,1u,1u,std::array<U32,4>{32,32,0,0}}};
    for (const auto& [serial,x,y,expected]:cases) {
        auto machine=lane(serial,x,y);
        machine.reg(input.packed_gsu.range)=2;
        machine.run(program);
        const auto actual=coordinates(machine,setup.lanes);
        require(actual==expected,"pinned lane binding");
        const auto [m,n,c_row,d_row]=actual;
        std::array<U32,4> c_bytes{},d_bytes{};
        std::array<bool,4> visible{};
        for (unsigned i=0;i<4;++i) {
            c_bytes[i]=4*(m+c_row+i*64);
            d_bytes[i]=4*(m+d_row+i*80);
            visible[i]=m<33 && n+i<34;
        }
        if (serial==79)
            require(d_bytes==std::array<U32,4>{252,572,892,1212},"descriptor relative D offsets");
        if (serial==255)
            require(d_bytes==std::array<U32,4>{9212,9532,9852,10172},"last lane D offsets");
        if (serial==0) {
            require(c_bytes==std::array<U32,4>{128,384,640,896},"descriptor relative C offsets");
            require(d_bytes==std::array<U32,4>{128,448,768,1088},"edge lane D offsets");
            // Later store variants emit the actual EXEC mask. Setup supplies the coordinates.
            require(visible==std::array{true,true,false,false},"edge clipping inputs");
        }
    }
    require(setup.accumulators.first==0 && setup.accumulators.width==4,"accumulator handoff");
    for (unsigned i=0;i<2;++i) {
        const auto actual=setup.store_descriptors[i].range, expected=input.store_descriptors[i].range;
        require(actual.bank==expected.bank && actual.first==expected.first && actual.width==expected.width,
            "descriptor handoff");
    }
}

void check_narrow_coordinates(const c::OutputSetup& setup,c::OutputSetupEntry entry,c::Reg serial_register) {
    const Program program(setup.instructions);
    std::array<unsigned,512> coverage{};
    for (unsigned serial=0;serial<128;++serial) {
        auto m=lane(serial,1,2,serial_register);
        if (entry==c::OutputSetupEntry::ordinary) m.reg(input.packed_gsu.range)=2;
        else for (unsigned i=0;i<9;++i) m.memory.emplace(88+4*i,0);
        m.run(program);
        const auto [x,y,c_row,d_row]=coordinates(m,setup.lanes);
        require(x>=32 && x<64 && y>=32 && y+3<48,"32x16 lane coordinates");
        require(c_row==(y-32)*64 && d_row==(y-32)*80,"32x16 descriptor relative rows");
        for (unsigned i=0;i<4;++i) ++coverage.at((y-32+i)*32+x-32);
    }
    for (unsigned count:coverage) require(count==1,"32x16 outputs cover the tile exactly once");
}

void check_arguments(const c::OutputSetup& setup,const Program& program) {
    constexpr U64 launch=0x123400001000ull, grouped_payload=0x123400002000ull, record0=0x123400003000ull;
    constexpr U64 selected=record0+2*228;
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
                m.reg(s(48+i))=0x7e010000u|i;
            }
            m.run(program);
            const auto expected=split!=1 ? std::vector<Entry>{} : type==2
                ? std::vector<Entry>{{Event::arguments,selected+144,16},{Event::arguments,selected+160,8},
                      {Event::arguments,selected+184,8},{Event::arguments,selected+192,4}}
                : type==1 ? std::vector<Entry>{{Event::arguments,grouped_payload+88,32},{Event::arguments,grouped_payload+120,4}}
                : std::vector<Entry>{{Event::arguments,launch+104,32},{Event::arguments,launch+136,4}};
            require(m.events==expected,"epilogue load byte ranges and selected base");
            for (unsigned i=0;i<fields.size();++i)
                require(m.reg(s(48+i))==(split==1 ? (0x91000000u|type<<16|i) : (0x7e010000u|i)),
                    "epilogue scalar load results");
            require(coordinates(m,setup.lanes)==std::array<U32,4>{63,64,0,0},
                "both split arms supply the lane bindings");
        }
    }
}

void check_staging(const c::OutputSetup& setup,const c::OutputStaging& staging,const Program& program,
    unsigned expected_scale=1024,c::Reg serial_register=staging_input.serial.range) {
    require(staging.lds.bias==0 && staging.lds.scale==expected_scale,"staging LDS handoff");
    constexpr U64 bias_base=0x123400010000ull,scale_base=0x123400020000ull;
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
            const std::vector<Entry> expected{
                {Event::buffer,bias_address,half ? 2u : 4u},
                {Event::buffer,(has_scale ? scale_base : 0)+4*a_index,4},
                {Event::barrier,0,0},{Event::wait,1,0},
                {Event::store,4*serial,4},{Event::wait,0,0},{Event::store,4*serial+expected_scale,4}};
            require(m.events==expected,"global read, barrier, wait and LDS store order");
            require(m.lds.at(4*serial)==f32(half ? -1.5f : 3.25f),"bias LDS value");
            require(m.lds.at(4*serial+expected_scale)==f32(has_scale ? 0.75f : 1.0f),"scale LDS value and fallback");
            require(m.reg(extra.bias_srd.range.part(2))==288u*(half ? 2u : 4u),"bias descriptor byte bound");
            require(m.reg(extra.scale_srd.range.part(2))==(has_scale ? 256u : 0u),"scale descriptor byte bound");
        }
    }
    // Bias with no batch stride uses the M bound and no batch offset.
    auto m=lane(serial,1,2,serial_register);
    m.reg(staging_input.batch.range)=2;
    m.reg(staging_input.size_m.range)=64;
    m.pair(extra.bias.range,bias_base);
    m.memory.emplace(bias_base+4*a_index,f32(2.0f));
    m.run(program);
    require(m.reg(extra.bias_srd.range.part(2))==256,"unstrided bias descriptor fallback");
    require(m.lds.at(4*serial)==f32(2.0f),"unstrided bias location");
}

void check_optimized(bool narrow) {
    auto optimized=input;
    optimized.labels={"label_Summation_End_OptNLL","label_LoadExternalEpilogueStruct",
        "label_LoadExternalEpilogueStructEnd","label_GSU_4"};
    auto staging_args=staging_input;
    staging_args.labels={"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"};
    if (narrow) {
        optimized.coordinates.tile[1]=staging_args.tile[1]=16;
        optimized.coordinates.serial.range=staging_args.serial.range=v(30);
        staging_args.lds.scale=512;
    }
    constexpr c::OptimizedOutputInputs store_args{
        {"sgprWorkGroup0",s(2)},{"sgprStrideD1J",s(42)},
        {{"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB","label_GW_B0_FD0_VW1_OptNLL_MB_Then"},
         "","label_GW_End"}};
    constexpr c::OptimizedOutputRegisters store_regs{{"vgprValuC",v(0,26)},
        v(10,2),v(7),v(9),v(12),v(13),v(4),s(12)};

    const auto setup=c::emit_output_setup({0,4},optimized,regs,c::OutputSetupEntry::optimized);
    const auto staged=c::emit_output_staging(setup,staging_args,staging_regs,c::OutputStagingEntry::optimized);
    const auto stores=c::emit_optimized_output_stores(setup,staged.lds,store_args,store_regs);
    const Program setup_program(setup.instructions),staging_program(staged.instructions),store_program(stores);
    if (narrow) {
        check_narrow_coordinates(setup,c::OutputSetupEntry::optimized,optimized.coordinates.serial.range);
        check_staging(setup,staged,staging_program,512,staging_args.serial.range);
    }

    constexpr U64 payload=0x123400000000ull,bias=0x123400010000ull,scale=0x123400020000ull;
    constexpr U64 d=0x1234fffffe00ull; // Second D row advance carries into the upper SRD word.
    constexpr std::array<U64,4> addresses{d+252,d+572,d+892,d+1212};
    const auto initial=[&](unsigned serial,unsigned type,unsigned bias_type) {
        auto m=lane(serial,1,2,optimized.coordinates.serial.range);
        m.reg(staging_args.size_m.range)=64;
        m.pair(input.argument_base.range,payload);
        m.reg(input.argument_type.range)=0x99000000u;
        m.reg(input.packed_gsu.range)=1;
        const std::array epilogue{static_cast<U32>(scale),static_cast<U32>(scale>>32),
            static_cast<U32>(bias),static_cast<U32>(bias>>32),bias_type,0u,f32(-0.5f),f32(0.75f),type};
        for (unsigned i=0;i<epilogue.size();++i) m.memory.emplace(payload+88+4*i,epilogue[i]);
        m.memory.emplace(bias+(bias_type==4 ? 2 : 4)*63,bias_type==4 ? 0xc400u : f32(-4.0f));
        m.memory.emplace(scale+4*63,f32(2.0f));
        return m;
    };
    // Four distinct pre-activation values (-1,0,1,2) expose swapped accumulators.
    struct Case { unsigned code; std::array<float,4> expected; };
    constexpr std::array cases{
        Case{0,{-1,0,1,2}},Case{3,{-0.158808f,0,0.841192f,1.954598f}},Case{5,{0,0,1,2}},
        Case{6,{0.2689414f,0.5f,0.7310586f,0.8807971f}},Case{11,{-0.2689414f,0,0.7310586f,1.7615942f}},
        Case{13,{-0.5f,0,0.75f,0.75f}},Case{0xcafeu,{-1,0,1,2}}};
    for (unsigned i=0;i<cases.size();++i) {
        const auto& test=cases[i];
        // Lane 31 stages M=63 for lane 79; lane 79 writes its four consecutive N elements.
        const unsigned bias_type=i%2==0 ? 0 : 4;
        auto stager=initial(31,test.code,bias_type);
        stager.run(setup_program);
        stager.run(staging_program);
        auto m=initial(79,test.code,bias_type);
        m.run(setup_program);
        require(coordinates(m,setup.lanes)==std::array<U32,4>{63,narrow ? 32u : 64u,0,0},"optimized lane bindings");
        m.lds=std::move(stager.lds);
        m.pair(setup.store_descriptors[1].range,d);
        m.accumulators={f32(1.5f),f32(2.0f),f32(2.5f),f32(3.0f)};
        m.events.clear();
        m.run(store_program);
        require(m.ended,"optimized output reaches kernel end");
        require(m.d_stores.size()==4,"optimized arm writes four D words");
        for (unsigned j=0;j<4;++j)
            require(std::abs(std::bit_cast<float>(m.d_stores.at(addresses[j]))-test.expected[j])<2e-6f,
                "optimized activation result");
        const std::vector<Entry> planned{
            {Event::barrier,0,0},{Event::copy,0,10},{Event::copy,1,11},
            {Event::output,addresses[0],10},{Event::output,addresses[1],11},
            {Event::copy,2,10},{Event::copy,3,11},{Event::output,addresses[2],10},{Event::output,addresses[3],11}};
        require(m.events==planned,"optimized LDS barrier, accumulator copy and D store order");
        require(m.pair(setup.store_descriptors[1].range)==d+960,"optimized D SRD advances by exactly three rows");
    }
}

void check_narrow_ordinary() {
    auto args=input;
    args.coordinates.tile[1]=16;
    args.coordinates.serial.range=v(30);
    const auto setup=c::emit_output_setup({0,4},args,regs);
    check_narrow_coordinates(setup,c::OutputSetupEntry::ordinary,args.coordinates.serial.range);
    auto stage=staging_input;
    stage.tile[1]=16;
    stage.serial.range=v(30);
    stage.lds.scale=512;
    const auto staged=c::emit_output_staging(setup,stage,staging_regs,c::OutputStagingEntry::after_workspace_join);
    check_staging(setup,staged,Program(staged.instructions),512,stage.serial.range);
}

} // namespace

int main() try {
    const auto setup=c::emit_output_setup({0,4},input,regs);
    const Program setup_program(setup.instructions);
    check_coordinates(setup,setup_program);
    check_arguments(setup,setup_program);
    const auto staging=c::emit_output_staging(setup,staging_input,staging_regs,c::OutputStagingEntry::after_workspace_join);
    check_staging(setup,staging,Program(staging.instructions));
    check_optimized(false);
    check_optimized(true);
    check_narrow_ordinary();
    std::cout<<"ordinary and optimized output setup, staging and store literals passed\n";
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
