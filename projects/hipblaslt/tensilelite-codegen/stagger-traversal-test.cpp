// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "stagger-traversal.hpp"

#include <algorithm>
#include <bit>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <map>

namespace {

namespace c=tensilelite::codegen;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;

// Execute the scalar instructions emitted by the primitive. The literal
// expectations below come from the historical K0 CPU preflight.
struct scalar_machine {
    std::array<std::uint32_t, c::prototype_register_bound> words{};
    bool scc=false;

    auto& at(c::register_operand reg) { return words.at(reg.first); }
    std::uint64_t pair(c::register_operand reg) {
        return at(reg.part(0))|(std::uint64_t(at(reg.part(1)))<<32);
    }
    void pair(c::register_operand reg, std::uint64_t value) {
        at(reg.part(0))=static_cast<std::uint32_t>(value);
        at(reg.part(1))=static_cast<std::uint32_t>(value>>32);
    }

    void run(const c::kernel_assembly& assembly) {
        std::map<std::string_view, std::size_t> labels;
        std::vector<const c::assembly_instruction*> nodes;
        for (const auto& section:assembly.sections) {
            if (const auto* label=std::get_if<c::reference_label>(&section)) {
                const auto inserted=labels.emplace(label->name, nodes.size()).second;
                REQUIRE(inserted);
            }
            if (const auto* block=std::get_if<c::reference_instructions>(&section))
                for (const auto& node:block->sequence.nodes()) nodes.push_back(&std::get<c::assembly_instruction>(node));
        }
        unsigned budget=200;
        for (std::size_t pc=0;pc<nodes.size();) {
            if (budget--==0) throw std::runtime_error("stagger instruction sequence did not finish");
            const auto& [op, operands]=*nodes[pc++];
            const auto get=[&](unsigned i) {
                if (const auto* reg=std::get_if<c::register_operand>(&operands.at(i))) return at(*reg);
                return static_cast<std::uint32_t>(std::get<std::int64_t>(operands.at(i)));
            };
            const auto put=[&](std::uint32_t n) { at(std::get<c::register_operand>(operands[0]))=n; };
            if (op=="s_branch" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1") {
                if (op=="s_branch" || (op=="s_cbranch_scc1")==scc)
                    pc=labels.at(std::get<std::string>(operands[0]));
            } else if (op=="s_mov_b32") put(get(1));
            else if (op=="s_and_b32") put(get(1)&get(2));
            else if (op=="s_xor_b32") put(get(1)^get(2));
            else if (op=="s_lshr_b32") put(get(1)>>(get(2)&31));
            else if (op=="s_lshl_b32") put(get(1)<<(get(2)&31));
            else if (op=="s_mul_i32") put(get(1)*get(2));
            else if (op=="s_mul_hi_u32") put((std::uint64_t(get(1))*get(2))>>32);
            else if (op=="s_abs_i32") put((get(1)&0x80000000u) ? 0u-get(1) : get(1));
            else if (op=="s_cmp_eq_u32") scc=get(0)==get(1);
            else if (op=="s_cmp_ge_u32") scc=get(0)>=get(1);
            else if (op=="s_cmp_ge_i32") scc=std::bit_cast<std::int32_t>(get(0))>=std::bit_cast<std::int32_t>(get(1));
            else if (op=="s_cselect_b32") put(get(scc ? 1 : 2));
            else if (op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=std::uint64_t(get(1))+get(2)+(op=="s_addc_u32" && scc);
                scc=sum>0xffffffffu;
                put(sum);
            } else if (op=="s_sub_u32" || op=="s_subb_u32" || op=="s_sub_i32") {
                const auto lhs=get(1);
                const auto rhs=std::uint64_t(get(2))+(op=="s_subb_u32" && scc);
                scc=lhs<rhs; // s_sub_i32's SCC is overwritten before it is read.
                put(lhs-rhs);
            } else throw std::runtime_error("unmodeled stagger instruction: "+op);
        }
    }
};

const c::mapped_tile tile{{}, {"X", make_scalar_register_operand(register_index{30})}, {"Y", make_scalar_register_operand(register_index{31})}, {"Batch", make_scalar_register_operand(register_index{32})}};
constexpr c::split_loop_count count{{"Count", make_scalar_register_operand(register_index{45})}, {"OriginalCount", make_scalar_register_operand(register_index{46})}};
constexpr c::stagger_registers registers{{"Target", make_scalar_register_operand(register_index{47})}, {{{"WrapA", make_scalar_register_operand(register_index{74}, register_count{2})}, {"WrapB", make_scalar_register_operand(register_index{76}, register_count{2})}}}, make_scalar_register_operand(register_index{80}, register_count{4}), make_scalar_register_operand(register_index{84}, register_count{2})};
constexpr c::stagger_inputs inputs{
    {"Packed", make_scalar_register_operand(register_index{39})}, {"TilesX", make_scalar_register_operand(register_index{33})}, {{{"IncrementA", make_scalar_register_operand(register_index{40})}, {"IncrementB", make_scalar_register_operand(register_index{41})}}},
    {{{{"SrdA", make_scalar_register_operand(register_index{60}, register_count{4})}, {"LimitA", make_scalar_register_operand(register_index{64}, register_count{2})}, {"OffsetA", c::make_vector_register_operand(c::register_index{4})}, {"ScalarOffsetsA", make_scalar_register_operand(register_index{50}, register_count{3})}, c::make_vector_register_operand(c::register_index{6}), c::make_vector_register_operand(c::register_index{7})},
      {{"SrdB", make_scalar_register_operand(register_index{68}, register_count{4})}, {"LimitB", make_scalar_register_operand(register_index{66}, register_count{2})}, {"OffsetB", c::make_vector_register_operand(c::register_index{5})}, {"ScalarOffsetsB", make_scalar_register_operand(register_index{53}, register_count{3})}, c::make_vector_register_operand(c::register_index{8}), c::make_vector_register_operand(c::register_index{9})}}},
    {"BufferLimit", 0xffffffffu}, {"choose", "selected", {"map_y", "map_z", "map_xy", "map_mask"}, "mapped",
        {"negative_a", "negative_b"}, {"multiply_done_a", "multiply_done_b"}}, 2};

const std::array bases{0x20000ull, 0x40000ull};
constexpr std::array<std::uint32_t, 2> increments{64, 2112};

scalar_machine prepare(const c::stagger_traversal& traversal, unsigned steps, unsigned packed, unsigned x, unsigned y, bool preserves=false) {
    scalar_machine m;
    m.at(tile.x.range)=x;
    m.at(tile.y.range)=y;
    m.at(tile.batch.range)=3;
    m.at(inputs.tiles_x.range)=2;
    m.at(inputs.packed.range)=packed;
    m.at(count.remaining.range)=m.at(count.original.range)=steps;
    for (unsigned i=0;i<2;++i) {
        m.at(inputs.increments[i].range)=increments[i];
        m.pair(inputs.reads[i].descriptor.range, bases[i]);
        m.pair(inputs.reads[i].shadow_limit.range, 0x100000020ull);
    }
    m.run(traversal.initialize);
    REQUIRE((m.at(tile.batch.range)==3 && m.at(count.original.range)==steps && m.at(count.remaining.range)==steps));
    REQUIRE(m.at(inputs.packed.range)==(preserves ? packed : packed&0xff));
    return m;
}

std::vector<unsigned> full_steps(scalar_machine& m, const c::stagger_traversal& traversal) {
    const auto steps=m.at(traversal.count.remaining.range);
    if (steps==0) return {};
    const auto take=[&](auto& order) {
        const auto a=(m.pair(inputs.reads[0].descriptor.range)-bases[0])/increments[0];
        const auto b=(m.pair(inputs.reads[1].descriptor.range)-bases[1])/increments[1];
        REQUIRE((a==b && a<steps));
        order.push_back(static_cast<unsigned>(a));
    };
    std::vector<unsigned> order;
    take(order);
    m.run(traversal.first_advance);
    if (steps==1) return order;
    take(order);
    for (;m.at(traversal.count.remaining.range)>2;--m.at(traversal.count.remaining.range)) {
        m.run(traversal.scheduled_advance[0]);
        take(order);
    }
    m.run(traversal.scheduled_advance[1]); // Ordinary no-load loop: advance without a full-step read.
    return order;
}

void order_cases(const c::stagger_traversal& traversal) {
    auto eight=prepare(traversal, 8, 0x2108, 0, 1);
    REQUIRE(eight.at(traversal.wrap_target.range)==4);
    REQUIRE(eight.pair(inputs.reads[0].descriptor.range)==0x20080);
    REQUIRE(eight.pair(inputs.reads[1].descriptor.range)==0x41080);
    REQUIRE(std::bit_cast<std::int64_t>(eight.pair(registers.wrap[0].range))==-448);
    REQUIRE(std::bit_cast<std::int64_t>(eight.pair(registers.wrap[1].range))==-14784);
    const std::vector<unsigned> expected{2, 3, 4, 5, 6, 7, 0, 1};
    auto got=full_steps(eight, traversal);
    REQUIRE(got==expected);
    std::sort(got.begin(), got.end());
    REQUIRE(got!=expected);

    auto zero=prepare(traversal, 0, 0x2108, 0, 1);
    REQUIRE((zero.at(traversal.wrap_target.range)==2 && full_steps(zero, traversal).empty()));
    zero.run(traversal.tail_restore);
    REQUIRE(zero.pair(inputs.reads[0].descriptor.range)==0x20000);
    REQUIRE(zero.pair(inputs.reads[1].descriptor.range)==0x40000);
    auto one=prepare(traversal, 1, 0x2108, 0, 2);
    REQUIRE(full_steps(one, traversal)==std::vector<unsigned>{0});

    auto short_split=prepare(traversal, 6, 0x2220, 0, 1);
    REQUIRE(short_split.at(traversal.wrap_target.range)==2);
    REQUIRE((full_steps(short_split, traversal)==std::vector<unsigned>{0, 1, 2, 3, 4, 5}));
    REQUIRE(prepare(traversal, 12, 0x2220, 0, 1).at(traversal.wrap_target.range)==6);
    constexpr std::array targets{4u, 4u, 8u, 8u, 8u};
    for (unsigned selector=0;selector<targets.size();++selector) {
        CAPTURE(selector);
        REQUIRE(prepare(traversal, 8, (selector<<13)|0x0108, 1, 1).at(traversal.wrap_target.range)==targets[selector]);
    }
    REQUIRE(prepare(traversal, 8, 0x2108, 1, 2).at(traversal.wrap_target.range)==6); // Partial Y band.
    auto first_wrap=prepare(traversal, 4, 0x8004, 0, 0);
    REQUIRE((full_steps(first_wrap, traversal)==std::vector<unsigned>{3, 0, 1, 2}));
}

void product_stagger_cases() {
    auto product_inputs=inputs;
    product_inputs.decode=c::stagger_decode::preserve_packed;
    const auto traversal=c::emit_stagger_traversal(tile, count, product_inputs, registers);
    auto m=prepare(traversal, 8, 0x2108, 0, 1, true);
    REQUIRE(m.at(traversal.wrap_target.range)==4);
    const auto expect=std::array{0x20080ull, 0x41080ull};
    for (unsigned i=0;i<2;++i) {
        REQUIRE(m.pair(inputs.reads[i].descriptor.range)==expect[i]);
        m.pair(inputs.reads[i].descriptor.range, bases[i]);
        m.pair(inputs.reads[i].shadow_limit.range, 0x100000020ull);
    }
    // Simulate a second setup at the same tile using the same packed word.
    m.run(traversal.initialize);
    REQUIRE((m.at(inputs.packed.range)==0x2108 && m.at(traversal.wrap_target.range)==4));
    for (unsigned i=0;i<2;++i)
        REQUIRE(m.pair(inputs.reads[i].descriptor.range)==expect[i]);
}

void descriptor_cases(const c::stagger_traversal& traversal) {
    auto m=prepare(traversal, 8, 0x2108, 0, 1);
    const auto a=inputs.reads[0];
    m.pair(a.descriptor.range, 0xfffffff0ull);
    m.pair(a.shadow_limit.range, 0x100000020ull);
    m.run(traversal.first_advance);
    REQUIRE(m.pair(a.descriptor.range)==0x100000030ull);
    REQUIRE((m.pair(a.shadow_limit.range)==0xffffffe0 && m.at(a.descriptor.range.part(2))==0xffffffe0u));
    m.at(count.remaining.range)=4;
    m.run(traversal.scheduled_advance[1]);
    REQUIRE(m.pair(a.descriptor.range)==0xfffffe70);
    REQUIRE((m.pair(a.shadow_limit.range)==0x1000001a0ull && m.at(a.descriptor.range.part(2))==0xffffffffu));

    for (const auto& [packed, expected]:std::array{
        std::pair{0x2108u, std::array{384u, 12672u}}, std::pair{0u, std::array{512u, 16896u}}}) {
        CAPTURE(packed);
        auto tail=prepare(traversal, 8, packed, 0, 1);
        for (unsigned i=0;i<2;++i) tail.pair(inputs.reads[i].descriptor.range, bases[i]);
        tail.run(traversal.tail_restore);
        for (unsigned i=0;i<2;++i)
            REQUIRE(tail.pair(inputs.reads[i].descriptor.range)-bases[i]==expected[i]);
    }
}

void binding_cases() {
    const auto rejects=[](auto&& test) {
        REQUIRE_THROWS_AS(test(), std::invalid_argument);
    };
    rejects([] {
        auto r=registers;
        r.wrap[1].range=make_scalar_register_operand(register_index{75}, register_count{2});
        (void)c::emit_stagger_traversal(tile, count, inputs, r);
    });
    rejects([] {
        auto in=inputs;
        in.packed.range=make_scalar_register_operand(register_index{80});
        (void)c::emit_stagger_traversal(tile, count, in, registers);
    });
    rejects([] {
        auto r=registers;
        r.loop_scratch=inputs.reads[1].shadow_limit.range;
        (void)c::emit_stagger_traversal(tile, count, inputs, r);
    });
    rejects([] {
        auto in=inputs;
        in.prefetch_depth=1;
        (void)c::emit_stagger_traversal(tile, count, in, registers);
    });
}

} // namespace

TEST_CASE("Staggered reduction visits each full step in wrap order", "[isolated-unit][stagger]") {
    order_cases(c::emit_stagger_traversal(tile, count, inputs, registers));
}

TEST_CASE("Staggered descriptor updates preserve limits and restore tail addresses", "[isolated-unit][stagger]") {
    descriptor_cases(c::emit_stagger_traversal(tile, count, inputs, registers));
}

TEST_CASE("Product stagger setup preserves the packed input across repeated setup", "[isolated-unit][stagger]") {
    product_stagger_cases();
}

TEST_CASE("Stagger traversal rejects overlapping registers and unsupported depths", "[isolated-unit][stagger]") {
    binding_cases();
}

TEST_CASE("Stagger traversal rejects a scalar offset range between the two supported tilings",
          "[isolated-unit][stagger]") {
    auto wrong=inputs;
    wrong.reads[0].scalar_offsets.range=make_scalar_register_operand(register_index{50}, register_count{4});
    REQUIRE_THROWS_MATCHES(c::emit_stagger_traversal(tile, count, wrong, registers), std::invalid_argument,
                           Catch::Matchers::Message("stagger scalar read offsets"));
}
