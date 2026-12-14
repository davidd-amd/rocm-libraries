// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "edge-tail-test-model.hpp"
#include "ordinary-output-test-model.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {

namespace t=tensilelite::test::edge_tail;
namespace o=tensilelite::test::ordinary_output;
namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
using t::u32;
using t::u64;
using std::array;

struct boundary { unsigned k, full, tail, tail_steps; };

t::instruction_machine make_machine(const o::fixture& fixture, unsigned k) {
    const auto& traversal=fixture.traversal;
    t::instruction_machine m;
    m.reg(fixture.route.fields.k)=k;
    m.reg(fixture.entry.bindings.gsu.range)=1;
    m.descriptors={traversal.addresses.reads[0].descriptor.range.first,
        traversal.addresses.reads[1].descriptor.range.first};
    return m;
}

t::instruction_machine check_reduction(const o::fixture& fixture, boundary want) {
    const auto& traversal=fixture.traversal;
    const auto& partition=traversal.partition;
    const auto& loop=partition.loop;
    const auto& span=traversal.reduction.spans;
    auto m=make_machine(fixture, want.k);
    REQUIRE(m.run({&partition.coordinates.instructions}).empty());
    REQUIRE(m.run({&loop.full_count}).empty());
    REQUIRE((m.reg(loop.count.remaining.range)==want.full && m.reg(loop.count.original.range)==want.full));
    REQUIRE(m.run({&span[2]})==(want.full==0 ? "label_ShadowInitStart" : ""));
    REQUIRE(m.loads==(want.full==0 ? array{0u, 0u} : array{4u, 4u}));

    m.accumulators.fill(0x7fc00000u); // Both prefetch paths initialize all four.
    const t::program prefetch{&span[4], &span[5], &span[6], &span[7]};
    const auto stop=want.full==0 ? "label_PrefetchGlobalLastIterEnd"
        : want.full==1 ? "label_toPGR1" : "label_LoopEndL";
    REQUIRE(m.run(prefetch, stop)==stop);
    REQUIRE((m.accumulators==array<u32, 4>{}));
    REQUIRE(m.loads==(want.full==0 ? array{0u, 0u} : want.full==1 ? array{4u, 4u} : array{8u, 8u}));

    REQUIRE(m.run({&loop.tail}).empty());
    REQUIRE(m.reg(loop.count.remaining.range)==want.tail);
    return m;
}

void check_tail(const o::fixture& fixture, boundary want, t::instruction_machine ready) {
    const auto& traversal=fixture.traversal;
    const auto& loop=traversal.partition.loop;
    const auto& span=traversal.reduction.spans;
    const t::program tail{&span[8], &span[9]};
    unsigned surviving=0;
    for (const unsigned serial:{0u, 16u, 32u, 48u}) {
        auto m=ready;
        m.reg(fixture.entry.bindings.serial.range)=serial;
        m.loads={};
        REQUIRE(m.run(tail).empty());
        REQUIRE(m.loads==(want.tail==0 ? array{0u, 0u} : array{4u, 4u}));
        REQUIRE(m.reg(loop.count.original.range)==16*want.tail_steps);
        REQUIRE(m.mfma.size()==want.tail_steps);
        for (const auto& values:m.mfma) for (unsigned half=0;half<4;++half) {
            const auto a=(values[0]>>(half*16))&0xffffu, b=(values[1]>>(half*16))&0xffffu;
            REQUIRE((a==0)==(b==0));
            surviving+=a!=0;
        }
        if (want.k==33 && serial==0) {
            // K index 32 (tag 1) survives. Index 33 (tag 2) is absent.
            REQUIRE((m.mfma[0]==array<u64, 2>{0xa001000000000000ull, 0xb001000000000000ull}));
        }
    }
    REQUIRE(surviving==want.tail);
}

void check_tail_faults(const o::fixture& fixture, t::instruction_machine ready) {
    const auto& span=fixture.traversal.reduction.spans;
    for (const bool admit_extra:{false, true}) {
        const auto mutated=t::mutate(span[9], [&](const c::assembly_instruction& ins, c::instruction_sequence& change) {
            if (!admit_extra && ins.opcode=="v_cmp_ge_i32") {
                // Wrong bound: discard the whole lane even when K=33.
                change.emit(ins.opcode, {ins.operands[0], ins.operands[1], std::int64_t(0)});
                return true;
            }
            if (admit_extra && ins.opcode=="v_lshlrev_b64") {
                // A 32-bit shift keeps both the first and the second tag.
                change.emit(ins.opcode, {ins.operands[0], std::int64_t(32), ins.operands[2]});
                return true;
            }
            return false;
        });
        auto m=ready;
        REQUIRE(m.run({&span[8], &mutated}).empty());
        REQUIRE(m.mfma.size()==1);
        const auto got=m.mfma.front();
        REQUIRE(got[0]==(admit_extra ? 0xa002a00100000000ull : 0));
        REQUIRE(got[1]==(admit_extra ? 0xb002b00100000000ull : 0));
    }
}

void check_grouped(const o::fixture& fixture) {
    t::instruction_machine m;
    const auto n=app::k0_entry_registers.grouped_n.range;
    const t::program guard{&fixture.entry.grouped_early_stop};
    constexpr auto after_guard="label_NoEarlyStop_N0";
    m.reg(n)=0;
    REQUIRE(m.run(guard, after_guard)=="s_endpgm");
    m.reg(n)=1;
    REQUIRE(m.run(guard, after_guard)==after_guard);
    REQUIRE((m.loads==array{0u, 0u}));
}

void check_output(const o::fixture& fixture, const t::instruction_machine& zero_k) {
    const auto in=app::k0_output_variant_inputs(fixture.route, fixture.traversal, fixture.setup);
    const auto serial=fixture.entry.bindings.serial;
    const auto lane=c::emit_output_lane_mapping({serial, in.mapped_x, in.mapped_y, in.stride_c_n, in.stride_d_n},
        {in.lanes, c::make_vector_register_operand(c::register_index{4}), c::make_vector_register_operand(c::register_index{5}), c::make_scalar_register_operand(c::register_index{8})}, c::output_setup_entry::ordinary);
    const auto output=app::emit_k0_ordinary_output(fixture.route, fixture.traversal, fixture.setup);
    const auto end=app::k0_beta_active_labels.output_end;
    auto program=lane;
    program.sections.insert(program.sections.end(), output.beta_zero.sections.begin(), output.beta_zero.sections.end());
    program.sections.insert(program.sections.end(), output.beta_active.sections.begin(), output.beta_active.sections.end());
    const auto run=[&](const c::kernel_assembly& body, o::lane_case test) {
        return o::run_lane(body, in, test, end, {}, serial.range);
    };

    const auto inside=run(program, {.edge=true, .serial=0}), outside=run(program, {.edge=true, .serial=1});
    REQUIRE((inside.exit==end && outside.exit==end && inside.read_c.empty() && outside.read_c.empty()));
    REQUIRE((inside.edge_offsets==std::vector<std::pair<u32, bool>>{{128, true}, {448, true}, {768, false}, {1088, false}}));
    REQUIRE((outside.edge_offsets==std::vector<std::pair<u32, bool>>{{132, false}, {452, false}, {772, false}, {1092, false}}));
    REQUIRE((inside.d_offsets==std::vector<u64>{128, 448, 0xfffff000, 0xfffff000}));
    REQUIRE((outside.d_offsets==std::vector<u64>(4, 0xfffff000)));
    REQUIRE((inside.stores==std::vector<std::pair<u64, float>>{{0x200080, -1}, {0x2001c0, -1}} && outside.stores.empty()));
    const auto admit=t::mutate(program, [&](const c::assembly_instruction& ins, c::instruction_sequence& change) {
        if (ins.opcode!="v_cmp_lt_u32" || std::get<c::register_operand>(ins.operands[2]).first!=in.m.range.first) return false;
        change.emit("v_cmp_le_u32", {ins.operands[0], ins.operands[1], ins.operands[2]});
        return true;
    });
    const auto wrong=run(admit, {.edge=true, .serial=1});
    REQUIRE((wrong.stores==std::vector<std::pair<u64, float>>{{0x200084, -1}, {0x2001c4, -1}}));

    const auto zero=run(program, {.beta_bits=0x3f000000, .activation=5, .bias=-1,
        .accumulator=std::bit_cast<float>(zero_k.accumulators[0])});
    REQUIRE((zero.read_c==std::vector<u64>{0x100000, 0x100100, 0x100200, 0x100300}));
    REQUIRE((zero.stores==std::vector<std::pair<u64, float>>{{0x200000, 2}, {0x200140, 2}, {0x200280, 2}, {0x2003c0, 2}}));
}

} // namespace

TEST_CASE("Reduction at the first unroll boundary prefetches and masks the K tail", "[integration]") {
    const o::fixture fixture;
    for (const boundary want:{boundary{0, 0, 0, 0}, {31, 0, 31, 2}, {32, 1, 0, 0}, {33, 1, 1, 1}}) {
        CAPTURE(want.k);
        const auto ready=check_reduction(fixture, want);
        check_tail(fixture, want, ready);
        if (want.k==33) check_tail_faults(fixture, ready);
    }
    check_reduction(fixture, {64, 2, 0, 0}); // Control reaches the second A/B prefetch.
}

TEST_CASE("Zero K still applies beta and masks edge stores", "[integration]") {
    const o::fixture fixture;
    check_output(fixture, check_reduction(fixture, {0, 0, 0, 0}));
}

TEST_CASE("A grouped problem with zero N exits before loading inputs", "[integration]") {
    check_grouped(o::fixture{});
}
