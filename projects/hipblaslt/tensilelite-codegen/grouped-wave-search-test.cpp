// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped-wave-search.hpp"
#include "grouped-wave-search.hpp"

#include <array>
#include <bit>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <map>
#include <vector>

namespace {

namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
using u32=std::uint32_t;
using u64=std::uint64_t;
using dimensions=std::array<u32, 4>;
constexpr auto lanes=c::grouped_wave_search::lanes;
constexpr auto row_lanes=c::grouped_wave_search::row_lanes;
constexpr u64 base=0x120000000ull;
constexpr unsigned k0_vgpr_budget=56;
constexpr c::grouped_strides k0_record_strides{124, 228};

constexpr c::register_operand sgpr(unsigned first, unsigned width = 1) {
    return c::make_scalar_register_operand(c::register_index{first}, c::register_count{width});
}

constexpr c::register_operand vgpr(unsigned first, unsigned width = 1) {
    return c::make_vector_register_operand(c::register_index{first}, c::register_count{width});
}

constexpr c::kernel_entry_bindings search_entry{
    .argument_base = {"table", sgpr(8, 2)},
    .workgroups = {"workgroup", sgpr(10, 3)},
    .wgm = {"mapping", sgpr(13)},
    .stagger = {"stagger", sgpr(14)},
    .gsu = {"split", sgpr(15)},
    .arg_type = {"route", sgpr(16)},
    .serial = {"serial", vgpr(6)},
    .gemm_count = sgpr(17),
    .decoded_type = sgpr(18),
    .workgroup_count = sgpr(19),
    .inline_payload = sgpr(20, 22),
};
constexpr c::grouped_selection_registers search_registers{
    .walk_base = sgpr(48, 2), .prefetched_dimensions = sgpr(56, 4),
    .position = sgpr(42), .route = sgpr(43), .stride = sgpr(44), .walk_offset = sgpr(45),
    .cumulative = sgpr(46), .problem_tiles = sgpr(50), .tiles_n = sgpr(51), .remainder = sgpr(52),
};
constexpr c::grouped_strides search_strides{32, 48};
constexpr c::grouped_labels search_routes{
    "entry", "external_stride", "scan", "scalar_loop", "scalar_last", "found",
    "load_external", "loaded", "join",
};
constexpr c::grouped_wave_labels search_labels{
    "single", "wave_loop", "loads_done", "has_tile",
    {"last0", "last1", "last2", "last3", "last4", "last5"},
    {"hit0", "hit1", "hit2", "hit3", "hit4", "hit5"},
    {"select0", "select1", "select2", "select3", "select4", "select5"},
};

// Execute the emitted selection nodes for one complete wave. The fixture
// reads mock records; device scheduling and hazards are outside its scope.
struct wave {
    std::array<u32, 128> scalar{};
    std::array<std::array<u32, lanes>, 128> vector{};
    std::span<const dimensions> records;
    unsigned stride, table_bytes;
    unsigned scalar_loads=0, vector_loads=0;
    u64 vcc=0;
    bool scc=false;

    dimensions load(u64 address, unsigned offset) const {
        REQUIRE((address==base && offset>=table_bytes && (offset-table_bytes)%stride==0));
        const auto index=(offset-table_bytes)/stride;
        REQUIRE(index<records.size());
        return records[index];
    }

    u64 read(c::register_operand r, unsigned lane=0) const {
        if (r.bank==c::operand_bank::vector) return vector.at(r.first).at(lane);
        REQUIRE(r.width<=2);
        return scalar.at(r.first)|(r.width==2 ? u64(scalar.at(r.first+1))<<32 : 0);
    }

    void write(c::register_operand r, u64 value, unsigned lane=0) {
        if (r.bank==c::operand_bank::vector) vector.at(r.first).at(lane)=static_cast<u32>(value);
        else {
            REQUIRE(r.width<=2);
            scalar.at(r.first)=static_cast<u32>(value);
            if (r.width==2) scalar.at(r.first+1)=static_cast<u32>(value>>32);
        }
    }

    std::string run(const c::kernel_assembly& assembly) {
        std::map<std::string_view, std::size_t> labels;
        std::vector<std::pair<const c::assembly_instruction*, const c::reference_node_style*>> code;
        for (const auto& section:assembly.sections) {
            if (const auto* label=std::get_if<c::reference_label>(&section)) {
                const auto inserted=labels.emplace(label->name, code.size()).second;
                REQUIRE(inserted);
            }
            if (const auto* body=std::get_if<c::reference_instructions>(&section)) {
                const auto& nodes=body->sequence.nodes();
                for (unsigned i=0;i<nodes.size();++i)
                    code.emplace_back(&std::get<c::assembly_instruction>(nodes[i]), &body->styles.at(i));
            }
        }

        unsigned budget=1400;
        for (std::size_t pc=0;pc<code.size();) {
            if (budget==0) FAIL("Wave search failed to terminate");
            --budget;
            const auto [ins, style]=code[pc++];
            const auto& op=ins->opcode;
            const auto reg=[&](unsigned i) { return std::get<c::register_operand>(ins->operands.at(i)); };
            const auto value=[&](unsigned i, unsigned lane=0)->u64 {
                if (const auto* r=std::get_if<c::register_operand>(&ins->operands.at(i))) return read(*r, lane);
                if (const auto* imm=std::get_if<std::int64_t>(&ins->operands.at(i))) return static_cast<u32>(*imm);
                REQUIRE(std::get<std::string>(ins->operands.at(i))=="vcc");
                return vcc;
            };
            const auto put=[&](u64 bits, unsigned lane=0) { write(reg(0), bits, lane); };
            if (op=="s_branch" || op=="s_cbranch_scc1" || op=="s_cbranch_scc0") {
                if ((op=="s_cbranch_scc1" && !scc) || (op=="s_cbranch_scc0" && scc)) continue;
                const auto& target=std::get<std::string>(ins->operands[0]);
                const auto where=labels.find(target);
                if (where==labels.end()) return target;
                pc=where->second;
            } else if (op=="s_endpgm") return op;
            else if (op=="s_waitcnt" || op=="s_nop") continue;
            else if (op=="s_mov_b32" || op=="s_mov_b64") put(value(1));
            else if (op=="s_cmp_eq_u32" || op=="s_cmpk_eq_u32" || op=="s_cmp_eq_i32") scc=value(0)==value(1);
            else if (op=="s_cmp_ge_u32") scc=value(0)>=value(1);
            else if (op=="s_cmp_lt_u32") scc=value(0)<value(1);
            else if (op=="s_and_b32" || op=="s_or_b32") {
                const auto bits=op=="s_and_b32" ? value(1)&value(2) : value(1)|value(2);
                put(bits);
                scc=bits!=0;
            } else if (op=="s_mul_i32") put(value(1)*value(2));
            else if (op=="s_sub_u32") put(value(1)-value(2));
            else if (op=="s_lshr_b32") put(value(1)>>value(2));
            else if (op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=value(1)+value(2)+(op=="s_addc_u32" && scc);
                put(sum);
                scc=sum>>32;
            } else if (op=="s_ff1_i32_b32") {
                const auto bits=static_cast<u32>(value(1));
                put(bits ? static_cast<u32>(std::countr_zero(bits)) : 0xffffffffu);
            } else if (op=="s_cselect_b32") put(value(scc ? 1 : 2));
            else if (op=="s_load_dwordx4") {
                const auto dimensions=load(value(1), value(2));
                for (unsigned i=0;i<4;++i) write(reg(0).part(i), dimensions[i]);
                ++scalar_loads;
            } else if (op=="v_readlane_b32") put(value(1, static_cast<unsigned>(value(2))));
            else if (op=="global_load_dwordx4") {
                for (unsigned lane=0;lane<lanes;++lane) {
                    const auto dimensions=load(value(2), value(1, lane));
                    for (unsigned i=0;i<4;++i) write(reg(0).part(i), dimensions[i], lane);
                }
                ++vector_loads;
            } else if (op=="v_cmp_gt_u32" || op=="v_cmp_lt_u32") {
                u64 predicate=0;
                for (unsigned lane=0;lane<lanes;++lane)
                    predicate|=u64(op=="v_cmp_lt_u32" ? value(1, lane)<value(2, lane) : value(1, lane)>value(2, lane))<<lane;
                if (const auto* mask=std::get_if<c::register_operand>(&ins->operands[0])) write(*mask, predicate);
                else { REQUIRE(std::get<std::string>(ins->operands[0])=="vcc"); vcc=predicate; }
            } else if (op=="v_addc_co_u32") {
                const auto carry=value(4);
                u64 new_carry=0;
                for (unsigned lane=0;lane<lanes;++lane) {
                    const auto sum=value(2, lane)+value(3, lane)+((carry>>lane)&1);
                    put(sum, lane);
                    new_carry|=(sum>>32)<<lane;
                }
                vcc=new_carry;
            } else for (unsigned lane=0;lane<lanes;++lane) {
                if (op=="v_mov_b32") {
                    if (style->modifier) {
                        const auto shift=std::get<c::reference_dpp_row_shift>(*style->modifier).lanes;
                        if (lane%row_lanes>=shift) put(value(1, lane-shift), lane);
                    } else put(value(1, lane), lane);
                } else if (op=="v_lshrrev_b32") put(value(2, lane)>>value(1, lane), lane);
                else if (op=="v_and_b32") put(value(1, lane)&value(2, lane), lane);
                else if (op=="v_mul_lo_u32") put(value(1, lane)*value(2, lane), lane);
                else if (op=="v_add_u32") put(value(1, lane)+value(2, lane), lane);
                else if (op=="v_cndmask_b32") put(value((value(3)>>lane)&1 ? 2 : 1, lane), lane);
                else FAIL("Unmodeled grouped instruction: " << op);
            }
        }
        return {};
    }
};

void check(const c::grouped_selection& selection, std::span<const dimensions> records, bool external,
    unsigned split, unsigned workload, std::optional<std::pair<unsigned, unsigned>> expected,
    std::optional<unsigned> expected_vector_loads=std::nullopt, c::grouped_strides strides=k0_record_strides) {
    const auto record_count=records.size();
    CAPTURE(external, split, workload, record_count);
    const auto& entry=selection.entry;
    wave machine{{}, {}, records, external ? strides.external : strides.packed,
        external ? 0u : 4u*static_cast<unsigned>(records.size())};
    machine.write(entry.argument_base.range, base);
    machine.write(entry.arg_type.range, 0x7f00u|(external ? 2u : 1u));
    machine.write(entry.gsu.range, 0x3000u|split); // Internal bits must not change the real split count.
    machine.write(entry.gemm_count, records.size());
    machine.write(entry.workgroups.range.part(0), workload);
    for (unsigned lane=0;lane<lanes;++lane) machine.write(entry.serial.range, 192+lane, lane);
    const auto result=machine.run(selection.instructions);
    REQUIRE((records.size()==1)==(machine.scalar_loads==1));
    REQUIRE((records.size()>1)==(machine.vector_loads>0));
    if (expected_vector_loads) REQUIRE(machine.vector_loads==*expected_vector_loads);
    if (!expected) {
        REQUIRE(result=="s_endpgm");
        return;
    }
    REQUIRE(result==(external ? "label_LoadExternalStruct" : ""));
    REQUIRE(machine.read(selection.problem_index)==expected->first);
    REQUIRE(machine.read(selection.local_workgroup)==expected->second);
    for (unsigned i=0;i<4;++i) {
        CAPTURE(i);
        REQUIRE(machine.read(selection.dimensions.part(i))==records[expected->first][i]);
    }
}

} // namespace

TEST_CASE("Grouped wave search selects on both sides of its load boundary",
          "[grouped][wave-search][isolated-unit]") {
    using Catch::Generators::table;
    const auto& [chunks, scratch_width] = GENERATE(table<unsigned, unsigned>({{1, 9}, {5, 25}, {6, 29}}));
    CAPTURE(chunks);
    const auto selection = c::emit_grouped_wave_selection(search_entry, search_strides, search_registers,
        search_routes, {vgpr(64, scratch_width), {8, 4}, chunks}, search_labels);

    // Each record in the first load owns one tile. The next record owns eight:
    // two tiles in each dimension, with two batches and no split reduction.
    const unsigned first_of_next_load = chunks * 64;
    std::vector<dimensions> records(first_of_next_load + 1, {8, 4, 1, 19});
    records[first_of_next_load - 1] = {8, 4, 1, 37};
    records.back() = {9, 5, 2, 73};

    SECTION("The last record in the first load is selected without another load") {
        check(selection, records, false, 1, first_of_next_load - 1,
            std::pair{first_of_next_load - 1, 0u}, chunks, search_strides);
    }
    SECTION("The next load uses the remaining workgroup index inside its first record") {
        check(selection, records, false, 1, first_of_next_load + 7,
            std::pair{first_of_next_load, 7u}, chunks + 1, search_strides);
    }
    SECTION("The first workgroup beyond the final tile has no record") {
        check(selection, records, false, 1, first_of_next_load + 8, std::nullopt,
            chunks + 1, search_strides);
    }
}

TEST_CASE("Grouped wave search rejects invalid caller configurations before emission",
          "[grouped][wave-search][isolated-unit]") {
    c::grouped_wave_search configuration{vgpr(64, 9), {8, 4}, 1};
    auto registers = search_registers;
    auto labels = search_labels;
    const auto emit = [&] {
        return c::emit_grouped_wave_selection(search_entry, search_strides, registers,
            search_routes, configuration, labels);
    };

    SECTION("The chunk count cannot be zero or exceed six") {
        configuration.active_chunks = GENERATE(0u, 7u);
        CAPTURE(configuration.active_chunks);
        REQUIRE_THROWS_MATCHES((void)emit(), std::invalid_argument,
            Catch::Matchers::Message("grouped wave chunk count exceeds scratch capacity or is zero"));
    }
    SECTION("The scratch range must hold both dimensions and scan temporaries") {
        const auto [chunks, short_width] = GENERATE(Catch::Generators::table<unsigned, unsigned>({
            {1, 8}, {6, 28},
        }));
        CAPTURE(chunks);
        configuration.active_chunks = chunks;
        configuration.scratch = vgpr(64, short_width);
        REQUIRE_THROWS_MATCHES((void)emit(), std::invalid_argument,
            Catch::Matchers::Message("batch transport register shape"));
    }
    SECTION("The wave mask requires an even scalar register") {
        registers.remainder = sgpr(53);
        REQUIRE_THROWS_MATCHES((void)emit(), std::invalid_argument,
            Catch::Matchers::Message("grouped wave mask must start at an even SGPR"));
    }
    SECTION("Each tile dimension must be a power of two") {
        configuration.macro_tile[1] = 6;
        REQUIRE_THROWS_MATCHES((void)emit(), std::invalid_argument,
            Catch::Matchers::Message("grouped wave tile must be a power of two"));
    }
    SECTION("A hit label cannot also identify the end of the same chunk") {
        configuration.active_chunks = 6;
        configuration.scratch = vgpr(64, 29);
        const auto chunk = GENERATE(0u, 5u);
        CAPTURE(chunk);
        labels.hit[chunk] = labels.last[chunk];
        REQUIRE_THROWS_MATCHES((void)emit(), std::invalid_argument,
            Catch::Matchers::Message("invalid grouped wave search label"));
    }
}

TEST_CASE("Grouped wave search rejects labels shared with the route",
          "[grouped][wave-search][isolated-unit]") {
    auto labels = search_labels;
    labels.loop = search_routes.found;

    REQUIRE_THROWS_MATCHES(
        (void)c::emit_grouped_wave_selection(search_entry, search_strides, search_registers,
            search_routes, {vgpr(64, 9), {8, 4}, 1}, labels),
        std::invalid_argument, Catch::Matchers::Message("grouped wave search label also used by route: found"));
}

TEST_CASE("Grouped wave search locates square tiles across packed and external records", "[integration][grouped][wave-search]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto scratch=app::allocate_k0_wave_search_scratch(entry.bindings.serial.range, k0_vgpr_budget);
    REQUIRE((scratch.first==28 && scratch.width==25));
    const auto scalar=app::resolve_k0_grouped_registers(entry.bindings).selection;
    const auto selection=app::emit_k0_product_grouped_selection(entry.bindings, {124, 228}, scalar, scratch);
    const auto selection_case=[&](const auto& records, bool ext, unsigned split, unsigned wg, unsigned gemm, unsigned local) {
        check(selection, records, ext, split, wg, std::pair{gemm, local});
    };

    const std::array<dimensions, 1> one{dimensions{33, 17, 2, 19}};
    const std::array<dimensions, 1> empty{dimensions{0, 32, 1, 19}};
    for (const bool external:{false, true}) {
        selection_case(one, external, 2, 7, 0, 7);
        check(selection, one, external, 2, 8, std::nullopt);
        check(selection, empty, external, 1, 0, std::nullopt);
        std::array<dimensions, 321> records{};
        for (unsigned i=0;i<records.size();++i) records[i]={32, 32, 1, 1000+i};
        for (unsigned wg:{0, 15, 16, 31, 32, 47, 48, 63, 64, 319, 320})
            selection_case(records, external, 1, wg, wg, 0);
        check(selection, records, external, 1, 321, std::nullopt);
        records[63][0]=0;
        records[64][1]=33;
        records[64][2]=2;
        selection_case(records, external, 1, 63, 64, 0);
        selection_case(records, external, 1, 66, 64, 3);
        selection_case(records, external, 1, 67, 65, 0);
        selection_case(records, external, 1, 322, 320, 0);
        check(selection, records, external, 1, 323, std::nullopt);
    }
}

TEST_CASE("Grouped wave search locates rectangular tiles with bounded loads", "[integration][grouped][wave-search]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto scalar=app::resolve_k0_grouped_registers(entry.bindings).selection;
    auto narrow_registers=app::k0_entry_registers;
    narrow_registers.serial.range=c::make_vector_register_operand(c::register_index{30});
    const auto narrow_entry=c::emit_kernel_entry(app::k0_entry_inputs, narrow_registers);
    const auto rectangle_scratch=app::allocate_k0_wave_search_scratch(narrow_entry.bindings.serial.range, k0_vgpr_budget);
    REQUIRE(rectangle_scratch.first==32);
    REQUIRE(rectangle_scratch.width==21);
    const auto rectangle=app::emit_k0_product_grouped_selection(narrow_entry.bindings, {124, 228}, scalar,
        rectangle_scratch, {32, 16}, 4);
    const std::array<dimensions, 1> one{dimensions{33, 17, 2, 19}};
    for (const bool external:{false, true}) {
        // The scalar fallback must ceil-divide N by 16 too.
        check(rectangle, one, external, 2, 15, std::pair{0u, 15u}, 0);
        check(rectangle, one, external, 2, 16, std::nullopt, 0);
        std::array<dimensions, 257> four_chunks{};
        for (unsigned i=0;i<four_chunks.size();++i) four_chunks[i]={32, 16, 1, 2000+i};
        // The first load stops at 256 records; choosing record 256 takes another load.
        check(rectangle, four_chunks, external, 1, 255, std::pair{255u, 0u}, 4);
        check(rectangle, four_chunks, external, 1, 256, std::pair{256u, 0u}, 5);
        check(rectangle, four_chunks, external, 1, 257, std::nullopt, 5);
        four_chunks[63][0]=0;
        four_chunks[64][1]=17;
        check(rectangle, four_chunks, external, 1, 64, std::pair{64u, 1u}, 4);
    }
}

TEST_CASE("Product grouped selection reaches the sixth chunk on packed and external routes",
          "[integration][grouped][wave-search]") {
    constexpr unsigned gfx942_vgpr_budget = 88;
    constexpr unsigned last_of_fifth_chunk = 319;
    constexpr unsigned first_of_sixth_chunk = 320;
    constexpr unsigned last_of_sixth_chunk = 383;
    constexpr unsigned first_of_next_load = 384;
    const auto entry = c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto scalar = app::resolve_k0_grouped_registers(entry.bindings).selection;
    const auto scratch = app::allocate_k0_wave_search_scratch(entry.bindings.serial.range, gfx942_vgpr_budget);
    const auto selection = app::emit_k0_product_grouped_selection(entry.bindings, {124, 228}, scalar,
        scratch, {32, 32}, 6);

    std::vector<dimensions> records(first_of_next_load + 1, {32, 32, 1, 19});
    records[last_of_fifth_chunk][3] = 37;
    records[first_of_sixth_chunk][3] = 47;
    records[last_of_sixth_chunk][3] = 59;
    records[first_of_next_load][3] = 73;
    const bool external = GENERATE(false, true);
    SECTION("Boundary workgroups select the expected record and require the expected number of loads") {
        const auto [workgroup, loads] = GENERATE_COPY(Catch::Generators::table<unsigned, unsigned>({
            {last_of_fifth_chunk, 6}, {first_of_sixth_chunk, 6},
            {last_of_sixth_chunk, 6}, {first_of_next_load, 7},
        }));
        check(selection, records, external, 1, workgroup, std::pair{workgroup, 0u}, loads);
    }
    SECTION("Work beyond the final record terminates") {
        check(selection, records, external, 1, first_of_next_load + 1, std::nullopt, 7);
    }
}

TEST_CASE("Product grouped selection hands off to the external record loader", "[isolated-unit][grouped]") {
    const auto selection=app::emit_k0_product_grouped_selection(search_entry, {124, 228},
        search_registers, vgpr(64, 25));
    constexpr std::array<dimensions, 2> records{{{32, 32, 1, 19}, {33, 32, 1, 73}}};
    // The first problem takes one tile. The next problem's second tile has workgroup index 2.
    check(selection, records, true, 1, 2, std::pair{1u, 1u}, 1u);
}
