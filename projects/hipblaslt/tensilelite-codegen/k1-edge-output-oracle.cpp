// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k1-edge-output.hpp"
#include "batch-test-machine.hpp"

#include <bit>
#include <deque>
#include <iostream>
#include <set>

namespace cg=tensilelite::codegen;
namespace {
constexpr unsigned origin_m=32,origin_n=48,tile=16,stride_c=73,stride_d=79;
constexpr std::uint64_t c_base=0x1fffffffcu,d_base=0x2fffffff8u;
constexpr unsigned bias_base=1280,scale_base=1536;
constexpr auto fp_bits(float value) { return std::bit_cast<std::uint32_t>(value); }
constexpr auto accumulation(unsigned x,unsigned y) { return float(1+x+16*y); }
constexpr auto old_c(unsigned x,unsigned y) { return float(1+2*x+y); }
constexpr auto bias(unsigned x) { return float(x)-5.0f; }
constexpr auto scale(unsigned x) { return float(1+x%3)*0.5f; }
constexpr auto address(std::uint64_t base,unsigned stride,unsigned x,unsigned y) {
    return base+4*(origin_m+x+(origin_n+y)*stride);
}

void require(bool condition,std::string_view reason) {
    if(!condition) throw std::logic_error(std::string(reason));
}

void step(Machine& lane,const cg::Instruction& op) {
    const auto& a=op.operands;
    cg::Sequence seq;
    switch(a.size()) {
        case 1: seq.emit(op.opcode,{a[0]}); break;
        case 2: seq.emit(op.opcode,{a[0],a[1]}); break;
        case 3: seq.emit(op.opcode,{a[0],a[1],a[2]}); break;
        case 4: seq.emit(op.opcode,{a[0],a[1],a[2],a[3]}); break;
        default: throw std::logic_error("unhandled edge oracle operand arity");
    }
    lane.run(seq);
}

struct Extent {
    unsigned m,n;
    constexpr bool valid(unsigned x,unsigned y) const { return x<m && y<n; }
};

enum class Mutation { None, OmitCFence, OmitRemapFence };

void check(const cg::ReferenceProgram& program,std::string_view suffix,Extent extent,unsigned input_width,
           bool beta,Mutation mutation=Mutation::None) {
    std::array<Machine,64> lanes;
    std::map<unsigned,std::uint32_t> lds;
    std::map<std::uint64_t,std::uint32_t> c_memory,writes;
    std::set<std::uint64_t> reads;
    for(unsigned x=0;x<tile;++x) {
        lds.emplace(bias_base+4*x,fp_bits(bias(x)));
        lds.emplace(scale_base+4*x,fp_bits(scale(x)));
        for(unsigned y=0;y<tile;++y)
            if(extent.valid(x,y)) c_memory.emplace(address(c_base,stride_c,x,y),fp_bits(old_c(x,y)));
    }
    const auto coords=cg::emit_single_wave_store_coordinates(cg::k1::coordinate_inputs,cg::k1::coordinate_regs,
        cg::k1::geometry,"");
    const auto remap=cg::emit_single_wave_remap(cg::k1::coordinate_inputs,cg::k1::remap,cg::k1::log2_bytes,
        cg::k1::geometry);
    for(unsigned lane=0;lane<lanes.size();++lane) {
        auto& m=lanes[lane];
        m.vector_regs[27]=lane;
        m.regs[2]=origin_m/tile;
        m.regs[3]=origin_n/tile;
        m.regs[9]=2;
        m.regs[24]=origin_m+extent.m;
        m.regs[25]=origin_n+extent.n;
        m.regs[36]=fp_bits(2);
        m.regs[37]=fp_bits(3);
        m.regs[42]=stride_d;
        m.regs[44]=stride_c;
        m.pair(cg::s(16,2),d_base+4*origin_n*stride_d);
        m.pair(cg::s(20,2),c_base+4*origin_n*stride_c);
        m.regs[18]=m.regs[22]=0xfffff000;
        m.run(coords.instructions);
        m.run(remap);
        for(unsigned element=0;element<4;++element)
            m.accumulator_regs[element]=fp_bits(accumulation(4*(lane/16)+element,lane%16));
    }

    auto covers=[](cg::Reg a,cg::Reg b) {
        return a.bank==b.bank && a.first<b.first+b.width && b.first<a.first+a.width;
    };
    std::deque<cg::Reg> pending_lds,pending_c;
    bool pending_write=false,barrier=false,selected=false,branched_to_end=false,store_nop=false;
    unsigned scatter=0,gather=0,clipped_c=0,clipped_d=0,vmem_load_count=0,store_count=0;
    std::vector<unsigned> remap_waits;
    const auto ready=[&](const cg::Operand& src) {
        const auto* reg=std::get_if<cg::Reg>(&src);
        if(!reg) return;
        for(const auto& pending:{pending_lds,pending_c})
            for(const auto prior:pending)
                require(!covers(prior,*reg),"edge output used or reused a pending read register");
    };
    const std::string no_activation="label_Activation_None"+std::string(suffix);
    const auto& nodes=program.instructions.nodes();
    for(std::size_t pc=0;pc<nodes.size();++pc) {
        const auto* label=std::get_if<cg::Label>(&nodes[pc]);
        if(label) {
            if(label->name==no_activation) selected=true;
            else if(selected) break;
            continue;
        }
        if(!selected) continue;
        const auto& op=std::get<cg::Instruction>(nodes[pc]);
        const auto& a=op.operands;
        const auto& name=op.opcode;
        if(name=="s_branch") {
            require(std::get<std::string>(a[0])=="label_Activation_End"+std::string(suffix),"wrong activation join");
            branched_to_end=true;
            break;
        }
        if(name=="s_waitcnt") {
            unsigned lds_max=0;
            if(const auto* literal=std::get_if<std::int64_t>(&a[0])) {
                require(*literal==0,"unsupported C wait count");
                if(mutation==Mutation::OmitCFence) continue;
                pending_c.clear();
            } else {
                const auto& wait=std::get<std::string>(a[0]);
                require(wait.starts_with("lgkmcnt(") && wait.ends_with(")"),"unsupported edge wait");
                lds_max=std::stoul(wait.substr(8));
                if(gather) remap_waits.push_back(lds_max);
                if(gather && mutation==Mutation::OmitRemapFence && lds_max==1) continue;
            }
            if(lds_max==0) pending_write=false;
            while(pending_lds.size()>lds_max) pending_lds.pop_front();
            continue;
        }
        if(name=="s_barrier") {
            require(pending_lds.empty() && !pending_write,"bias barrier precedes required LDS wait");
            barrier=true;
            continue;
        }
        if(name=="s_nop") {
            require(std::get<std::int64_t>(a[0])==0 && store_count==4,"final store hazard nop must follow four stores");
            store_nop=true;
            continue;
        }
        for(const auto& operand:a) ready(operand);
        if(name.starts_with("ds_read_b") || name.starts_with("ds_write_b")) {
            const auto& modifier=program.formats.at(pc).instruction_modifier;
            require(modifier.starts_with("offset:"),"missing LDS offset");
            const unsigned offset=std::stoul(modifier.substr(7));
            const bool write=name.starts_with("ds_write_b");
            const auto values=std::get<cg::Reg>(a[write?1:0]);
            if(write) {
                require(pending_lds.empty() && pending_c.empty(),"scatter uses pending input");
                require(values.width==input_width,"unexpected LDS scatter width");
                ++scatter;
                pending_write=true;
            } else {
                require(barrier && !pending_write,"read issued before prior LDS writes completed");
                if(scatter) {
                    ++gather;
                    require(values.width==2,"expected two-element LDS gathers");
                }
                pending_lds.push_back(values);
            }
            for(auto& m:lanes) {
                const unsigned addr=m.read(a[write?0:1])+offset;
                for(unsigned i=0;i<values.width;++i) {
                    auto& reg=m.vector_regs[values.first+i];
                    if(write) require(lds.emplace(addr+4*i,reg).second,"two lanes overwrite the same remap LDS slot");
                    else reg=lds.at(addr+4*i);
                }
            }
        } else if(name.starts_with("buffer_load_dword") || name=="buffer_store_dword") {
            const bool load=name.starts_with("buffer_load");
            const auto values=std::get<cg::Reg>(a[0]), descriptor=std::get<cg::Reg>(a[2]);
            if(load) {
                require(beta && descriptor.first==20 && values.width==input_width,"wrong C descriptor or vector width");
                pending_c.push_back(values);
                ++vmem_load_count;
            } else {
                require(descriptor.first==16 && values.width==1 && gather==2,"wrong D descriptor or vector width");
                ++store_count;
            }
            require(program.formats.at(pc).instruction_modifier=="offen offset:0" &&
                    std::get<std::int64_t>(a[3])==0,"unexpected matrix address modifier");
            for(auto& m:lanes) {
                const auto displacement=m.read(a[1]);
                const auto expected_oob=load?0xfffff000u:0xffffffffu;
                const bool clipped=displacement==expected_oob;
                if(clipped) {
                    (load?clipped_c:clipped_d)+=values.width;
                    if(load)
                        for(unsigned i=0;i<values.width;++i) m.vector_regs[values.first+i]=0;
                    continue;
                }
                for(unsigned i=0;i<values.width;++i) {
                    const auto addr=m.pair(descriptor)+displacement+4*i;
                    auto& reg=m.vector_regs[values.first+i];
                    if(load) {
                        require(reads.insert(addr).second,"duplicate C load");
                        reg=c_memory.at(addr);
                    } else require(writes.emplace(addr,reg).second,"duplicate D store");
                }
            }
        } else if(name=="v_pk_mul_f32" || name=="v_pk_add_f32") {
            const bool scalar_alpha=program.formats.at(pc).instruction_modifier=="op_sel_hi:[0,1,1]";
            const auto dest=std::get<cg::Reg>(a[0]), left=std::get<cg::Reg>(a[1]), right=std::get<cg::Reg>(a[2]);
            for(auto& m:lanes)
                for(unsigned i=0;i<2;++i) {
                    const auto x=std::bit_cast<float>(m.read(left.part(scalar_alpha?0:i)));
                    const auto y=std::bit_cast<float>(m.read(right.part(i)));
                    m.vector_regs[dest.first+i]=fp_bits(name=="v_pk_mul_f32"?x*y:x+y);
                }
        } else {
            for(auto& m:lanes) step(m,op);
        }
    }

    require(selected && branched_to_end && store_nop,"edge branch must finish its activation and store hazard");
    require(scatter==4/input_width && gather==2 && remap_waits==std::vector<unsigned>{1,0},
            "wrong LDS transfer count or wait order");
    require(vmem_load_count==(beta?4/input_width:0u),"wrong C load count");
    require(pending_lds.empty() && pending_c.empty() && !pending_write,"edge branch left pending input");
    require(clipped_c==(beta?tile*tile-extent.m*extent.n:0u),"wrong number of clipped C elements");
    require(clipped_d==tile*tile-extent.m*extent.n,"wrong number of clipped D elements");
    require(reads.size()==(beta?c_memory.size():0u),"wrong number of in-bounds C reads");
    require(writes.size()==extent.m*extent.n,"wrong number of in-bounds D writes");
    for(unsigned x=0;x<extent.m;++x)
        for(unsigned y=0;y<extent.n;++y) {
            float expected=2*accumulation(x,y)*scale(x);
            if(beta) expected=std::fma(old_c(x,y),3.0f,expected);
            expected+=bias(x);
            require(writes.at(address(d_base,stride_d,x,y))==fp_bits(expected),"wrong epilogue value at D address");
        }
}

cg::ReferenceProgram make_program(std::span<const cg::RemappedEdgeElement> elements,
    std::span<const std::string_view> labels,std::string_view suffix,const cg::OutputBetaBindings* beta=nullptr) {
    const cg::StoreCoordinates coords{{},cg::k1::coordinate_regs.coordinates,cg::k1::coordinate_regs.row_offsets};
    const cg::RemappedEdgeOutput edge{elements,cg::k1::workspace_edge,{cg::s(58,2),cg::s(62,2)},cg::v(18),cg::v(14)};
    return cg::emit_remapped_edge_output(cg::k1::output_inputs,{0,4},coords,cg::k1::remap,edge,cg::k1::geometry,
        {labels,suffix,"label_GW_End_2"},cg::k1::packed_alpha,beta);
}

void require_fails(const cg::ReferenceProgram& program,Mutation mutation) {
    try {
        check(program,"_Beta",{5,16},1,true,mutation);
    } catch(const std::logic_error& error) {
        require(std::string_view(error.what())=="edge output used or reused a pending read register",
                "missing fence failed for an unexpected reason");
        return;
    }
    throw std::logic_error("edge oracle did not reject a missing fence");
}
}

int main() {
    const auto n_zero=make_program(cg::k1::n_edge_zero_elements,cg::k1::n_edge_zero_labels,"_5");
    const auto n_active=make_program(cg::k1::n_edge_active_elements,cg::k1::n_edge_active_labels,"_Beta_1",&cg::k1::edge_beta);
    const auto m_zero=make_program(cg::k1::m_edge_zero_elements,cg::k1::m_edge_zero_labels,"_4");
    const auto m_active=make_program(cg::k1::m_edge_active_elements,cg::k1::m_edge_active_labels,"_Beta",&cg::k1::edge_beta);
    check(n_zero,"_5",{16,5},4,false);
    check(n_active,"_Beta_1",{16,5},4,true);
    for(const auto edge:{Extent{5,16},Extent{11,9}}) {
        check(m_zero,"_4",edge,1,false);
        check(m_active,"_Beta",edge,1,true);
    }
    require_fails(m_active,Mutation::OmitCFence);
    require_fails(m_active,Mutation::OmitRemapFence);
    std::cout<<"Six ordinary output edge cases and two missing-fence mutations passed.\n";
}
