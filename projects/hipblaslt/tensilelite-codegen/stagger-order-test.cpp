// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch-test-machine.hpp"
#include "reduction-prefetch.hpp"
#include "stagger-advance.hpp"
#include "stagger-start.hpp"

namespace {
namespace cg=tensilelite::codegen;

const cg::MappedTile tile{{},cg::s(5),cg::s(6),cg::s(7)};
constexpr cg::BatchReadBinding loop_count{cg::s(24),"steps"},original_count{cg::s(25),"original"};
constexpr cg::BatchReadBinding packed{cg::s(26),"packed"},tiles_x{cg::s(27),"tiles_x"};
constexpr cg::StaggerStartRegisters setup_registers{cg::s(28,2),cg::s(30),cg::s(31),{cg::s(32),"wrap_at"}};
constexpr std::array reads{
    cg::StaggerReadBindings{{cg::s(40,4),"srd_a"},{cg::s(48,2),"shadow_a"},{cg::s(52,2),"wrap_a"},{cg::s(56),"inc_a"}},
    cg::StaggerReadBindings{{cg::s(44,4),"srd_b"},{cg::s(50,2),"shadow_b"},{cg::s(54,2),"wrap_b"},{cg::s(57),"inc_b"}}};
constexpr unsigned prefetch_depth=2;
constexpr std::array bases{std::uint64_t{0xfffffff0},std::uint64_t{0x1ffffffe0}};
constexpr std::array increments{64u,132u};
constexpr std::array limits{std::uint64_t{0x100000020},std::uint64_t{4096}};

Machine initialized(unsigned full_steps,unsigned settings) {
    Machine machine;
    machine.regs[tile.x.first]=3;
    machine.regs[tile.y.first]=1;
    machine.regs[tile.batch.first]=2;
    machine.regs[tiles_x.reg.first]=5;
    machine.regs[packed.reg.first]=settings;
    machine.regs[loop_count.reg.first]=full_steps;
    machine.regs[original_count.reg.first]=full_steps;
    for(unsigned tensor=0;tensor<reads.size();++tensor) {
        const auto& read=reads[tensor];
        machine.regs[read.increment.reg.first]=increments[tensor];
        machine.pair(read.descriptor.reg,bases[tensor]);
        machine.pair(read.shadow_limit.reg,limits[tensor]);
    }
    const auto setup=cg::emit_stagger_initialization(tile,
        {packed,original_count,loop_count,tiles_x,reads,prefetch_depth},setup_registers,
        {.mapped_x="mapped_x",.mapped_y="mapped_y"});
    assert(setup.wrap_iteration.first==setup_registers.wrap_iteration.reg.first);
    machine.run(setup.instructions.instructions);
    assert(machine.regs[tile.x.first]==3 && machine.regs[tile.y.first]==1 && machine.regs[tile.batch.first]==2);
    return machine;
}

std::vector<unsigned> observed_order(unsigned full,unsigned settings) {
    auto machine=initialized(full,settings);
    const cg::StaggerAdvanceInputs bindings{loop_count,setup_registers.wrap_iteration,reads};
    const auto first=cg::emit_stagger_advance(bindings,{cg::s(28,2),cg::s(30)},cg::StaggerAdvanceSite::InitialPrefetch);
    const auto scheduled_a=cg::emit_stagger_advance(bindings,{cg::s(72,2)},cg::StaggerAdvanceSite::FirstScheduledLoop);
    const auto scheduled_b=cg::emit_stagger_advance(bindings,{cg::s(72,2)},cg::StaggerAdvanceSite::SecondScheduledLoop);
    std::vector<unsigned> order;
    for(unsigned step=0;step<full;++step) {
        const auto relative=(machine.pair(reads[0].descriptor.reg)-bases[0])/increments[0];
        assert(relative<full);
        order.push_back(static_cast<unsigned>(relative));
        for(unsigned tensor=0;tensor<reads.size();++tensor) {
            const auto displacement=relative*increments[tensor];
            const auto& read=reads[tensor];
            assert(machine.pair(read.descriptor.reg)==bases[tensor]+displacement);
            const auto limit=limits[tensor]-displacement;
            assert(machine.pair(read.shadow_limit.reg)==limit);
            assert(machine.regs[read.descriptor.reg.part(2).first]==(limit>>32?0xffffffffu:limit));
        }
        // Initial prefetch checks count + 1. Scheduled reads use the countdown.
        machine.regs[loop_count.reg.first]=step==0?full:full-step+1;
        const auto& advance=step==0?first:step%2?scheduled_a:scheduled_b;
        machine.run(advance.instructions);
    }
    return order;
}

void check_empty_prefetch() {
    auto machine=initialized(0,0x2108);
    constexpr std::string_view shadow_label="no_full_steps";
    const std::array tensors{
        cg::PrefetchTensor{{cg::v(20,4),"a_stage"},{cg::v(0),"a_offset"},reads[0].descriptor,{cg::s(60,3),"a_stride"}},
        cg::PrefetchTensor{{cg::v(24,4),"b_stage"},{cg::v(1),"b_offset"},reads[1].descriptor,{cg::s(64,3),"b_stride"}}};
    auto guarded=cg::emit_first_prefetch(tensors,loop_count,shadow_label);
    const auto advance=cg::emit_stagger_advance({loop_count,setup_registers.wrap_iteration,reads},
        {cg::s(28,2),cg::s(30)},cg::StaggerAdvanceSite::InitialPrefetch);
    guarded.instructions.append(advance.instructions);
    guarded.instructions.label(std::string(shadow_label));
    const auto before=machine.regs;
    machine.run(guarded.instructions);
    assert(machine.regs==before);
}

void check_bindings() {
    auto invalid=setup_registers;
    invalid.shift=tile.y;
    try {
        (void)cg::emit_stagger_initialization(tile,
            {packed,original_count,loop_count,tiles_x,reads,prefetch_depth},invalid);
        assert(false && "overlapping mapped tile register was accepted");
    } catch(const std::invalid_argument&) {
    }
}
}

int main() {
    constexpr std::array y_order{2u,3u,4u,5u,6u,7u,0u,1u};
    constexpr std::array x_order{6u,7u,0u,1u,2u,3u,4u,5u};
    constexpr std::array short_split{0u,1u,2u,3u,4u,5u};
    constexpr std::array wrong_order{0u,1u,2u,3u,4u,5u,6u,7u};
    const auto from_y=observed_order(y_order.size(),0x2108);
    assert(std::ranges::equal(from_y,y_order));
    assert(std::ranges::equal(observed_order(x_order.size(),0x0108),x_order));
    assert(std::ranges::equal(observed_order(short_split.size(),0x2220),short_split));
    assert(std::ranges::is_permutation(from_y,wrong_order) && !std::ranges::equal(from_y,wrong_order));
    check_empty_prefetch();
    check_bindings();
}
