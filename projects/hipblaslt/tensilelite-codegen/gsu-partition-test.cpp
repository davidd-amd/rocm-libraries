// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "gsu-partition.hpp"

#include <algorithm>
#include <bit>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <map>
#include <numeric>

namespace {

namespace c=tensilelite::codegen;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;
using c::make_vector_register_operand;

// Adapted from the TL-08a launch mapping test. Execute one active lane
// of the emitted split, mapping and stagger instructions. The fixture uses
// small uniform operands; CPU reciprocals are sufficient for these cases.
struct instruction_machine {
    std::array<std::uint32_t, c::prototype_register_bound> scalar{}, vector{};
    bool exec=true, scc=false;

    auto& reg(c::register_operand r) {
        return (r.bank==c::operand_bank::scalar ? scalar : vector).at(r.first);
    }

    std::uint64_t pair(c::register_operand r) {
        return reg(r.part(0))|(std::uint64_t(reg(r.part(1)))<<32);
    }

    void pair(c::register_operand r, std::uint64_t n) {
        reg(r.part(0))=n;
        reg(r.part(1))=n>>32;
    }

    void run(const c::kernel_assembly& program) {
        std::map<std::string_view, std::size_t> labels;
        std::vector<const c::assembly_instruction*> instructions;
        for (const auto& section:program.sections) {
            if (const auto* label=std::get_if<c::reference_label>(&section)) {
                const auto inserted=labels.emplace(label->name, instructions.size()).second;
                REQUIRE(inserted);
            }
            if (const auto* body=std::get_if<c::reference_instructions>(&section))
                for (const auto& node:body->sequence.nodes()) instructions.push_back(&std::get<c::assembly_instruction>(node));
        }
        unsigned budget=500;
        for (std::size_t pc=0;pc<instructions.size();) {
            if (budget--==0) throw std::runtime_error("split instruction sequence did not finish");
            const auto& inst=*instructions[pc++];
            const auto& op=inst.opcode;
            const auto value=[&](unsigned i) -> std::uint32_t {
                const auto& item=inst.operands.at(i);
                if (const auto* r=std::get_if<c::register_operand>(&item)) return reg(*r);
                return static_cast<std::uint32_t>(std::get<std::int64_t>(item));
            };
            const auto put=[&](std::uint32_t n) { reg(std::get<c::register_operand>(inst.operands[0]))=n; };
            const auto signed_value=[&](unsigned i) { return std::bit_cast<std::int32_t>(value(i)); };
            const auto f32=[&](unsigned i) { return std::bit_cast<float>(value(i)); };
            const auto put_f32=[&](float n) { put(std::bit_cast<std::uint32_t>(n)); };
            const auto f64=[&](unsigned i) {
                const auto pair=std::get<c::register_operand>(inst.operands.at(i));
                REQUIRE(pair.width==2);
                return std::bit_cast<double>(std::uint64_t(reg(pair.part(0)))|(std::uint64_t(reg(pair.part(1)))<<32));
            };
            const auto put_f64=[&](double n) {
                const auto pair=std::get<c::register_operand>(inst.operands[0]);
                REQUIRE(pair.width==2);
                const auto bits=std::bit_cast<std::uint64_t>(n);
                reg(pair.part(0))=static_cast<std::uint32_t>(bits);
                reg(pair.part(1))=static_cast<std::uint32_t>(bits>>32);
            };
            if (op=="s_branch" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1") {
                if ((op=="s_cbranch_scc0" && scc) || (op=="s_cbranch_scc1" && !scc)) continue;
                const auto& target=std::get<std::string>(inst.operands[0]);
                pc=labels.at(target);
            } else if (op=="s_mov_b64") {
                if (const auto* dest=std::get_if<c::register_operand>(&inst.operands[0])) {
                    REQUIRE(value(1)==0);
                    pair(*dest, 0);
                } else {
                    REQUIRE((std::get<std::string>(inst.operands[0])=="exec" && signed_value(1)==-1));
                    exec=true;
                }
            } else if (op=="v_readfirstlane_b32") {
                REQUIRE(exec);
                put(value(1));
            } else if (op.starts_with("v_") && !exec) continue;
            else if (op=="s_mov_b32") put(value(1));
            else if (op=="s_cmov_b32") { if (scc) put(value(1)); }
            else if (op=="s_cselect_b32") put(value(scc ? 1 : 2));
            else if (op=="s_cmp_gt_i32") scc=signed_value(0)>signed_value(1);
            else if (op=="s_cmp_ge_i32") scc=signed_value(0)>=signed_value(1);
            else if (op=="s_cmp_lt_u32") scc=value(0)<value(1);
            else if (op=="s_cmp_lg_u32") scc=value(0)!=value(1);
            else if (op=="s_cmp_ge_u32") scc=value(0)>=value(1);
            else if (op=="s_cmp_gt_u32") scc=value(0)>value(1);
            else if (op=="s_cmp_eq_u32") scc=value(0)==value(1);
            else if (op=="s_sext_i32_i16") put(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(value(1))));
            else if (op=="s_abs_i32") put(value(1)&0x80000000u ? 0u-value(1) : value(1));
            else if (op=="s_lshr_b32") put(value(1)>>(value(2)&31));
            else if (op=="s_lshl_b32") put(value(1)<<(value(2)&31));
            else if (op=="s_and_b32") {
                const auto bits=value(1)&value(2);
                scc=bits!=0;
                put(bits);
            } else if (op=="s_mul_hi_u32") put((std::uint64_t(value(1))*value(2))>>32);
            else if (op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=std::uint64_t(value(1))+value(2)+(op=="s_addc_u32" && scc);
                scc=sum>0xffffffffu;
                put(sum);
            } else if (op=="s_sub_u32" || op=="s_subb_u32") {
                const auto a=value(1);
                const auto b=std::uint64_t(value(2))+(op=="s_subb_u32" && scc);
                scc=a<b;
                put(a-b);
            } else if (op=="v_add_u32") put(value(1)+value(2));
            else if (op=="v_sub_u32") put(value(1)-value(2));
            else if (op=="v_mov_b32") put(value(1));
            else if (op=="s_mul_i32" || op=="v_mul_lo_u32") put(value(1)*value(2));
            else if (op=="v_mul_u32_u24") put((value(1)&0xffffffu)*(value(2)&0xffffffu));
            else if (op=="v_cmpx_eq_u32") exec=value(1)==value(2);
            else if (op=="v_cmpx_ge_u32") exec=value(1)>=value(2);
            else if (op=="v_cmpx_gt_u32") exec=value(1)>value(2);
            else if (op=="v_cvt_f32_u32") put_f32(static_cast<float>(value(1)));
            else if (op=="v_rcp_iflag_f32") put_f32(1.0f/f32(1));
            else if (op=="v_mul_f32") put_f32(f32(1)*f32(2));
            else if (op=="v_cvt_u32_f32") put(static_cast<std::uint32_t>(f32(1)));
            else if (op=="v_cvt_f64_u32") put_f64(value(1));
            else if (op=="v_rcp_f64") put_f64(1.0/f64(1));
            else if (op=="v_mul_f64") put_f64(f64(1)*f64(2));
            else if (op=="v_cvt_u32_f64") put(static_cast<std::uint32_t>(f64(1)));
            else throw std::runtime_error("unmodeled split test instruction: "+op);
        }
    }
};

constexpr c::register_name x{"X", make_scalar_register_operand(register_index{30})}, y{"Y", make_scalar_register_operand(register_index{31})}, batch{"Batch", make_scalar_register_operand(register_index{32})};
constexpr c::register_name nx{"TilesX", make_scalar_register_operand(register_index{33})}, ny{"TilesY", make_scalar_register_operand(register_index{34})}, gsu{"PackedGSU", make_scalar_register_operand(register_index{42})}, wgm{"PackedWGM", make_scalar_register_operand(register_index{35})};
constexpr c::register_name size_k{"K", make_scalar_register_operand(register_index{27})}, stride_b{"StrideB", make_scalar_register_operand(register_index{43})};
constexpr c::split_coordinate_inputs coord_inputs{ny, {gsu, c::split_argument_encoding::version3, false},
    {"single", "round_robin", "round_robin_end", "split_done"}};
constexpr c::split_coordinate_registers coord_regs{y, {"Index", make_scalar_register_operand(register_index{6}, register_count{2})},
    {{{"CElementShift", make_scalar_register_operand(register_index{36})}, {"DElementShift", make_scalar_register_operand(register_index{37})}}}, make_scalar_register_operand(register_index{38}), make_vector_register_operand(register_index{40}, register_count{2})};
constexpr c::workgroup_map_inputs map_inputs{wgm, nx, ny, "map_positive", "map_done"};
constexpr c::workgroup_map_registers map_regs{x, y, make_scalar_register_operand(register_index{48}), make_scalar_register_operand(register_index{49}), make_scalar_register_operand(register_index{56}), make_scalar_register_operand(register_index{57}), make_scalar_register_operand(register_index{58}), make_vector_register_operand(register_index{40}, register_count{4})};
constexpr c::split_loop_inputs loop_inputs{size_k, stride_b,
    {{{"offset_a_coalesced", "offset_b_coalesced"}}, {{"offset_a_done", "offset_b_done"}},
    "single_count", "coalesced_tail", "tail_done"}, 32, 2};
constexpr c::split_loop_registers loop_regs{{{"Count", make_scalar_register_operand(register_index{12})}, {"OriginalCount", make_scalar_register_operand(register_index{13})}}, make_scalar_register_operand(register_index{16}, register_count{2}),
    {{{"IncrementA", make_scalar_register_operand(register_index{40})}, {"IncrementB", make_scalar_register_operand(register_index{41})}}}, make_vector_register_operand(register_index{44}, register_count{2}), make_vector_register_operand(register_index{46}, register_count{2}), make_vector_register_operand(register_index{48}, register_count{2}), make_scalar_register_operand(register_index{86}, register_count{3})};
constexpr c::stagger_inputs stagger_inputs{
    {"Packed", make_scalar_register_operand(register_index{39})}, nx, loop_regs.increments,
    {{{{"SrdA", make_scalar_register_operand(register_index{60}, register_count{4})}, {"LimitA", make_scalar_register_operand(register_index{64}, register_count{2})}, {"OffsetA", make_vector_register_operand(register_index{4})}, {"ScalarOffsetsA", make_scalar_register_operand(register_index{50}, register_count{3})}, make_vector_register_operand(register_index{6}), make_vector_register_operand(register_index{7})},
      {{"SrdB", make_scalar_register_operand(register_index{68}, register_count{4})}, {"LimitB", make_scalar_register_operand(register_index{66}, register_count{2})}, {"OffsetB", make_vector_register_operand(register_index{5})}, {"ScalarOffsetsB", make_scalar_register_operand(register_index{53}, register_count{3})}, make_vector_register_operand(register_index{8}), make_vector_register_operand(register_index{9})}}},
    {"BufferLimit", 0xffffffffu}, {"choose", "selected", {"map_y", "map_z", "map_xy", "map_mask"}, "mapped",
        {"negative_a", "negative_b"}, {"multiply_done_a", "multiply_done_b"}}, 2};
constexpr c::stagger_registers stagger_regs{{"Target", make_scalar_register_operand(register_index{47})},
    {{{"WrapA", make_scalar_register_operand(register_index{74}, register_count{2})}, {"WrapB", make_scalar_register_operand(register_index{76}, register_count{2})}}}, make_scalar_register_operand(register_index{80}, register_count{4}), make_scalar_register_operand(register_index{84}, register_count{2})};
constexpr std::array bases{0x20000ull, 0x40000ull};
constexpr unsigned packed_prefix=0x22200000u, y_flag=0x4000u, k_flag=0x8000u;

c::split_partition partition() {
    auto coordinates=c::emit_split_coordinates({{}, x, y, batch}, coord_inputs, coord_regs);
    auto mapped=c::emit_workgroup_mapping(coordinates.raw_x, coordinates.normalized_y, coordinates.batch,
        map_inputs, map_regs);
    auto loop=c::emit_split_loop(coordinates, loop_inputs, loop_regs);
    return c::compose_split_partition(std::move(coordinates), std::move(mapped), std::move(loop), stagger_inputs, stagger_regs);
}

struct case_state {
    instruction_machine m;
    unsigned normalized_y, split;
    std::uint64_t start;
};

case_state setup(const c::split_partition& p, unsigned k, unsigned packed, unsigned raw_x, unsigned raw_y, unsigned factor) {
    instruction_machine m;
    m.reg(size_k.range)=k;
    m.reg(stride_b.range)=33;
    m.reg(x.range)=raw_x;
    m.reg(y.range)=raw_y;
    m.reg(batch.range)=7;
    m.reg(nx.range)=2;
    m.reg(ny.range)=3;
    m.reg(wgm.range)=factor;
    m.reg(gsu.range)=packed_prefix|packed;
    m.pair(p.coordinates.index_pair.range, 0xffffffff000000ffull);
    m.run(p.coordinates.instructions);
    const auto normalized=m.reg(p.coordinates.normalized_y.binding.range);
    const auto split=m.reg(p.coordinates.index_pair.range.part(0));
    if ((packed&0xfff)==1) REQUIRE(m.pair(p.coordinates.index_pair.range)==0);
    for (const auto entry:coord_regs.element_shifts) REQUIRE(m.reg(entry.range)==2);
    m.run(p.mapped.instructions);
    REQUIRE(m.reg(p.mapped.batch.range)==7);
    for (unsigned i=0;i<2;++i) {
        m.run(p.loop.start_offsets[i]);
        const auto start=m.pair(p.loop.start_offset_elements);
        if (i==0) {
            m.pair(stagger_inputs.reads[0].descriptor.range, bases[0]+start*2);
        } else {
            REQUIRE((m.pair(stagger_inputs.reads[0].descriptor.range)-bases[0])/2==start);
            m.pair(stagger_inputs.reads[1].descriptor.range, bases[1]+start*66);
        }
    }
    const auto start=m.pair(p.loop.start_offset_elements);
    m.run(p.loop.read_increments);
    m.run(p.loop.full_count);
    REQUIRE((m.exec && m.reg(gsu.range)==(packed_prefix|packed)));
    REQUIRE(m.reg(p.loop.count.remaining.range)==m.reg(p.loop.count.original.range));
    REQUIRE(m.reg(p.coordinates.index_pair.range.part(0))==split);
    return {std::move(m), normalized, split, start};
}

void coordinate_cases(const c::split_partition& p) {
    const auto check=[&](unsigned y_in, unsigned packed, unsigned split, unsigned normalized, unsigned mx, unsigned my,
                         unsigned first, unsigned inc) {
        CAPTURE(y_in, packed);
        auto c=setup(p, 384, packed, 0, y_in, 2);
        REQUIRE((c.split==split && c.normalized_y==normalized));
        REQUIRE((c.m.reg(p.mapped.x.range)==mx && c.m.reg(p.mapped.y.range)==my));
        REQUIRE(c.start==first*32);
        REQUIRE((c.m.reg(p.loop.increments[0].range)==inc && c.m.reg(p.loop.increments[1].range)==inc*33));
        REQUIRE(c.m.reg(p.loop.count.remaining.range)==((packed&0xfff)==1 ? 12:6));
    };
    check(1, 1, 0, 1, 1, 0, 0, 64);
    check(1, 2, 1, 0, 0, 0, 1, 128);
    check(1, 2|y_flag, 0, 1, 1, 0, 0, 128);
    check(1, 2|k_flag, 1, 0, 0, 0, 6, 64);
    check(1, 2|y_flag|k_flag, 0, 1, 1, 0, 0, 64);
    check(4, 2, 0, 2, 0, 2, 0, 128);
    check(5, 2|y_flag|k_flag, 1, 2, 0, 2, 6, 64);
}

void partition_cases(const c::split_partition& p) {
    const auto check=[&](unsigned k, unsigned flags, std::initializer_list<std::vector<unsigned>> expected,
                         std::initializer_list<unsigned> tails) {
        const auto split_count=static_cast<unsigned>(expected.size());
        CAPTURE(k, flags, split_count);
        std::vector<unsigned> observed;
        unsigned split=0;
        for (const auto& want:expected) {
            CAPTURE(split);
            const auto raw_y=(flags&y_flag) ? split*3:split;
            auto state=setup(p, k, flags|split_count, 0, raw_y, 1);
            auto& m=state.m;
            REQUIRE((state.split==split && state.normalized_y==0));
            REQUIRE(state.start%32==0);
            const auto full=m.reg(p.loop.count.remaining.range);
            const auto inc=m.reg(p.loop.increments[0].range);
            REQUIRE((inc%64==0 && m.reg(p.loop.increments[1].range)==33*inc));
            std::vector<unsigned> steps;
            for (unsigned step=0;step<full;++step)
                steps.push_back(state.start/32+step*(inc/64));
            REQUIRE(steps==want);
            observed.insert(observed.end(), steps.begin(), steps.end());
            m.run(p.loop.tail);
            REQUIRE((m.exec && m.reg(p.loop.count.original.range)==full));
            REQUIRE(m.reg(p.loop.count.remaining.range)==tails.begin()[split]);
            ++split;
        }
        std::sort(observed.begin(), observed.end());
        std::vector<unsigned> complete(k/32);
        std::iota(complete.begin(), complete.end(), 0);
        REQUIRE(observed==complete);
    };
    check(65, 0, {{0, 1}}, {1});
    check(137, 0, {{0, 3}, {1}, {2}}, {0, 9, 0});
    check(137, k_flag|y_flag, {{0, 1}, {2}, {3}}, {0, 0, 9});
    for (unsigned flags : {0u, k_flag}) {
        check(0, flags, {{}, {}, {}, {}}, {0, 0, 0, 0});
        check(31, flags, {{}, {}, {}, {}}, {31, 0, 0, 0});
        check(65, flags, {{0}, {1}, {}, {}}, {0, 0, 1, 0});
    }
    check(128, 0, {{0, 3}, {1}, {2}}, {0, 0, 0});
}

void check_stagger_handoff(const c::split_partition& p) {
    auto state=setup(p, 384, 2, 0, 3, 1);
    auto& m=state.m;
    REQUIRE((state.split==1 && state.normalized_y==1 && state.start==32));
    REQUIRE(m.reg(p.loop.count.original.range)==6);
    for (const auto& read:stagger_inputs.reads) m.pair(read.shadow_limit.range, 0x100000020ull);
    m.reg(stagger_inputs.packed.range)=0x2220;
    auto wrong=m;
    wrong.reg(p.loop.count.remaining.range)=wrong.reg(p.loop.count.original.range)=12;
    wrong.run(p.stagger.initialize);
    m.run(p.stagger.initialize);
    REQUIRE((m.reg(p.stagger.wrap_target.range)==2 && wrong.reg(p.stagger.wrap_target.range)==6));
    REQUIRE(m.pair(stagger_inputs.reads[0].descriptor.range)==0x20040);
    REQUIRE(wrong.pair(stagger_inputs.reads[0].descriptor.range)==0x20240);

    const auto global_step=[&] {
        const auto a=(m.pair(stagger_inputs.reads[0].descriptor.range)-bases[0])/64;
        const auto b=(m.pair(stagger_inputs.reads[1].descriptor.range)-bases[1])/2112;
        REQUIRE(a==b);
        return static_cast<unsigned>(a);
    };
    std::vector<unsigned> seen{global_step()};
    m.run(p.stagger.first_advance);
    seen.push_back(global_step());
    for (;m.reg(p.loop.count.remaining.range)>2;--m.reg(p.loop.count.remaining.range)) {
        m.run(p.stagger.scheduled_advance[0]);
        seen.push_back(global_step());
    }
    REQUIRE((seen==std::vector<unsigned>{1, 3, 5, 7, 9, 11}));
}

} // namespace

TEST_CASE("Split coordinates normalize Y before workgroup mapping", "[integration][gsu][partition]") {
    coordinate_cases(partition());
}

TEST_CASE("Split partitions cover full reduction steps and assign partial tails", "[integration][gsu][partition]") {
    partition_cases(partition());
}

TEST_CASE("Stagger traversal uses the split-local reduction count", "[integration][gsu][partition]") {
    check_stagger_handoff(partition());
}

TEST_CASE("Split coordinate normalization preserves bindings before workgroup mapping",
    "[isolated-unit][gsu][partition]") {
    using Catch::Matchers::Message;
    auto in=coord_inputs;
    auto regs=coord_regs;
    const auto emit=[&] { return c::emit_split_coordinates({{}, x, y, batch}, in, regs); };
    SECTION("Normalizing Y deposits the local coordinate and split index separately") {
        const auto split=emit();
        instruction_machine m;
        m.reg(x.range)=5;
        m.reg(y.range)=5;
        m.reg(batch.range)=7;
        m.reg(ny.range)=3;
        m.reg(gsu.range)=packed_prefix|y_flag|2;
        m.run(split.instructions);
        CHECK(m.reg(split.normalized_y.binding.range)==2);
        CHECK(m.reg(split.index_pair.range.part(0))==1);
        CHECK(m.reg(split.raw_x.range)==5);
        CHECK(m.reg(split.batch.range)==7);
    }
    SECTION("The version 2 argument has a different flag layout") {
        in.argument.encoding=c::split_argument_encoding::version2;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
            Message("split partition requires K0's version 3 argument encoding"));
    }
    SECTION("Remapping consumes Y in place and cannot accept a separate register") {
        regs.normalized_y.range=make_scalar_register_operand(register_index{34});
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
            Message("split coordinate normalization must replace raw Y in place"));
    }
}

TEST_CASE("The split loop rejects geometry without representable read increments",
    "[isolated-unit][gsu][partition]") {
    using Catch::Matchers::Message;
    const c::split_coordinates split{{}, x, {y}, batch, coord_regs.index_pair, coord_inputs.argument};
    auto in=loop_inputs;
    REQUIRE_NOTHROW(c::emit_split_loop(split, in, loop_regs));
    SECTION("The depth cannot use a shift when it is not a power of two") { in.depth_u=24; }
    SECTION("Multiplying the depth and bytes per element cannot wrap") {
        in.input_element_bytes=std::numeric_limits<unsigned>::max()/in.depth_u+1;
    }
    REQUIRE_THROWS_MATCHES(c::emit_split_loop(split, in, loop_regs), std::invalid_argument,
        Message("split loop requires a power-of-two depth and representable byte increment"));
}

TEST_CASE("Split traversal preserves grid bindings and takes strides from the local loop",
          "[isolated-unit][gsu][partition]") {
    const c::split_coordinates split{{}, x, {y}, batch, coord_regs.index_pair, coord_inputs.argument};
    c::mapped_tile mapped{{}, x, y, batch};
    const c::split_local_loop loop{{}, {}, {}, {}, loop_regs.count, loop_regs.increments,
        loop_regs.offset, loop_inputs.depth_u, coord_inputs.argument};
    auto stagger=stagger_inputs;
    stagger.increments = {}; // The split loop owns the actual read increments.

    SECTION("Stagger advances both descriptors using the supplied split-local increments") {
        const auto result=c::compose_split_partition(split, mapped, loop, stagger, stagger_regs);
        CHECK(result.mapped.batch.range.first==batch.range.first);
        CHECK(result.stagger.count.remaining.range.first==12);
        CHECK(result.stagger.count.original.range.first==13);

        instruction_machine m;
        constexpr unsigned map_y_with_two_steps=0x2002;
        m.reg(stagger.packed.range)=map_y_with_two_steps;
        m.reg(stagger.tiles_x.range)=2;
        m.reg(x.range)=0;
        m.reg(y.range)=1;
        m.reg(loop.count.remaining.range)=m.reg(loop.count.original.range)=6;
        m.reg(loop.increments[0].range)=64;
        m.reg(loop.increments[1].range)=2112;
        m.pair(stagger.reads[0].descriptor.range, 0x20000);
        m.pair(stagger.reads[1].descriptor.range, 0x40000);
        m.pair(stagger.reads[0].shadow_limit.range, 0x100000020ull);
        m.pair(stagger.reads[1].shadow_limit.range, 0x100000020ull);
        m.run(result.stagger.initialize);
        CHECK(m.pair(stagger.reads[0].descriptor.range)==0x20040);
        CHECK(m.pair(stagger.reads[1].descriptor.range)==0x40840);
    }
    SECTION("Disagreeing grid registers cannot feed stagger traversal") {
        const auto member=GENERATE(&c::mapped_tile::x, &c::mapped_tile::y, &c::mapped_tile::batch);
        (mapped.*member).range=make_scalar_register_operand(register_index{34});
        REQUIRE_THROWS_MATCHES(c::compose_split_partition(split, mapped, loop, stagger, stagger_regs),
            std::invalid_argument, Catch::Matchers::Message(
                "split partition requires the mapped coordinates and preserved batch binding"));
    }
}
