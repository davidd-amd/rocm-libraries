// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "launch-mapping.hpp"

#include <bit>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <limits>
#include <map>
#include <set>

namespace {

namespace c=tensilelite::codegen;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;
using c::make_vector_register_operand;

// The mapping operands are uniform. Execute one active lane of the emitted
// nodes, including SCC branches and the reciprocal corrections using EXEC.
struct instruction_machine {
    std::array<std::uint32_t, c::prototype_register_bound> scalar{}, vector{};
    bool exec=true, scc=false, stopped=false;

    auto& reg(c::register_operand r) {
        return (r.bank==c::operand_bank::scalar ? scalar : vector).at(r.first);
    }

    void run(const c::kernel_assembly& program, std::string_view exit={}, bool skip_first_scalar_subtract=false) {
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
        for (std::size_t pc=0;pc<instructions.size();) {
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
                if (target==exit && !exit.empty()) return;
                pc=labels.at(target);
            } else if (op=="s_endpgm") {
                stopped=true;
                return;
            } else if (op=="s_mov_b64") {
                REQUIRE((std::get<std::string>(inst.operands[0])=="exec" && signed_value(1)==-1));
                exec=true;
            } else if (op=="v_readfirstlane_b32") {
                REQUIRE(exec);
                put(value(1));
            } else if (op.starts_with("v_") && !exec) continue;
            else if (op=="s_mov_b32" || op=="v_mov_b32") put(value(1));
            else if (op=="s_cmov_b32") { if (scc) put(value(1)); }
            else if (op=="s_cselect_b32") put(value(scc ? 1 : 2));
            else if (op=="s_cmp_gt_i32") scc=signed_value(0)>signed_value(1);
            else if (op=="s_cmp_ge_i32") scc=signed_value(0)>=signed_value(1);
            else if (op=="s_cmp_gt_u32") scc=value(0)>value(1);
            else if (op=="s_cmp_ge_u32") scc=value(0)>=value(1);
            else if (op=="s_cmp_eq_u32") scc=value(0)==value(1);
            else if (op=="s_sext_i32_i16") put(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(value(1))));
            else if (op=="s_abs_i32") put(std::abs(signed_value(1)));
            else if (op=="s_ff1_i32_b32") put(value(1)==0 ? ~0u : std::countr_zero(value(1)));
            else if (op=="s_bfm_b32") put(((1u<<(value(1)&31))-1)<<(value(2)&31));
            else if (op=="s_lshr_b32") put(value(1)>>(value(2)&31));
            else if (op=="s_lshl_b32") put(value(1)<<(value(2)&31));
            else if (op=="s_and_b32") put(value(1)&value(2));
            else if (op=="s_add_u32" || op=="v_add_u32") put(value(1)+value(2));
            else if (op=="s_sub_u32" || op=="v_sub_u32") {
                const bool skip=op=="s_sub_u32" && std::exchange(skip_first_scalar_subtract, false);
                put(skip ? value(1) : value(1)-value(2));
            }
            else if (op=="s_mul_i32" || op=="v_mul_lo_u32") put(value(1)*value(2));
            else if (op=="v_mul_hi_u32") put((std::uint64_t(value(1))*value(2))>>32);
            else if (op=="v_mul_u32_u24") put((value(1)&0xffffffu)*(value(2)&0xffffffu));
            else if (op=="v_cmpx_eq_u32") exec=value(1)==value(2);
            else if (op=="v_cmpx_ge_u32") exec=value(1)>=value(2);
            else if (op=="v_cmpx_gt_u32") exec=value(1)>value(2);
            else if (op=="v_cvt_f32_u32") put_f32(static_cast<float>(value(1)));
            else if (op=="v_rcp_iflag_f32") put_f32(1.0f/f32(1));
            else if (op=="v_mul_f32") put_f32(f32(1)*f32(2));
            else if (op=="v_cvt_u32_f32") {
                // AMDGPU float-to-unsigned conversion clamps overflow. The
                // reciprocal neighbor for d=1 can round the product to 2^32.
                const auto fp=f32(1);
                put(fp>=0x1p32f ? std::numeric_limits<std::uint32_t>::max() : static_cast<std::uint32_t>(fp));
            }
            else if (op=="v_cvt_f64_u32") put_f64(value(1));
            else if (op=="v_rcp_f64") put_f64(1.0/f64(1));
            else if (op=="v_mul_f64") put_f64(f64(1)*f64(2));
            else if (op=="v_cvt_u32_f64") put(static_cast<std::uint32_t>(f64(1)));
            else throw std::runtime_error("unmodeled launch mapping instruction: "+op);
        }
    }
};

constexpr c::register_name x{"X", make_scalar_register_operand(register_index{31})}, y{"Y", make_scalar_register_operand(register_index{32})}, batch{"Batch", make_scalar_register_operand(register_index{33})};
constexpr c::register_name nx{"TilesX", make_scalar_register_operand(register_index{44})}, ny{"TilesY", make_scalar_register_operand(register_index{45})}, gsu{"PackedGSU", make_scalar_register_operand(register_index{46})}, wgm{"PackedWGM", make_scalar_register_operand(register_index{47})};
constexpr c::grid_inputs grid{x, nx, ny, gsu};
constexpr c::grid_decode_registers decode_regs{x, y, batch, make_scalar_register_operand(register_index{48}), make_vector_register_operand(register_index{40}, register_count{2})};
constexpr c::workgroup_map_inputs map_inputs{wgm, nx, ny, "map_positive", "map_done"};
constexpr c::workgroup_map_registers map_regs{x, y, make_scalar_register_operand(register_index{48}), make_scalar_register_operand(register_index{49}), make_scalar_register_operand(register_index{50}), make_scalar_register_operand(register_index{51}), make_scalar_register_operand(register_index{52}), make_vector_register_operand(register_index{40}, register_count{4})};

struct tile {
    unsigned x, y, batch;
    friend bool operator==(const tile&, const tile&)=default;
};

tile grid_case(const c::raw_grid& decoded, unsigned index, unsigned split, unsigned problem_batches=2,
    bool should_stop=false, bool skip_batch_adjustment=false) {
    instruction_machine m;
    m.reg(x.range)=index;
    m.reg(nx.range)=2; // M=33 at MT=32.
    m.reg(ny.range)=3; // N=65 at MT=32.
    m.reg(gsu.range)=0x2220c000|split; // Routing and stagger bits must not enter the divisor.
    m.reg(make_scalar_register_operand(register_index{62}))=problem_batches;
    m.run(decoded.instructions, "route_join", skip_batch_adjustment);
    REQUIRE((m.stopped==should_stop && m.exec && m.reg(gsu.range)==(0x2220c000|split)));
    REQUIRE(m.reg(make_scalar_register_operand(register_index{49}))==split);
    return {m.reg(decoded.x.range), m.reg(decoded.y.range), m.reg(decoded.batch.range)};
}

void product_division_cases() {
    constexpr auto max=std::numeric_limits<std::uint32_t>::max();
    constexpr std::array numerators{0u, 1u, 7u, 8u, 9u, 0xfffffeu, 0xffffffu, 0x1000000u, 0x1000001u,
        0x7fffffffu, 0x80000000u, 0x80000001u, max-511, max-1, max};
    constexpr std::array divisors{1u, 2u, 3u, 7u, 8u, 9u, 255u, 256u, 257u, 0xfffffeu, 0xffffffu,
        0x1000000u, 0x1000001u, 0x7fffffffu, 0x80000000u, 0x80000001u, max-1, max};
    const c::register_name remainder{"Remainder", make_scalar_register_operand(register_index{36})};
    c::launch_detail::writer w;
    c::launch_detail::grid_quotient(w, x, x, y, make_vector_register_operand(register_index{38}, register_count{2}), c::register_offset{remainder, 0},
        c::uniform_division::full_width_u32);
    for (const auto d:divisors) for (const auto n:numerators) {
        instruction_machine m;
        m.reg(x.range)=n;
        m.reg(y.range)=d;
        m.run(w.assembly);
        CAPTURE(n, d);
        REQUIRE(m.exec);
        REQUIRE(m.reg(x.range)==n/d);
        REQUIRE(m.reg(remainder.range)==n%d);
    }
}

void grid_cases() {
    const auto ordinary=c::emit_grid_decode(grid, make_scalar_register_operand(register_index{49}), decode_regs, c::ordinary_grid_exit{"route_join"});
    const auto grouped=c::emit_grid_decode(grid, make_scalar_register_operand(register_index{49}), decode_regs, c::grouped_grid_exit{
        {"FreeSizes", make_scalar_register_operand(register_index{60}, register_count{3})}, "stop", "within_problem"});
    for (const auto* decoded:{&ordinary, &grouped}) {
        REQUIRE((grid_case(*decoded, 7, 2)==tile{1, 3, 0}));
        REQUIRE((grid_case(*decoded, 11, 2)==tile{1, 5, 0}));
        REQUIRE((grid_case(*decoded, 12, 2)==tile{0, 0, 1}));
        REQUIRE((grid_case(*decoded, 7, 1)==tile{1, 0, 1}));
    }
    REQUIRE((grid_case(grouped, 23, 2)==tile{1, 5, 1}));
    REQUIRE((grid_case(grouped, 24, 2, 2, true)==tile{0, 0, 2}));

    // Keep the flattened index in X across the batch boundary. The fixture
    // must distinguish this emitted mutation from the correct second batch.
    REQUIRE((grid_case(ordinary, 12, 2, 2, false, true)!=tile{0, 0, 1}));
}

tile map_case(const c::mapped_tile& mapped, unsigned x_in, unsigned normalized_y, int factor, unsigned tx, unsigned ty) {
    instruction_machine m;
    m.reg(x.range)=x_in;
    m.reg(y.range)=normalized_y;
    m.reg(batch.range)=17;
    m.reg(nx.range)=tx;
    m.reg(ny.range)=ty;
    m.reg(wgm.range)=0x03820000|std::uint16_t(factor);
    m.run(mapped.instructions);
    REQUIRE((m.exec && m.reg(batch.range)==17 && mapped.batch.range.first==batch.range.first));
    return {m.reg(mapped.x.range), m.reg(mapped.y.range), m.reg(mapped.batch.range)};
}

void wgm_cases() {
    const auto mapped=c::emit_workgroup_mapping(x, {y}, batch, map_inputs, map_regs);
    constexpr std::array identity{tile{0, 0, 17}, tile{1, 0, 17}, tile{0, 1, 17}, tile{1, 1, 17}, tile{0, 2, 17}, tile{1, 2, 17}};
    constexpr std::array positive{tile{0, 0, 17}, tile{0, 1, 17}, tile{1, 0, 17}, tile{1, 1, 17}, tile{0, 2, 17}, tile{1, 2, 17}};
    constexpr std::array negative{tile{0, 0, 17}, tile{0, 1, 17}, tile{2, 0, 17}, tile{1, 0, 17}, tile{1, 1, 17}, tile{2, 1, 17}};
    const auto check=[&](const auto& expected, int factor, unsigned tx, unsigned ty) {
        CAPTURE(factor, tx, ty);
        std::set<std::pair<unsigned, unsigned>> seen;
        for (unsigned i=0;i<expected.size();++i) {
            CAPTURE(i);
            const auto got=map_case(mapped, i%tx, i/tx, factor, tx, ty);
            REQUIRE((got==expected[i] && got.x<tx && got.y<ty));
            const auto inserted=seen.emplace(got.x, got.y).second;
            REQUIRE(inserted);
        }
        REQUIRE(seen.size()==tx*ty);
    };
    check(identity, 0, 2, 3);
    check(identity, 1, 2, 3);
    check(identity, -1, 2, 3);
    check(positive, 2, 2, 3); // Final Y band is only one row.
    check(negative, -2, 3, 2); // Final X band is only one column.
    // Interleaved split-two raw Y=3 represents normalized Y=1, split=1.
    REQUIRE((map_case(mapped, 0, 1, 2, 2, 3)==tile{1, 0, 17}));
    REQUIRE((map_case(mapped, 0, 3, 2, 2, 3)!=tile{1, 0, 17}));
}

void xcc_cases() {
    constexpr c::xcc_remap_inputs input{x, wgm, make_scalar_register_operand(register_index{53}), "xcc_skip", "xcc_nonzero"};
    constexpr c::xcc_remap_registers registers{make_scalar_register_operand(register_index{48}), make_scalar_register_operand(register_index{49}), make_scalar_register_operand(register_index{50}), make_scalar_register_operand(register_index{51}), make_scalar_register_operand(register_index{52}), make_vector_register_operand(register_index{40}, register_count{4})};
    const auto instructions=c::emit_xcc_remap(input, registers);
    const auto check=[&](const auto& expected, unsigned width, unsigned cu_count) {
        CAPTURE(width, cu_count);
        for (unsigned i=0;i<expected.size();++i) {
            CAPTURE(i);
            instruction_machine m;
            m.reg(x.range)=i;
            m.reg(wgm.range)=(width<<16)|(cu_count<<22)|2;
            m.reg(input.workgroup_count)=expected.size();
            m.run(instructions);
            REQUIRE((m.exec && m.reg(x.range)==expected[i]));
        }
    };
    check(std::array{0u, 1u, 2u}, 1, 0);
    check(std::array{0u, 5u, 1u, 6u, 2u, 7u, 3u, 8u, 4u, 9u, 10u}, 2, 0);
    check(std::array{0u, 2u, 1u, 3u, 4u, 6u, 5u, 7u, 8u, 9u}, 2, 4);
}

void binding_cases() {
    const auto rejects=[](auto&& emit) {
        REQUIRE_THROWS_AS(emit(), std::invalid_argument);
    };
    rejects([] { (void)c::emit_grid_decode(grid, decode_regs.scratch, decode_regs, c::ordinary_grid_exit{"join"}); });
    rejects([] {
        auto r=map_regs;
        r.mapped_y.range=make_scalar_register_operand(register_index{50});
        (void)c::emit_workgroup_mapping(x, {y}, batch, map_inputs, r);
    });
    rejects([] {
        auto r=map_regs;
        r.factor=batch.range;
        (void)c::emit_workgroup_mapping(x, {y}, batch, map_inputs, r);
    });
}

} // namespace

TEST_CASE("Grid decode separates tile, split, and batch coordinates", "[isolated-unit][launch-mapping]") {
    grid_cases();
}

TEST_CASE("Grid division returns exact quotients and remainders across u32", "[isolated-unit][launch-mapping]") {
    product_division_cases();
}

TEST_CASE("Signed workgroup mapping preserves the grid in partial bands", "[isolated-unit][launch-mapping]") {
    wgm_cases();
}

TEST_CASE("XCC remapping respects cluster width and CU count", "[isolated-unit][launch-mapping]") {
    xcc_cases();
}

TEST_CASE("Launch mapping rejects incompatible register bindings", "[isolated-unit][launch-mapping]") {
    binding_cases();
}

TEST_CASE("Grid decode enforces its in-place binding and grouped exit contract", "[isolated-unit][launch-mapping]") {
    using Catch::Matchers::Message;
    auto regs=decode_regs;
    const auto masked_split=make_scalar_register_operand(register_index{49});
    c::grouped_grid_exit exit{{"FreeSizes", make_scalar_register_operand(register_index{60}, register_count{3})},
        "stop", "within_problem"};
    const auto emit=[&] { return c::emit_grid_decode(grid, masked_split, regs, exit); };
    SECTION("X must replace the flattened index in the same register") {
        regs.raw_x.range=make_scalar_register_operand(register_index{70});
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
            Message("grid decode raw X must replace flattened workgroup in place"));
    }
    SECTION("The grouped exit needs a third free size for the batch bound") {
        exit.free_sizes.range=make_scalar_register_operand(register_index{60}, register_count{2});
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
            Message("grouped grid requires the free-size SGPR range"));
    }
    SECTION("The stop and continue destinations cannot share a label") {
        exit.continue_label=exit.stop;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
            Message("launch mapping labels must be nonempty and distinct"));
    }
}
