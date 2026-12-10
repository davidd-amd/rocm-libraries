// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "probe.hpp"
#include "register-allocation.hpp"

#include <cassert>

namespace codegen = tensilelite::codegen;

namespace {
using codegen::RegisterRole;
using codegen::RegisterBank;
using codegen::allocate_registers;
constexpr codegen::RegisterLimits limits{102,128,128};

void require_rejection(const auto& run, std::initializer_list<std::string_view> fragments) {
    try {
        run();
        assert(false);
    } catch (const std::invalid_argument& error) {
        const std::string_view message=error.what();
        for (const auto fragment:fragments)
            assert(message.find(fragment)!=std::string_view::npos);
    }
}

void lifetime_checks() {
    constexpr RegisterRole decoded{"decoded_argument_form",RegisterBank::sgpr,1,1,{10,30},80};
    static_assert((codegen::validate_register_request(decoded,limits),true));
    for (const unsigned start:{29u,30u,31u}) {
        const std::array roles{decoded,RegisterRole{"temporary",RegisterBank::sgpr,1,1,{start,start+4},80}};
        if (start<31) {
            require_rejection([&]{ allocate_registers(roles,limits); },
                {"decoded_argument_form","temporary","s80",start==29?"29":"30"});
        } else {
            const auto result=allocate_registers(roles,limits);
            assert(result.reg("decoded_argument_form").first==80 && result.reg("temporary").first==80);
            const auto usage=result.usage();
            assert(usage.scalar==81 && usage.vector==0 && usage.accumulator_count==0);
        }
    }

    constexpr std::array pair_overlap{decoded,RegisterRole{"pair",RegisterBank::sgpr,2,2,{30,34},80}};
    require_rejection([&]{ allocate_registers(pair_overlap,limits); },{"decoded_argument_form","pair","s80"});
    constexpr std::array reserved{codegen::ReservedRange{RegisterBank::sgpr,80,2,{25,27}}};
    require_rejection([&]{ allocate_registers(std::span(&decoded,1),limits,{reserved,{},{}}); },
                      {"decoded_argument_form","reserved","s80","25"});

    constexpr std::array placements{
        RegisterRole{"scratch",RegisterBank::sgpr,2,2,{0,5},std::nullopt},
        RegisterRole{"fixed",RegisterBank::sgpr,1,1,{0,4},2}};
    constexpr std::array clobber{codegen::ReservedRange{RegisterBank::sgpr,0,1,{5,5}}};
    const auto result=allocate_registers(placements,limits,{clobber,{},{}});
    assert(result.reg("scratch").first==4 && result.reg("fixed").first==2);
    assert(allocate_registers(placements,limits,{clobber,{},{}}).reg("scratch").first==4);
}

void constraint_checks() {
    constexpr std::array roles{
        RegisterRole{"first",RegisterBank::vgpr,4,4,{1,10},std::nullopt},
        RegisterRole{"high_pair",RegisterBank::vgpr,2,2,{1,10},10},
        RegisterRole{"incoming",RegisterBank::sgpr,1,1,{1,5},12},
        RegisterRole{"joined",RegisterBank::sgpr,1,1,{5,8},std::nullopt}};
    constexpr std::array aliases{codegen::RelativeAlias{"high_pair","first",2}};
    constexpr std::array joins{codegen::JoinBinding{"incoming","joined"}};
    const auto result=allocate_registers(roles,limits,{{},aliases,joins});
    assert(result.reg("first").first==8 && result.reg("high_pair").first==10);
    assert(result.reg("incoming").first==12 && result.reg("joined").first==12);

    auto conflicting=roles;
    conflicting.back().fixed_first=13;
    require_rejection([&]{ allocate_registers(conflicting,limits,{{},aliases,joins}); },
                      {"incoming","joined","conflicting pins"});
    conflicting=roles;
    conflicting.back().live.first_write=4;
    require_rejection([&]{ allocate_registers(conflicting,limits,{{},aliases,joins}); },{"invalid join"});
    constexpr std::array outside_alias{codegen::RelativeAlias{"high_pair","first",3}};
    require_rejection([&]{ allocate_registers(roles,limits,{{},outside_alias,{}}); },{"invalid relative alias"});
    constexpr std::array inconsistent{codegen::RelativeAlias{"high_pair","first",2},
                                      codegen::RelativeAlias{"high_pair","first",0}};
    require_rejection([&]{ allocate_registers(roles,limits,{{},inconsistent,{}}); },{"inconsistent alias/join"});

    for (const auto invalid:std::array{
         RegisterRole{"alignment",RegisterBank::sgpr,2,2,{0,3},3},
         RegisterRole{"bounds",RegisterBank::sgpr,2,1,{0,3},101},
         RegisterRole{"zero width",RegisterBank::sgpr,0,1,{0,3},0},
         RegisterRole{"backwards interval",RegisterBank::sgpr,1,1,{3,0},0},
         RegisterRole{"unknown bank",static_cast<RegisterBank>(17),1,1,{0,1},0}})
        require_rejection([&]{ allocate_registers(std::span(&invalid,1),limits); },
                          {invalid.bank==static_cast<RegisterBank>(17)?"unknown register bank":invalid.name});
}

void probe_checks() {
    constexpr auto mode=codegen::ComputeProbeMode::batched;
    constexpr auto wave=codegen::WavefrontSize::wave64;
    constexpr auto slots=tensilelite::app::k0_compute_probe_argument_slots;
    const auto reference=codegen::reference_probe_register_pins(mode);
    auto reordered=slots;
    std::reverse(reordered.begin(),reordered.end());
    std::ostringstream reference_assembly,reordered_assembly;
    reference_assembly<<codegen::build_compute_probe(mode,slots,reference,wave).body;
    reordered_assembly<<codegen::build_compute_probe(mode,reordered,reference,wave).body;
    assert(reference_assembly.str()==reordered_assembly.str());

    auto pins=std::vector(reference.begin(),reference.end());
    using Role=codegen::ProbeRegisterRole;
    const auto pin=[&](Role role, unsigned first) {
        for (auto& value:pins)
            if (value.role==role) value.first=first;
    };
    pin(Role::accumulators,4);
    pin(Role::decoded_argument_form,84);
    pin(Role::split_count_scratch,85);
    pin(Role::reduction_index,84);
    const auto probe=codegen::build_compute_probe(mode,slots,pins,wave);
    std::ostringstream text;
    text<<probe.body;
    const auto assembly=text.str();
    assert(assembly.find("s_lshr_b32 s84, s52, 30\n")!=std::string::npos);
    const auto last_read=assembly.find("s_cmp_eq_u32 s84, 3\n  s_cbranch_scc0 batch_strided");
    const auto reuse=assembly.find("s_mov_b32 s84, 0");
    assert(last_read!=std::string::npos && reuse!=std::string::npos && last_read<reuse);
    assert(assembly.find("v_accvgpr_write_b32 acc4, 0")!=std::string::npos);
    assert(assembly.find("v_accvgpr_read_b32 v24, acc4")!=std::string::npos);
    assert(probe.usage.accumulator_count==8 && probe.usage.accumulator_offset==32);
    std::ostringstream kernel;
    codegen::declarations(kernel,probe.symbol,probe.body,tensilelite::app::k0_launch_argument_layout,probe.usage);
    assert(kernel.str().find(".agpr_count: 8\n")!=std::string::npos);
    assert(kernel.str().find(".amdhsa_next_free_vgpr 40\n")!=std::string::npos);

    pin(Role::split_count_scratch,84);
    require_rejection([&]{ codegen::build_compute_probe(mode,slots,pins,wave); },
                      {"decoded_argument_form","split_count_scratch","s84","41"});
    pin(Role::split_count_scratch,85);
    pin(Role::reduction_index,68);
    pin(Role::size_m,84);
    require_rejection([&]{ codegen::build_compute_probe(mode,slots,pins,wave); },
                      {"size_m","decoded_argument_form","s84","35"});
    const auto first=codegen::build_compute_probe(mode,slots,{},wave);
    const auto next=codegen::build_compute_probe(mode,slots,{},wave);
    std::ostringstream first_text,next_text;
    first_text<<first.body;
    next_text<<next.body;
    assert(first_text.str()==next_text.str() && first.usage.scalar<probe.usage.scalar);
}
}

int main() {
    lifetime_checks();
    constraint_checks();
    probe_checks();
}
