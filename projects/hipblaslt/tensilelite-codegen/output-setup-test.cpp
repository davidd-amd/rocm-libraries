// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-external-arguments.hpp"
#include "app/k0-launch-fields.hpp"
#include "optimized-output.hpp"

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

void require(bool condition,std::string_view description) {
    if (!condition) throw std::runtime_error(std::string(description));
}

enum class Event { arguments, buffer, barrier, wait, store, copy, output };
using Entry=std::tuple<Event,U64,unsigned>;

struct Program {
    std::map<std::string_view,std::size_t> labels;
    std::vector<std::pair<const c::Instruction*,const c::ReferenceNodeStyle*>> instructions;

    explicit Program(const c::KernelAssembly& assembly) {
        for (const auto& section:assembly.sections) {
            if (const auto* label=std::get_if<c::ReferenceLabel>(&section))
                require(labels.emplace(label->name,instructions.size()).second,"duplicate label");
            if (const auto* body=std::get_if<c::ReferenceInstructions>(&section)) {
                require(body->sequence.nodes().size()==body->styles.size(),"missing instruction style");
                for (unsigned i=0;i<body->styles.size();++i)
                    instructions.emplace_back(&std::get<c::Instruction>(body->sequence.nodes()[i]),&body->styles[i]);
            }
        }
    }
};

U32 f32(float value) { return std::bit_cast<U32>(value); }

// Only interprets the uniform scalar and single lane instructions used by
// these cases. A buffer read is resolved immediately and its wait is logged;
// exact instruction and hazard verification belongs to the gfx950 probe.
struct Machine {
    std::array<U32,c::kPrototypeRegisterBound> scalars{},vectors{};
    std::array<U32,4> accumulators{};
    std::map<U64,U32> memory,lds,d_stores;
    std::vector<Entry> events;
    bool scc=false,ended=false;

    U32& reg(c::Reg r) {
        return (r.bank==c::Bank::Scalar ? scalars : vectors).at(r.first);
    }

    U64 pair(c::Reg r) {
        return reg(r.part(0))|(U64(reg(r.part(1)))<<32);
    }

    void pair(c::Reg r,U64 n) {
        reg(r.part(0))=static_cast<U32>(n);
        reg(r.part(1))=static_cast<U32>(n>>32);
    }

    void run(const Program& program) {
        unsigned budget=256;
        for (std::size_t pc=0;pc<program.instructions.size();) {
            require(budget--!=0,"output setup or staging did not finish");
            const auto [inst,style]=program.instructions[pc++];
            const auto& op=inst->opcode;
            const auto operand=[&](unsigned i) { return std::get<c::Reg>(inst->operands.at(i)); };
            const auto value=[&](unsigned i) -> U32 {
                const auto& item=inst->operands.at(i);
                if (const auto* r=std::get_if<c::Reg>(&item)) return reg(*r);
                if (const auto* n=std::get_if<std::int64_t>(&item)) return static_cast<U32>(*n);
                require(std::get<std::string>(item)=="1.0","unexpected literal");
                return f32(1.0f);
            };
            const auto floating=[&](unsigned i) {
                if (const auto* token=std::get_if<std::string>(&inst->operands.at(i))) {
                    if (token->starts_with("0x")) return std::bit_cast<float>(static_cast<U32>(std::stoul(*token,nullptr,16)));
                    return std::stof(*token);
                }
                return std::bit_cast<float>(value(i));
            };
            const auto put=[&](U32 n) { reg(operand(0))=n; };
            if (op=="s_branch" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1") {
                if ((op=="s_cbranch_scc0" && scc) || (op=="s_cbranch_scc1" && !scc)) continue;
                pc=program.labels.at(std::get<std::string>(inst->operands[0]));
            } else if (op=="s_setprio") require(value(0)==0,"ordinary exit priority");
            else if (op=="s_endpgm") { ended=true; return; }
            else if (op=="s_nop") require(value(0)==0,"unexpected output nop immediate");
            else if (op=="s_waitcnt") {
                const auto& wait=std::get<std::string>(inst->operands[0]);
                require(wait=="vmcnt(1)" || wait=="vmcnt(0)" || wait=="lgkmcnt(0)","unexpected output wait");
                if (wait=="lgkmcnt(0)") continue;
                events.emplace_back(Event::wait,wait=="vmcnt(1)" ? 1 : 0,0);
            } else if (op=="s_barrier") events.emplace_back(Event::barrier,0,0);
            else if (op=="s_mov_b32") put(value(1));
            else if (op=="s_mov_b64") pair(operand(0),pair(operand(1)));
            else if (op=="s_and_b32" || op=="v_and_b32") {
                const auto bits=value(1)&value(2);
                if (op=="s_and_b32") scc=bits!=0;
                put(bits);
            } else if (op=="s_cmp_eq_u32" || op=="s_cmpk_eq_u32") scc=value(0)==value(1);
            else if (op=="s_cmp_eq_u64") scc=pair(operand(0))==value(1);
            else if (op=="s_cmpk_lg_u32") scc=value(0)!=value(1);
            else if (op=="s_cselect_b32") put(value(scc ? 1 : 2));
            else if (op=="s_mul_i32" || op=="v_mul_lo_u32") put(value(1)*value(2));
            else if (op=="s_add_u32" || op=="s_addc_u32" || op=="v_add_u32") {
                const U64 sum=U64(value(1))+value(2)+(op=="s_addc_u32" && scc);
                if (op!="v_add_u32") scc=sum>0xffffffffu;
                put(static_cast<U32>(sum));
            } else if (op=="v_lshrrev_b32") put(value(2)>>(value(1)&31));
            else if (op=="v_sub_u32") put(value(1)-value(2));
            else if (op=="s_lshl_b32") put(value(1)<<(value(2)&31));
            else if (op=="v_lshlrev_b32") put(value(2)<<(value(1)&31));
            else if (op=="v_add_lshl_u32") put((value(1)+value(2))<<(value(3)&31));
            else if (op.starts_with("s_load_dword")) {
                const auto dest=operand(0);
                const unsigned words=op=="s_load_dwordx8" ? 8 : op=="s_load_dwordx4" ? 4 : op=="s_load_dwordx2" ? 2 : 1;
                require(dest.width==words,"scalar load register width");
                const auto address=pair(operand(1))+value(2);
                events.emplace_back(Event::arguments,address,4*words);
                for (unsigned i=0;i<words;++i) reg(dest.part(i))=memory.at(address+4*i);
            } else if (op=="buffer_load_dword" || op=="buffer_load_short_d16") {
                const auto offset=style->memory_offset.value();
                const unsigned bytes=op=="buffer_load_dword" ? 4 : 2;
                require(offset.offen,"buffer reads must use the vector byte offset");
                const auto srd=operand(2);
                const U64 relative=U64(value(1))+value(3)+offset.bytes;
                const auto address=pair(srd)+relative;
                events.emplace_back(Event::buffer,address,bytes);
                const auto data=relative+bytes<=reg(srd.part(2)) ? memory.at(address) : 0;
                put(bytes==2 ? (value(0)&0xffff0000u)|(data&0xffffu) : data);
            } else if (op=="v_cvt_f32_f16") {
                require(std::get<c::ReferenceSourceWord>(style->modifier.value())==c::ReferenceSourceWord::low,
                    "FP16 bias must come from the low half");
                const auto bits=value(1)&0xffffu;
                const unsigned exponent=(bits>>10)&31;
                require(exponent!=31,"fixture uses finite FP16 bias");
                const float fraction=static_cast<float>((bits&1023u)+(exponent ? 1024u : 0u));
                const auto biased_power=exponent ? static_cast<int>(exponent)-25 : -24;
                put(f32(std::ldexp(bits&0x8000u ? -fraction : fraction,biased_power)));
            } else if (op=="v_cmp_gt_u32") pair(operand(0),value(1)>value(2) ? 1 : 0);
            else if (op=="v_cndmask_b32") put(value(pair(operand(3))&1u ? 2 : 1));
            else if (op=="ds_write_b32") {
                const auto address=U64(value(0))+style->memory_offset.value().bytes;
                events.emplace_back(Event::store,address,4);
                require(lds.emplace(address,value(1)).second,"overlapping LDS stores");
            } else if (op=="ds_read_b32") put(lds.at(U64(value(1))+style->memory_offset.value().bytes));
            else if (op=="v_accvgpr_read_b32") {
                const auto& name=std::get<std::string>(inst->operands.at(1));
                require(name.starts_with("acc"),"expected explicit accumulator");
                const auto index=std::stoul(name.substr(3));
                events.emplace_back(Event::copy,index,operand(0).first);
                put(accumulators.at(index));
            } else if (op=="buffer_store_dword") {
                const auto offset=style->memory_offset.value();
                require(offset.offen,"D output must use the vector byte offset");
                const auto address=pair(operand(2))+value(1)+value(3)+offset.bytes;
                events.emplace_back(Event::output,address,operand(0).first);
                require(d_stores.emplace(address,value(0)).second,"overlapping D stores");
            } else if (op=="v_mul_f32") put(f32(floating(1)*floating(2)));
            else if (op=="v_add_f32") put(f32(floating(1)+floating(2)));
            else if (op=="v_fma_f32") put(f32(std::fma(floating(1),floating(2),floating(3))));
            else if (op=="v_min_f32") put(f32(std::min(floating(1),floating(2))));
            else if (op=="v_max_f32") put(f32(std::max(floating(1),floating(2))));
            else if (op=="v_exp_f32") put(f32(std::exp2(floating(1))));
            else if (op=="v_rcp_f32") put(f32(1.0f/floating(1)));
            else throw std::runtime_error("unmodeled output instruction: "+op);
        }
    }
};

Machine lane(unsigned serial,unsigned tile_x,unsigned tile_y) {
    Machine m;
    m.reg(input.coordinates.serial.range)=serial;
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

void check_staging(const c::OutputSetup& setup,const c::OutputStaging& staging,const Program& program) {
    require(staging.lds.bias==0 && staging.lds.scale==1024,"staging LDS handoff");
    constexpr U64 bias_base=0x123400010000ull,scale_base=0x123400020000ull;
    // Tile X 1, batch 2, stride 96, serial 7: bias index 231, scale index 39.
    constexpr unsigned serial=7, b_index=231, a_index=39;
    const auto& extra=setup.epilogue;
    for (unsigned bias_type:{0,4}) {
        for (bool has_scale:{false,true}) {
            const bool half=bias_type==4;
            auto m=lane(serial,1,2);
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
                {Event::store,4*serial,4},{Event::wait,0,0},{Event::store,4*serial+1024,4}};
            require(m.events==expected,"global read, barrier, wait and LDS store order");
            require(m.lds.at(4*serial)==f32(half ? -1.5f : 3.25f),"bias LDS value");
            require(m.lds.at(4*serial+1024)==f32(has_scale ? 0.75f : 1.0f),"scale LDS value and fallback");
            require(m.reg(extra.bias_srd.range.part(2))==288u*(half ? 2u : 4u),"bias descriptor byte bound");
            require(m.reg(extra.scale_srd.range.part(2))==(has_scale ? 256u : 0u),"scale descriptor byte bound");
        }
    }
    // Bias with no batch stride uses the M bound and no batch offset.
    auto m=lane(serial,1,2);
    m.reg(staging_input.batch.range)=2;
    m.reg(staging_input.size_m.range)=64;
    m.pair(extra.bias.range,bias_base);
    m.memory.emplace(bias_base+4*a_index,f32(2.0f));
    m.run(program);
    require(m.reg(extra.bias_srd.range.part(2))==256,"unstrided bias descriptor fallback");
    require(m.lds.at(4*serial)==f32(2.0f),"unstrided bias location");
}

void check_optimized() {
    auto optimized=input;
    optimized.labels={"label_Summation_End_OptNLL","label_LoadExternalEpilogueStruct",
        "label_LoadExternalEpilogueStructEnd","label_GSU_4"};
    auto staging_args=staging_input;
    staging_args.labels={"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"};
    constexpr c::OptimizedOutputInputs store_args{
        {"sgprWorkGroup0",s(2)},{"sgprStrideD1J",s(42)},
        {{"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB","label_GW_B0_FD0_VW1_OptNLL_MB_Then"},
         {"label_Activation_None","label_Activation_Gelu","label_Activation_Relu","label_Activation_Sigmoid",
          "label_Activation_Silu","label_Activation_Clamp"},"label_Activation_End","label_GW_End"}};
    constexpr c::OptimizedOutputRegisters store_regs{{"vgprValuC",v(0,26)},
        v(10,2),v(7),v(9),v(12),v(13),v(4),s(12)};

    const auto setup=c::emit_output_setup({0,4},optimized,regs,c::OutputSetupEntry::optimized);
    const auto staged=c::emit_output_staging(setup,staging_args,staging_regs,c::OutputStagingEntry::optimized);
    const auto stores=c::emit_optimized_output_stores(setup,staged.lds,store_args,store_regs);
    const Program setup_program(setup.instructions),staging_program(staged.instructions),store_program(stores);

    constexpr U64 payload=0x123400000000ull,bias=0x123400010000ull,scale=0x123400020000ull;
    constexpr U64 d=0x1234fffffe00ull; // Second D row advance carries into the upper SRD word.
    constexpr std::array<U64,4> addresses{d+252,d+572,d+892,d+1212};
    const auto initial=[&](unsigned serial,unsigned type,unsigned bias_type) {
        auto m=lane(serial,1,2);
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
        require(coordinates(m,setup.lanes)==std::array<U32,4>{63,64,0,0},"optimized lane bindings");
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

} // namespace

int main() try {
    const auto setup=c::emit_output_setup({0,4},input,regs);
    const Program setup_program(setup.instructions);
    check_coordinates(setup,setup_program);
    check_arguments(setup,setup_program);
    const auto staging=c::emit_output_staging(setup,staging_input,staging_regs,c::OutputStagingEntry::after_workspace_join);
    check_staging(setup,staging,Program(staging.instructions));
    check_optimized();
    std::cout<<"ordinary and optimized output setup, staging and store literals passed\n";
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
