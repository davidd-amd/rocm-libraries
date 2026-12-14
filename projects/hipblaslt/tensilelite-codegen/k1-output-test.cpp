// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k1-output.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>

namespace {

namespace codegen = tensilelite::codegen;

constexpr codegen::register_operand scalar_register(unsigned first, unsigned width = 1) {
    return codegen::make_scalar_register_operand(codegen::register_index{first}, codegen::register_count{width});
}
constexpr codegen::register_operand vector_register(unsigned first, unsigned width = 1) {
    return codegen::make_vector_register_operand(codegen::register_index{first}, codegen::register_count{width});
}

constexpr std::uint32_t c_oob = 0xffffe000;
constexpr std::uint32_t d_oob = std::numeric_limits<std::uint32_t>::max();
constexpr codegen::k1_output_parameters inputs{
    .lanes = {.m = vector_register(0), .n = vector_register(1),
              .c_row = vector_register(2), .d_row = vector_register(3)},
    .mapped_x = {"groupM", scalar_register(0)}, .mapped_y = {"groupN", scalar_register(1)},
    .tiles_x = {"tileCountM", scalar_register(2)}, .tiles_y = {"tileCountN", scalar_register(3)},
    .srd_c = {"C", scalar_register(8, 4)}, .alpha = {"alpha", scalar_register(12, 2)}, .beta = {"beta", scalar_register(14)},
    .activation_type = {"activation", scalar_register(15)}, .activation_alpha = {"lo", scalar_register(16)},
    .activation_beta = {"hi", scalar_register(17)}, .values = {"values", vector_register(64, 24)},
    .accumulators = {11, 4}, .lds = {.bias = 32, .scale = 96, .base = 1024}, .tile = {16, 16},
    .remap = {.lds_write = vector_register(4), .lds_read = vector_register(5), .global_m = vector_register(6), .global_n = vector_register(7), .local_n = vector_register(8),
              .rows_per_load = 8, .lds_row_stride = 20, .stride_d = {"strideD", scalar_register(18)}, .srd_d = {"D", scalar_register(20, 4)},
              .m = {"sizeM", scalar_register(4)}, .n = {"sizeN", scalar_register(5)}, .read_values = vector_register(12, 4), .normal_address = vector_register(16),
              .edge_m = vector_register(17), .edge_n = vector_register(18), .edge_address = vector_register(19), .mask_m = scalar_register(26, 2), .mask_mn = scalar_register(28, 2)},
    .buffer_oob = {"clipC", c_oob},
};

constexpr unsigned elements_per_batch = 4;

constexpr codegen::k1_vector_epilogue vector_epilogue_registers(unsigned first_value) {
    return {
        .values = vector_register(first_value, elements_per_batch),
        .bias = vector_register(32, elements_per_batch),
        .scale = vector_register(36, elements_per_batch),
        .old_c = vector_register(40, elements_per_batch),
        .offset_c = vector_register(44),
        .offset_d = vector_register(45),
        .offset_lds = vector_register(46),
        .tile_scratch = scalar_register(24),
    };
}

constexpr std::array<codegen::k1_scalar_element, elements_per_batch> scalar_epilogue_registers(unsigned first_value) {
    std::array<codegen::k1_scalar_element, elements_per_batch> registers{};
    for (unsigned element = 0; element < registers.size(); ++element) {
        registers[element] = {
            .value = vector_register(first_value + element),
            .bias = vector_register(32 + element),
            .scale = vector_register(36 + element),
            .old_c = vector_register(40 + element),
            .offset = vector_register(44 + element),
            .offset_lds = vector_register(48 + element),
        };
    }
    return registers;
}

constexpr codegen::k1_output_register_bindings bindings{
    .normal = vector_epilogue_registers(64),
    .aligned = vector_epilogue_registers(68),
    .beta_normal = vector_epilogue_registers(72),
    .beta_aligned = vector_epilogue_registers(76),
    .unaligned = scalar_epilogue_registers(80),
    .beta_unaligned = scalar_epilogue_registers(84),
    .activation_tmp = vector_register(54),
    .oob = vector_register(55),
    .tile_dispatch = scalar_register(30, 2),
    .mask_c = scalar_register(32, 2),
};
constexpr codegen::k1_optimized_output_label_set opt{{"fast", "fast_factor", "fast_vector"}, "_fast", "fast_done"};
constexpr codegen::k1_output_labels zero{
    "zero", "zero_factor", "zero_n", "zero_m", "zero_full", "zero_full_end", "zero_scalar", "zero_scalar_join",
    {"_zero_full", "_zero_n", "_zero_m"},
};
constexpr codegen::k1_output_labels active{
    "active", "active_factor", "active_n", "active_m", "active_full", "active_full_end", "active_scalar", "active_scalar_join",
    {"_active_full", "_active_n", "_active_m"},
};
constexpr std::string_view end = "output_done";

codegen::k1_store_regions emit(const codegen::k1_output_parameters& params = inputs,
                              const codegen::k1_output_register_bindings& regs = bindings) {
    return codegen::emit_k1_output(params, regs, opt, zero, active, end);
}

struct lane_input {
    std::array<unsigned, 2> extents{32, 32}, group{1, 1};
    std::array<unsigned, 2> mn{20, 18}, remap_mn{22, 19};
    unsigned c_row = 74, remap_local_n = 3, c_offset = 376;
    std::array<float, 4> accumulators{2, 4, 6, 8};
    float beta = 0;
    unsigned activation = 0;
};

using memory_value = std::pair<std::uint32_t, std::vector<float>>;
struct lane_effects {
    std::vector<std::pair<std::uint32_t, unsigned>> c_loads;
    std::vector<memory_value> staged, d_stores;
    std::vector<std::uint32_t> d_offsets;
    std::string exit;
};

// Interpret one lane of the emitted fragment. Seed the two remap reads with
// results from other lanes; check this lane's epilogue separately at its LDS writes.
lane_effects run_lane(const codegen::k1_store_regions& output, const lane_input& test, bool optimized = false) {
    using word = std::uint32_t;
    std::array<std::optional<word>, codegen::prototype_register_bound> scalars, vectors;
    const auto reg = [&](codegen::register_operand r, unsigned i = 0) -> std::optional<word>& {
        return (r.bank == codegen::operand_bank::scalar ? scalars : vectors).at(r.part(i).first);
    };
    const auto bits = [](float f) { return std::bit_cast<word>(f); };
    reg(inputs.mapped_x.range) = test.group[0];
    reg(inputs.mapped_y.range) = test.group[1];
    reg(inputs.tiles_x.range) = reg(inputs.tiles_y.range) = 2;
    reg(inputs.remap.m.range) = test.extents[0];
    reg(inputs.remap.n.range) = test.extents[1];
    reg(inputs.alpha.range) = bits(0.5f);
    reg(inputs.alpha.range, 1) = bits(8.0f); // Only the low alpha word should feed either packed result.
    reg(inputs.beta.range) = bits(test.beta);
    reg(inputs.activation_type.range) = test.activation;
    reg(inputs.remap.stride_d.range) = 41;
    reg(inputs.lanes.m) = test.mn[0];
    reg(inputs.lanes.n) = test.mn[1];
    reg(inputs.lanes.c_row) = test.c_row;
    reg(inputs.lanes.d_row) = (test.mn[1] % 16) * 41;
    reg(inputs.remap.global_m) = test.remap_mn[0];
    reg(inputs.remap.global_n) = test.remap_mn[1];
    reg(inputs.remap.local_n) = test.remap_local_n;
    reg(inputs.remap.lds_write) = 416;
    reg(inputs.remap.lds_read) = 144;

    std::map<word, float> lds, old_c;
    const auto coord_byte = (test.mn[0] % 16) * 4;
    const auto seed = [](auto& memory, word address, std::array<float, 4> values) {
        for (unsigned i = 0; i < values.size(); ++i) memory.emplace(address + 4 * i, values[i]);
    };
    seed(lds, 1056 + coord_byte, {-3, -6, 1, 2});
    seed(lds, 1120 + coord_byte, {2, 3, 4, 5});
    lds.insert({{144, 31}, {148, 32}, {784, 81}, {788, 82}});
    seed(old_c, test.c_offset, {6, 8, 10, 12});

    std::vector<std::pair<const codegen::assembly_instruction*, const codegen::reference_node_style*>> code;
    std::map<std::string_view, std::size_t> labels;
    const auto append = [&](const auto& region) {
        for (const auto& section : region.sections) {
            if (const auto* label = std::get_if<codegen::reference_label>(&section);
                label && !labels.emplace(label->name, code.size()).second)
                throw std::runtime_error("Duplicate output label: " + label->name);
            if (const auto* block = std::get_if<codegen::reference_instructions>(&section)) {
                for (unsigned i = 0; i < block->sequence.nodes().size(); ++i)
                    code.emplace_back(&std::get<codegen::assembly_instruction>(block->sequence.nodes()[i]), &block->styles.at(i));
            }
        }
    };
    if (optimized) append(output.optimized);
    else { append(output.beta_zero); append(output.beta_active); }

    lane_effects result;
    bool scc = false;
    unsigned budget = 500;
    for (std::size_t pc = 0; pc < code.size();) {
        if (!budget--) throw std::runtime_error("Output fragment did not terminate");
        const auto [inst, style] = code[pc++];
        const auto& op = inst->opcode;
        const auto& args = inst->operands;
        INFO("While executing " << op);
        const auto operand = [&](unsigned i) { return std::get<codegen::register_operand>(args.at(i)); };
        const auto arg = [&](unsigned i) -> word {
            if (const auto* r = std::get_if<codegen::register_operand>(&args.at(i))) return reg(*r).value();
            return static_cast<word>(std::get<std::int64_t>(args.at(i)));
        };
        const auto farg = [&](unsigned i, unsigned lane = 0) {
            if (const auto* integer = std::get_if<std::int64_t>(&args.at(i))) return static_cast<float>(*integer);
            return std::bit_cast<float>(reg(operand(i), lane).value());
        };
        const auto put = [&](word value) { reg(operand(0)) = value; };
        if (op == "s_branch" || op == "s_cbranch_scc0" || op == "s_cbranch_scc1") {
            if ((op == "s_cbranch_scc0" && scc) || (op == "s_cbranch_scc1" && !scc)) continue;
            const auto& target = std::get<std::string>(args.at(0));
            pc = labels.at(target);
            if (target == end || target == opt.end) result.exit = target;
        } else if (op == "s_endpgm") {
            REQUIRE(result.exit == opt.end);
            return result;
        } else if (op == "s_cmpk_eq_u32") scc = arg(0) == arg(1);
        else if (op == "s_cmp_ge_u32") scc = arg(0) >= arg(1);
        else if (op == "s_cmpk_gt_u32") scc = arg(0) > arg(1);
        else if (op == "s_cselect_b32") put(arg(scc ? 1 : 2));
        else if (op == "s_and_b32" || op == "s_and_b64") {
            const auto mask = arg(1) & arg(2);
            put(mask);
            scc = mask != 0;
        } else if (op == "s_add_u32") {
            const auto sum = std::uint64_t{arg(1)} + arg(2);
            put(static_cast<word>(sum));
            scc = sum >> 32;
        } else if (op == "v_add_u32") put(arg(1) + arg(2));
        else if (op == "v_add_co_u32") put(arg(2) + arg(3));
        else if (op == "v_sub_u32") put(arg(1) - arg(2));
        else if (op == "s_mul_i32" || op == "v_mul_lo_u32") put(arg(1) * arg(2));
        else if (op == "v_add_lshl_u32") put((arg(1) + arg(2)) << arg(3));
        else if (op == "v_lshlrev_b32") put(arg(2) << arg(1));
        else if (op == "v_mov_b32") put(arg(1));
        else if (op == "v_cmp_lt_u32") put(arg(1) < arg(2));
        else if (op == "v_cndmask_b32") put(arg(arg(3) ? 2 : 1));
        else if (op == "v_accvgpr_read_b32") {
            const auto& source = std::get<std::string>(args.at(1));
            REQUIRE(source.starts_with("acc"));
            put(bits(test.accumulators.at(std::stoul(source.substr(3)) - 11)));
        } else if (op == "v_pk_mul_f32" || op == "v_pk_add_f32") {
            const auto high = style->modifier ? std::get<codegen::reference_packed_high_select>(*style->modifier).lanes
                                              : std::array{true, true, true};
            for (unsigned i = 0; i < 2; ++i) {
                const float a = farg(1, i && high[0]), b = farg(2, i && high[1]);
                reg(operand(0), i) = bits(op == "v_pk_mul_f32" ? a * b : a + b);
            }
        } else if (op == "v_mul_f32") put(bits(farg(1) * farg(2)));
        else if (op == "v_fmac_f32") put(bits(std::fma(farg(1), farg(2), farg(0))));
        else if (op == "v_add_f32") put(bits(farg(1) + farg(2)));
        else if (op == "v_max_f32") put(bits(std::fmax(farg(1), farg(2))));
        else if (op == "ds_read_b32" || op == "ds_read_b64" || op == "ds_read_b128") {
            const auto width = op == "ds_read_b128" ? 4u : op == "ds_read_b64" ? 2u : 1u;
            const auto addr = arg(1) + style->memory_offset.value().bytes;
            REQUIRE(operand(0).width == width);
            for (unsigned i = 0; i < width; ++i) reg(operand(0), i) = bits(lds.at(addr + 4 * i));
        } else if (op == "ds_write_b32" || op == "ds_write_b128") {
            const auto width = op == "ds_write_b128" ? 4u : 1u;
            const auto addr = arg(0) + style->memory_offset.value().bytes;
            REQUIRE(operand(1).width == width);
            auto& staged = result.staged.emplace_back(addr, std::vector<float>{}).second;
            for (unsigned i = 0; i < width; ++i) {
                staged.push_back(farg(1, i));
                lds[addr + 4 * i] = staged.back();
            }
        } else if (op == "buffer_load_dword" || op == "buffer_load_dwordx4") {
            const auto width = op == "buffer_load_dwordx4" ? 4u : 1u;
            const auto desc = operand(2);
            REQUIRE((operand(0).width == width && desc.bank == codegen::operand_bank::scalar && desc.first == 8 && desc.width == 4));
            const auto offset = arg(1) + arg(3) + style->memory_offset.value().bytes;
            REQUIRE(style->memory_offset->offen);
            result.c_loads.emplace_back(offset, width);
            for (unsigned i = 0; i < width; ++i) reg(operand(0), i) = bits(offset == c_oob ? 0 : old_c.at(offset + 4 * i));
        } else if (op == "buffer_store_dword" || op == "buffer_store_dwordx2") {
            const auto width = op == "buffer_store_dwordx2" ? 2u : 1u;
            const auto desc = operand(2);
            REQUIRE((operand(0).width == width && desc.bank == codegen::operand_bank::scalar && desc.first == 20 && desc.width == 4));
            const auto offset = arg(1) + arg(3) + style->memory_offset.value().bytes;
            REQUIRE(style->memory_offset->offen);
            result.d_offsets.push_back(offset);
            if (offset == d_oob) continue;
            auto& stored = result.d_stores.emplace_back(offset, std::vector<float>{}).second;
            for (unsigned i = 0; i < width; ++i) stored.push_back(farg(0, i));
        } else if (op != "s_waitcnt" && op != "s_barrier" && op != "s_nop") FAIL("Unexpected operation: " << op);
    }
    REQUIRE((!optimized && result.exit == end));
    return result;
}

} // namespace

TEST_CASE("K1 output stages four values and writes remapped pairs on a full tile", "[isolated-unit][k1-output]") {
    const auto output = emit();
    lane_input test;
    std::vector<float> staged{-1, 0, 13, 22}; // acc * alpha * scale + bias
    std::vector<std::pair<std::uint32_t, unsigned>> expected_c;
    bool optimized = false;
    SECTION("Positive zero beta skips C at the final whole tile") {
        test.beta = 0.0f;
    }
    SECTION("Active beta reads four adjacent C elements and adds beta times C") {
        test.beta = 0.5f;
        expected_c = {{376, 4}};
        staged = {2, 4, 18, 28};
    }
    SECTION("Negative zero beta follows the active route without changing the values") {
        test.beta = -0.0f;
        expected_c = {{376, 4}};
    }
    SECTION("The optimized path consumes prescaled accumulators and applies ReLU") {
        optimized = true;
        test.accumulators = {1, 2, 3, 4};
        test.activation = 5;
        staged[0] = 0;
    }
    SECTION("An unknown activation selector falls through to the unactivated values") {
        test.activation = 99;
    }

    const auto effects = run_lane(output, test, optimized);
    REQUIRE(effects.c_loads == expected_c);
    REQUIRE(effects.staged == std::vector<memory_value>{{416, staged}});
    REQUIRE(effects.d_stores == std::vector<memory_value>{{580, {31, 32}}, {1892, {81, 82}}});
}

TEST_CASE("K1 output clips the last partial tile in both dimensions", "[isolated-unit][k1-output][edges]") {
    const auto output = emit();
    SECTION("An M remainder uses scalar staging and clips both C and D at their exact bounds") {
        const auto effects = run_lane(output, {.extents = {19, 17}, .mn = {16, 16}, .remap_mn = {18, 16},
                                               .c_row = 0, .remap_local_n = 0, .c_offset = 64, .beta = 0.5f});
        REQUIRE(effects.c_loads == decltype(effects.c_loads){{64, 1}, {68, 1}, {72, 1}, {c_oob, 1}});
        REQUIRE(effects.staged == std::vector<memory_value>{{416, {2}}, {420, {4}}, {424, {18}}, {428, {22}}});
        REQUIRE(effects.d_offsets == std::vector<std::uint32_t>{72, d_oob, d_oob, d_oob});
        REQUIRE(effects.d_stores == std::vector<memory_value>{{72, {31}}});
    }
    SECTION("An N remainder keeps vector staging but clips rows at and beyond the end") {
        const auto effects = run_lane(output, {.extents = {32, 19}, .mn = {20, 19}, .remap_mn = {22, 18},
                                               .c_row = 111, .remap_local_n = 2, .beta = 0.5f});
        REQUIRE(effects.c_loads == decltype(effects.c_loads){{c_oob, 4}});
        REQUIRE(effects.staged == std::vector<memory_value>{{416, {-1, 0, 13, 22}}});
        REQUIRE(effects.d_offsets == std::vector<std::uint32_t>{416, 420, d_oob, d_oob});
        REQUIRE(effects.d_stores == std::vector<memory_value>{{416, {31}}, {420, {32}}});
    }
    SECTION("A scalar edge with zero beta still stages all values without loading C") {
        const auto effects = run_lane(output, {.extents = {19, 17}, .mn = {16, 16}, .remap_mn = {18, 16},
                                               .c_row = 0, .remap_local_n = 0});
        REQUIRE(effects.c_loads.empty());
        REQUIRE(effects.staged == std::vector<memory_value>{{416, {-1}}, {420, {0}}, {424, {13}}, {428, {22}}});
        REQUIRE(effects.d_stores == std::vector<memory_value>{{72, {31}}});
    }
    SECTION("An interior tile keeps paired stores even when the matrix has remainders") {
        const auto effects = run_lane(output, {.extents = {19, 17}, .group = {0, 0}, .mn = {4, 2}, .remap_mn = {6, 3}});
        REQUIRE(effects.c_loads.empty());
        REQUIRE(effects.d_stores == std::vector<memory_value>{{516, {31, 32}}, {1828, {81, 82}}});
    }
}

TEST_CASE("K1 output rejects invalid register bindings", "[isolated-unit][k1-output][validation]") {
    SECTION("The symbolic value range cannot address the fourth result") {
        auto bad = inputs;
        bad.values.range = vector_register(64, 3);
        REQUIRE_THROWS_AS((void)emit(bad), std::out_of_range);
    }
    SECTION("The activation temporary cannot alias an epilogue value") {
        auto bad = bindings;
        bad.activation_tmp = vector_register(64);
        REQUIRE_THROWS_AS((void)emit(inputs, bad), std::invalid_argument);
    }
}
