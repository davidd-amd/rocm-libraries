// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped-arguments.hpp"

#include <cassert>

namespace {

namespace c=tensilelite::codegen;

struct Machine {
    static constexpr std::uint64_t base=0x1fffffff8;
    std::array<std::optional<std::uint32_t>,128> scalars{}, pending{};
    std::vector<std::uint32_t> memory;
    std::vector<std::pair<unsigned,unsigned>> loads;
    bool scc=false;

    std::uint64_t read(c::Reg reg) const {
        assert(reg.width<=2);
        std::uint64_t value=0;
        for (unsigned i=0;i<reg.width;++i) {
            assert(!pending.at(reg.first+i));
            value|=std::uint64_t(scalars.at(reg.first+i).value())<<(i*32);
        }
        return value;
    }
    void write(c::Reg reg,std::uint64_t value) {
        for (unsigned i=0;i<reg.width;++i) {
            assert(!pending.at(reg.first+i));
            scalars.at(reg.first+i)=static_cast<std::uint32_t>(value>>(i*32));
        }
    }
    void wait() {
        for (unsigned i=0;i<pending.size();++i) if (pending[i]) {
            scalars[i]=pending[i];
            pending[i].reset();
        }
    }
    std::string execute(const c::KernelAssembly& fragment) {
        std::vector<c::Node> nodes;
        for (const auto& section:fragment.sections) {
            if (const auto* block=std::get_if<c::ReferenceInstructions>(&section))
                nodes.insert(nodes.end(),block->sequence.nodes().begin(),block->sequence.nodes().end());
            if (const auto* label=std::get_if<c::ReferenceLabel>(&section))
                nodes.emplace_back(c::Label{std::string(label->name)});
        }
        unsigned budget=500;
        for (std::size_t pc=0;pc<nodes.size();++pc) {
            assert(budget--);
            const auto* inst=std::get_if<c::Instruction>(&nodes[pc]);
            if (!inst) continue;
            const auto& op=inst->opcode;
            const auto& args=inst->operands;
            const auto value=[&](unsigned i) -> std::uint64_t {
                if (const auto* reg=std::get_if<c::Reg>(&args.at(i))) return read(*reg);
                return std::get<std::int64_t>(args.at(i));
            };
            const auto dest=[&] { return std::get<c::Reg>(args.at(0)); };
            const auto put=[&](std::uint64_t x) { write(dest(),x); };
            if (op=="s_branch" || op=="s_cbranch_scc1") {
                if (op=="s_cbranch_scc1" && !scc) continue;
                const auto& target=std::get<std::string>(args.at(0));
                const auto label=std::find_if(nodes.begin(),nodes.end(),[&](const auto& node) {
                    const auto* l=std::get_if<c::Label>(&node);
                    return l && l->name==target;
                });
                if (label==nodes.end()) return target;
                pc=label-nodes.begin();
            } else if (op.starts_with("s_load_dword")) {
                const auto address=value(1)+value(2);
                assert(address>=base && (address-base)%4==0);
                const auto byte=address-base;
                const auto width=dest().width;
                loads.emplace_back(byte,width*4);
                for (unsigned i=0;i<width;++i) {
                    assert(!pending.at(dest().first+i));
                    pending.at(dest().first+i)=memory.at(byte/4+i);
                }
            } else if (op=="s_waitcnt") {
                assert(std::get<std::string>(args.at(0))=="lgkmcnt(0)");
                wait();
            } else if (op=="s_mov_b32" || op=="s_mov_b64") put(value(1));
            else if (op=="s_cmp_eq_u32" || op=="s_cmpk_eq_u32") scc=value(0)==value(1);
            else if (op=="s_cmp_lt_u32") scc=value(0)<value(1);
            else if (op=="s_lshr_b32") put(value(1)>>value(2));
            else if (op=="s_mul_i32") put(value(1)*value(2));
            else if (op=="s_and_b32") {
                const auto bits=value(1)&value(2);
                put(bits);
                scc=bits!=0;
            } else if (op=="s_add_u32" || op=="s_addc_u32" || op=="s_lshl2_add_u32") {
                const auto sum=(value(1)<<(op=="s_lshl2_add_u32" ? 2 : 0))+value(2)+(op=="s_addc_u32" && scc);
                put(sum);
                scc=sum>>32;
            } else if (op=="s_sub_u32") {
                const auto a=value(1), b=value(2);
                put(a-b);
                scc=a>=b;
            } else assert(false);
        }
        return {};
    }
};

constexpr c::KernelEntryBindings entry{
    .argument_base={"mock_base",c::s(8,2)},
    .workgroups={"mock_flat",c::s(10,3)},
    .wgm={"mock_wgm",c::s(13)},
    .stagger={"mock_stagger",c::s(14)},
    .gsu={"mock_gsu",c::s(15)},
    .arg_type={"mock_type",c::s(16)},
    .serial={"mock_serial",c::v(0)},
    .gemm_count=c::s(17),.decoded_type=c::s(18),.workgroup_count=c::s(19),.inline_payload=c::s(20,22),
};
constexpr c::GroupedSelectionRegisters registers{
    c::s(42,2),c::s(44,4),c::s(20),c::s(21),c::s(22),c::s(23),c::s(24),c::s(25),c::s(26),c::s(27),
};
constexpr c::PackedLoadRegisters destinations{{
    c::s(44),c::s(45),c::s(46),c::s(47),c::s(56,2),c::s(58,2),c::s(68,2),c::s(66,2),
    c::s(60,2),c::s(62,2),c::s(74,2),c::s(70,2),c::s(64),c::s(65)
}};
constexpr c::GroupedLabels labels{
    "select", "external_prefetch", "common_prefetch", "scan", "last", "found",
    "external_load", "loaded", "joined"
};

Machine workload(unsigned prefix,unsigned stride,unsigned global,std::initializer_list<unsigned> widths,
    unsigned arg_type,unsigned split=1) {
    Machine m;
    m.memory.resize((prefix+stride*widths.size())/4);
    for (unsigned i=0;i<prefix/4;++i) m.memory.at(i)=0xbadf1a6; // Not part of the loaded record.
    unsigned record=0;
    for (const auto width:widths) {
        const auto start=(prefix+record*stride)/4;
        for (unsigned i=0;i<stride/4;++i) m.memory[start+i]=record*0x100+i;
        m.memory[start]=width;
        m.memory[start+1]=23;
        m.memory[start+2]=1;
        ++record;
    }
    m.write(entry.argument_base.range,m.base);
    m.write(entry.gemm_count,widths.size());
    m.write(entry.arg_type.range,0x12a00|arg_type);
    m.write(entry.gsu.range,0xa000|split);
    m.write(entry.workgroups.range.part(0),global);
    return m;
}

void check_packed(const c::GroupedSelection& selection,const c::RoutedArguments& routed, Machine m,
    unsigned index,unsigned local,unsigned record_byte,unsigned width) {
    assert(m.execute(selection.instructions).empty());
    assert(m.read(selection.problem_index)==index && m.read(selection.local_workgroup)==local);
    assert(m.read(selection.table_base.range)==m.base);
    assert(m.execute(routed.instructions)=="loaded");
    assert(routed.form==c::ArgumentForm::GroupedPacked && !routed.pointer_array_offsets);
    assert(routed.grouped->record_stride==124);
    assert(m.read(routed.grouped->record_displacement)==index*124);
    assert(m.read(routed.grouped->record_base.range)==m.base+record_byte);
    assert(m.read(routed.grouped->local_workgroup)==local);
    assert((m.loads.at(m.loads.size()-2)==std::pair{record_byte+16,64u}));
    assert((m.loads.back()==std::pair{record_byte+80,8u}));
    const auto& f=routed.fields;
    assert(m.pending[f.a.first] && m.pending[f.stride_c.first]);
    m.wait();
    const auto marker=index*0x100;
    assert(m.read(f.m)==width && m.read(f.n)==23 && m.read(f.batch)==1 && m.read(f.k)==marker+3);
    const auto pair=[&](unsigned dword) { return (std::uint64_t(marker+dword+1)<<32)|(marker+dword); };
    assert(m.read(f.a)==pair(4) && m.read(f.b)==pair(6) && m.read(f.d)==pair(14) && m.read(f.c)==pair(16));
    assert(m.read(f.stride_a)==pair(8) && m.read(f.stride_b)==pair(10));
    assert(m.read(f.stride_d)==pair(18) && m.read(f.stride_c)==pair(20));
    assert(m.read(f.alpha)==marker+12 && m.read(f.beta)==marker+13);
}

template<class F> void rejects(F call) {
    try { call(); assert(false); }
    catch (const std::invalid_argument&) {}
}

} // namespace

int main() {
    // Keep independent argument geometry and register inputs, and use a
    // caller-owned layout whose last field is irrelevant to this emission.
    auto layout=tensilelite::app::k0_packed_record;
    layout.fields.slots.back().argument.name="mock_activation_type";
    const auto selection=c::emit_grouped_selection(entry,{124,228},registers,labels);
    const auto routed=c::emit_grouped_arguments(selection,layout,destinations);
    check_packed(selection,routed,workload(8,124,1,{33,65},1),0,1,8,33);
    check_packed(selection,routed,workload(8,124,2,{33,65},1),1,0,132,65);
    check_packed(selection,routed,workload(8,124,3,{33,65},1),1,1,132,65);
    check_packed(selection,routed,workload(12,124,2,{33,0,65},1),2,0,260,65);
    check_packed(selection,routed,workload(8,124,0,{0,65},1),1,0,132,65);
    check_packed(selection,routed,workload(4,124,2,{65},1),0,2,4,65);

    auto external=workload(0,228,4,{33,65},2,2);
    assert(external.execute(selection.instructions)=="external_load");
    assert(external.read(selection.problem_index)==1 && external.read(selection.local_workgroup)==0);
    assert(external.read(selection.dimensions.part(0))==65);
    assert((external.loads==std::vector<std::pair<unsigned,unsigned>>{{0,16},{228,16}}));

    auto bad_registers=registers;
    bad_registers.route=entry.arg_type.range;
    rejects([&] { (void)c::emit_grouped_selection(entry,{124,228},bad_registers,labels); });
    bad_registers=registers;
    bad_registers.walk_base=c::s(40);
    rejects([&] { (void)c::emit_grouped_selection(entry,{124,228},bad_registers,labels); });
    auto bad_destinations=destinations;
    bad_destinations.fields.b=c::s(47,2);
    rejects([&] { (void)c::emit_grouped_arguments(selection,layout,bad_destinations); });
    auto bad_layout=layout;
    bad_layout.fields.slots[4].offset=20;
    rejects([&] { (void)c::emit_grouped_arguments(selection,bad_layout,destinations); });
    rejects([&] {
        const auto wrong_stride=c::emit_grouped_selection(entry,{128,228},registers,labels);
        (void)c::emit_grouped_arguments(wrong_stride,layout,destinations);
    });
}
