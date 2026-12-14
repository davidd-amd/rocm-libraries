// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-composition.hpp"
#include "reduction-indices-test.hpp"
#include "reduction-writer.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace app=tensilelite::app;
namespace codegen=tensilelite::codegen;

codegen::reduction_detail::half_load_bindings scalar_half_load_bindings(unsigned width) {
    using codegen::make_scalar_register_operand;
    using codegen::make_vector_register_operand;
    using codegen::register_count;
    using codegen::register_index;
    return {
        {"staging", make_vector_register_operand(register_index{40}, register_count{width})},
        {"lane_offset", make_vector_register_operand(register_index{11})},
        {"descriptor", make_scalar_register_operand(register_index{28}, register_count{4})},
        {"scalar_offsets", make_scalar_register_operand(register_index{54}, register_count{width - 1})},
    };
}

struct scalar_reduction_fixture {
    static constexpr codegen::register_operand scalar(unsigned first, unsigned width=1) {
        return codegen::make_scalar_register_operand(codegen::register_index{first}, codegen::register_count{width});
    }
    static constexpr codegen::register_operand vector(unsigned first, unsigned width=1) {
        return codegen::make_vector_register_operand(codegen::register_index{first}, codegen::register_count{width});
    }

    std::array<codegen::batch_read_registers, 2> reads{{
        {{"SrdA", scalar(28, 4)}, {"LimitA", scalar(36, 2)}, {"OffsetsA", vector(11)},
            {"ScalarOffsetsA", scalar(54, 3)}, vector(8), vector(9)},
        {{"SrdB", scalar(32, 4)}, {"LimitB", scalar(38, 2)}, {"OffsetsB", vector(12)},
            {"ScalarOffsetsB", scalar(57, 3)}, vector(13), vector(14)}
    }};
    std::array<codegen::register_name, 2> write{{{"WriteA", vector(5)}, {"WriteB", vector(6)}}};
    std::array<codegen::register_name, 2> read{{{"ReadA", vector(3)}, {"ReadB", vector(4)}}};
    std::array<codegen::register_name, 2> staging{{{"StagingA", vector(40, 4)}, {"StagingB", vector(44, 4)}}};
    std::array<codegen::reduction_operand_pairs, 2> mfma{{
        {{"AX0", vector(60, 2)}, {"BX0", vector(62, 2)}, {"BHighX0", vector(64, 2)}},
        {{"AX1", vector(66, 2)}, {"BX1", vector(68, 2)}, {"BHighX1", vector(70, 2)}}
    }};
    codegen::register_name count{"Steps", scalar(16)};

    codegen::reduction_tail_bindings tail() const {
        return {reads, read, write, count, {"InitialSteps", scalar(15)}, {"K", scalar(22)}, {"Serial", vector(7)},
            vector(40, 4), vector(48, 4), vector(52, 4), scalar(8), scalar(10, 2), scalar(12),
            vector(17), vector(18), vector(20, 2), {0, 4}};
    }

    codegen::reduction_prefetch_registers prefetch() const {
        return {reads, write, read, staging, {mfma[0].a, mfma[1].a}, {mfma[0].b, mfma[1].b},
            {mfma[0].b_high, mfma[1].b_high}, count, scalar(46, 2), scalar(48)};
    }

    codegen::reduction_main_loop_registers loop() const {
        return {reads, write, read, staging, mfma, count, {"Split", scalar(17)}, {"Alpha", scalar(18)}, {"Beta", scalar(19)},
            {"M", scalar(20)}, {"N", scalar(21)}, {"K", scalar(22)}, {"TilesX", scalar(23)}, {"TilesY", scalar(24)},
            {"MappedX", scalar(25)}, {"MappedY", scalar(26)}, scalar(45), scalar(46, 2)};
    }
};

std::vector<const codegen::assembly_instruction*> instructions(const codegen::kernel_assembly& assembly) {
    std::vector<const codegen::assembly_instruction*> result;
    for (const auto& section:assembly.sections)
        if (const auto* instructions=std::get_if<codegen::reference_instructions>(&section))
            for (const auto& node:instructions->sequence.nodes())
                if (const auto* instruction=std::get_if<codegen::assembly_instruction>(&node))
                    result.push_back(instruction);
    return result;
}

unsigned first_prefetch_loads(const codegen::kernel_assembly& assembly, unsigned full_steps, std::span<const unsigned> order) {
    bool zero=false;
    unsigned loads=0;
    for (const auto* instruction:instructions(assembly)) {
        const auto& op=instruction->opcode;
        const auto& args=instruction->operands;
        if (op=="s_cmp_eq_u32") {
            const auto counter=std::get<codegen::register_operand>(args.at(0));
            REQUIRE((counter.bank==codegen::operand_bank::scalar && counter.first==12));
            zero=full_steps==std::get<std::int64_t>(args.at(1));
        } else if (op=="s_cbranch_scc1") {
            REQUIRE(std::get<std::string>(args.at(0))=="label_ShadowInitStart");
            if (zero) return loads;
        } else if (op=="buffer_load_short_d16" || op=="buffer_load_short_d16_hi") {
            const auto dst=std::get<codegen::register_operand>(args.at(0));
            REQUIRE(loads<order.size());
            REQUIRE(dst.bank==codegen::operand_bank::vector);
            REQUIRE(dst.first==order[loads]);
            REQUIRE((loads%2==1)==(op=="buffer_load_short_d16_hi"));
            ++loads;
        } else {
            REQUIRE(op=="s_setprio");
        }
    }
    return loads;
}

void check_tail(const codegen::kernel_assembly& guard, const codegen::kernel_assembly& tail) {
    const auto prefix=instructions(guard);
    REQUIRE(prefix.size()==3);
    REQUIRE(prefix[0]->opcode=="s_cmp_eq_u32");
    REQUIRE(std::get<codegen::register_operand>(prefix[0]->operands.at(0)).first==12);
    REQUIRE(std::get<std::int64_t>(prefix[0]->operands.at(1))==0);
    REQUIRE(prefix[1]->opcode=="s_mov_b32");
    REQUIRE(std::get<codegen::register_operand>(prefix[1]->operands.at(0)).first==13);
    REQUIRE(std::get<std::int64_t>(prefix[1]->operands.at(1))==0);
    REQUIRE(prefix[2]->opcode=="s_cbranch_scc1");
    REQUIRE(std::get<std::string>(prefix[2]->operands.at(0))=="label_SkipTailLoopL");

    // One MFMA consumes a 16-wide K step. A split-local partial K of 9
    // takes this path just once and then exits with a negative remainder.
    const auto body=instructions(tail);
    const auto step=std::find_if(body.begin(), body.end(), [](const auto* insn) {
        return (insn->opcode=="s_sub_u32" || insn->opcode=="s_sub_i32") &&
            insn->operands.size()==3 &&
            std::get_if<codegen::register_operand>(&insn->operands[0]) &&
            std::get<codegen::register_operand>(insn->operands[0]).first==12;
    });
    REQUIRE(step!=body.end());
    REQUIRE(std::get<std::int64_t>((*step)->operands.at(2))==16);
    REQUIRE(std::any_of(body.begin(), step, [](const auto* insn) { return insn->opcode=="v_lshlrev_b64"; }));
    REQUIRE(std::any_of(body.begin(), step, [](const auto* insn) { return insn->opcode=="v_mfma_f32_16x16x16_f16"; }));
}

void check_alternate_reduction() {
    auto config=app::ordinary_gfx950;
    config.tile[1]=16;
    config.workgroup.x=16;
    config.wave_group[1]=1;
    config.lds_bytes=7424;
    const auto geometry=app::resolve_k0_reduction_geometry(config);
    auto regs=app::k0_entry_registers;
    regs.serial.range=geometry.serial();
    const auto entry=codegen::emit_kernel_entry(app::k0_entry_inputs, regs);
    const auto route=app::k0_ordinary_routed_arguments(entry.bindings, codegen::argument_form::pointer_array);
    auto input=app::k0_batch_inputs(entry.bindings, app::k0_source_profile::product);
    input.macro_tile_y.value=16;
    input.scalar_offset_steps=geometry.scalar_steps;
    const auto bindings=app::resolve_k0_batch_registers(geometry);
    const auto batch=codegen::emit_batch_addresses(route, input, bindings);
    const auto reduction=app::emit_k0_reduction(
        entry.bindings, route, batch, app::allocate_k0_reduction_accumulators(),
        app::k0_loop_counter, app::k0_original_loop_counter, config);

    constexpr std::array expected_staging{18u, 22u, 19u, 23u, 20u, 24u, 21u, 25u, 26u, 28u, 27u, 29u};
    REQUIRE(first_prefetch_loads(reduction.spans[2], 0, expected_staging)==0);
    for (const auto k:{32u, 41u, 73u}) {
        CAPTURE(k);
        REQUIRE(first_prefetch_loads(reduction.spans[2], k/32, expected_staging)==12);
    }

    for (unsigned span:{5u, 6u}) {
        CAPTURE(span);
        const auto schedule=instructions(reduction.spans[span]);
        unsigned writes=0;
        for (unsigned i=0;i<schedule.size();++i) {
            const auto op=schedule[i]->opcode;
            if (!op.starts_with("ds_write_b16")) continue;
            CAPTURE(i, writes);
            REQUIRE(i>0);
            const auto& preceding=*schedule.at(i-1);
            REQUIRE(preceding.opcode=="s_waitcnt");
            const auto wait=span==5 ? 11 : 11-writes;
            REQUIRE(std::get<std::string>(preceding.operands.at(0))=="vmcnt("+std::to_string(wait)+")");
            REQUIRE(std::get<codegen::register_operand>(schedule[i]->operands.at(1)).first==expected_staging.at(writes));
            ++writes;
        }
        REQUIRE(writes==12);
        const auto rendered=codegen::render_reference_assembly(reduction.spans[span]);
        REQUIRE(rendered.find("lgkmcnt(15)")!=std::string::npos);
    }
    check_tail(reduction.spans[8], reduction.spans[9]);
    const auto tail=instructions(reduction.spans[9]);
    constexpr std::array tail_staging{6u, 10u, 7u, 11u, 8u, 12u, 9u, 13u, 14u, 16u, 15u, 17u};
    unsigned tail_loads=0;
    for (const auto* item:tail) {
        if (item->opcode.starts_with("buffer_load_short_d16")) {
            REQUIRE(std::get<codegen::register_operand>(item->operands.at(0)).first==tail_staging.at(tail_loads));
            ++tail_loads;
        }
    }
    REQUIRE(tail_loads==12);
}

} // namespace

SCENARIO("Scalar reduction loads use the supplied staging and address registers", "[isolated-unit][reduction][half-load]") {
    GIVEN("Register bindings for a scalar prefetch of four elements") {
        using codegen::make_scalar_register_operand;
        using codegen::make_vector_register_operand;
        using codegen::register_count;
        using codegen::register_index;

        // Use fixture register numbers so the recipe must honor the supplied allocation.
        constexpr register_index staging_start_vgpr{40};
        constexpr register_count staging_vgpr_count{4};
        constexpr register_index lane_offset_vgpr{11};
        constexpr register_index descriptor_start_sgpr{28};
        constexpr register_count buffer_descriptor_sgpr_count{4};
        constexpr register_index scalar_offsets_start_sgpr{54};
        // Element zero uses an immediate offset; each remaining element has a scalar offset register.
        constexpr register_count scalar_offset_sgpr_count{static_cast<unsigned>(staging_vgpr_count)-1};

        const codegen::reduction_detail::half_load_bindings bindings{
            {"staging", make_vector_register_operand(staging_start_vgpr, staging_vgpr_count)},
            {"lane_offset", make_vector_register_operand(lane_offset_vgpr)},
            {"descriptor", make_scalar_register_operand(descriptor_start_sgpr, buffer_descriptor_sgpr_count)},
            {"scalar_offsets", make_scalar_register_operand(scalar_offsets_start_sgpr, scalar_offset_sgpr_count)},
        };
        enum buffer_load_operand_slot : unsigned {
            destination_slot, lane_offset_slot, descriptor_slot, scalar_offset_slot, buffer_load_operand_count,
        };
        const auto check_register=[](const codegen::instruction_operand& operand, codegen::register_operand expected) {
            const auto* actual=std::get_if<codegen::register_operand>(&operand);
            REQUIRE(actual!=nullptr);
            CHECK(actual->bank==expected.bank);
            CHECK(actual->first==expected.first);
            CHECK(actual->width==expected.width);
        };
        const auto check_buffer_address=[&](const auto& load) {
            const auto& operands=load.instruction.operands;
            REQUIRE(operands.size()==buffer_load_operand_count);
            check_register(operands[lane_offset_slot], bindings.lane_offset.range);
            check_register(operands[descriptor_slot], bindings.descriptor.range);
            REQUIRE(load.style.memory_offset.has_value());
            CHECK(load.style.memory_offset->offen);
            CHECK(load.style.memory_offset->bytes==0);
        };

        WHEN("The first element is loaded") {
            constexpr unsigned first_element_index=0;
            const auto load=codegen::reduction_detail::make_half_load(bindings, first_element_index);
            THEN("The low half load writes the first staging register and uses an immediate zero scalar offset") {
                CHECK(load.instruction.opcode=="buffer_load_short_d16");
                check_buffer_address(load);
                check_register(load.instruction.operands[destination_slot],
                    make_vector_register_operand(staging_start_vgpr));
                const auto* offset=std::get_if<std::int64_t>(&load.instruction.operands[scalar_offset_slot]);
                REQUIRE(offset!=nullptr);
                CHECK(*offset==0);
            }
        }

        WHEN("The second element is loaded") {
            constexpr unsigned second_element_index=1;
            const auto load=codegen::reduction_detail::make_half_load(bindings, second_element_index);
            THEN("The high half load writes the start of the upper staging pair and uses the first scalar offset register") {
                constexpr unsigned upper_staging_pair_start_slot=2;
                constexpr register_index upper_staging_vgpr{
                    static_cast<unsigned>(staging_start_vgpr)+upper_staging_pair_start_slot};
                const auto expected_destination=make_vector_register_operand(upper_staging_vgpr);
                CHECK(load.instruction.opcode=="buffer_load_short_d16_hi");
                check_buffer_address(load);
                check_register(load.instruction.operands[destination_slot], expected_destination);
                check_register(load.instruction.operands[scalar_offset_slot],
                    make_scalar_register_operand(scalar_offsets_start_sgpr));
            }
        }
    }
}

TEST_CASE("Scalar half loads select the expected staging and offset at both supported widths",
          "[reduction][half-load][isolated-unit]") {
    using Catch::Generators::table;
    const auto& [width, element, opcode, staging, offset] =
        GENERATE(table<unsigned, unsigned, const char*, unsigned, unsigned>({
            {4, 2, "buffer_load_short_d16", 41, 55},
            {4, 3, "buffer_load_short_d16_hi", 43, 56},
            {8, 1, "buffer_load_short_d16_hi", 44, 54},
            {8, 2, "buffer_load_short_d16", 41, 55},
            {8, 7, "buffer_load_short_d16_hi", 47, 60},
        }));
    CAPTURE(width, element);

    const auto load = codegen::reduction_detail::make_half_load(scalar_half_load_bindings(width), element);
    CHECK(load.instruction.opcode == opcode);
    const auto& operands = load.instruction.operands;
    REQUIRE(operands.size() == 4);
    const auto* destination = std::get_if<codegen::register_operand>(&operands.front());
    const auto* scalar_offset = std::get_if<codegen::register_operand>(&operands.back());
    REQUIRE(destination != nullptr);
    REQUIRE(scalar_offset != nullptr);
    CHECK(destination->bank == codegen::operand_bank::vector);
    CHECK(destination->first == staging);
    CHECK(destination->width == 1);
    CHECK(scalar_offset->bank == codegen::operand_bank::scalar);
    CHECK(scalar_offset->first == offset);
    CHECK(scalar_offset->width == 1);
}

TEST_CASE("Scalar half loads reject the first element outside their bindings",
          "[reduction][half-load][isolated-unit]") {
    const auto width = GENERATE(4u, 8u);
    CAPTURE(width);
    REQUIRE_THROWS_MATCHES(
        codegen::reduction_detail::make_half_load(scalar_half_load_bindings(width), width),
        std::out_of_range, Catch::Matchers::Message("register component"));
}

TEST_CASE("Prefetch validation rejects offsets with the wrong register bank or width",
          "[reduction][isolated-unit]") {
    using codegen::make_scalar_register_operand;
    using codegen::make_vector_register_operand;
    using codegen::register_count;
    using codegen::register_index;
    const auto bindings = scalar_half_load_bindings(4);
    const auto tile = make_vector_register_operand(register_index{7});
    const auto unroll = make_vector_register_operand(register_index{8});
    codegen::batch_read_registers reads{
        bindings.descriptor, {"limit", make_scalar_register_operand(register_index{32}, register_count{2})},
        bindings.lane_offset, bindings.scalar_offsets, tile, unroll};

    SECTION("A scalar prefetch needs three or seven scalar offset registers") {
        const auto offset = GENERATE(
            make_vector_register_operand(register_index{54}, register_count{3}),
            make_scalar_register_operand(register_index{54}, register_count{5}));
        reads.scalar_offsets.range = offset;
        REQUIRE_THROWS_MATCHES(codegen::reduction_detail::global_read_count(reads),
            std::invalid_argument, Catch::Matchers::Message("invalid scalar prefetch offsets"));
    }

    SECTION("A vector prefetch needs one or two lane offset vector registers") {
        const auto offset = GENERATE(
            make_scalar_register_operand(register_index{11}),
            make_vector_register_operand(register_index{11}, register_count{3}));
        reads.vector_coordinates = codegen::batch_vector_read_coordinates{tile, unroll};
        reads.lane_offset.range = offset;
        REQUIRE_THROWS_MATCHES(codegen::reduction_detail::global_read_count(reads),
            std::invalid_argument, Catch::Matchers::Message("invalid vector prefetch offsets"));
    }
}

TEST_CASE("Reduction indices honor caller registers and cover every LDS lane", "[isolated-unit][reduction][lds]") {
    tensilelite::test::check_reduction_indices();
}

TEST_CASE("Asymmetric LDS tiles derive distinct A and B offsets", "[isolated-unit][reduction][lds]") {
    tensilelite::test::check_asymmetric_reduction_indices();
}

TEST_CASE("Vector LDS writes map adjacent waves onto separate column spans", "[isolated-unit][reduction][lds]") {
    using namespace codegen;
    const auto regs=app::k0_reduction_index_registers();
    reduction_index_inputs input{};
    input.serial=app::k0_entry_registers.serial;
    input.wave_size=64;
    // Wave A writes two groups of eight columns; wave B writes one group of
    // 32 columns. Within a wave the vector widths are four and eight halves.
    input.layouts[0].write_columns=8;
    input.layouts[0].wave_write_repeats=2;
    input.layouts[0].global_read_width=4;
    input.layouts[1].write_columns=2;
    input.layouts[1].wave_write_repeats=1;
    input.layouts[1].global_read_width=8;
    index_detail::writer tiled;
    index_detail::write_assignment(tiled, input, regs, 0);
    index_detail::write_assignment(tiled, input, regs, 1);

    unsigned lane=0, a_column=0, a_k=0, b_column=0, b_k=0;
    SECTION("First lane of the first wave") {}
    SECTION("Last lane of the first wave") {
        lane=63; a_column=7; a_k=28; b_column=8; b_k=31;
    }
    SECTION("First lane of the next wave") {
        lane=64; a_column=16; b_k=32;
    }
    SECTION("Second lane of the next wave advances by one vector") {
        lane=65; a_column=16; a_k=4; b_column=8; b_k=32;
    }

    tensilelite::test::index_check::lane_machine model;
    model.reg(input.serial.range)=lane;
    model.execute(tiled.assembly);
    REQUIRE(model.reg(regs.lane_tile[0])==a_column);
    REQUIRE(model.reg(regs.lane_unroll[0])==a_k);
    REQUIRE(model.reg(regs.lane_tile[1])==b_column);
    REQUIRE(model.reg(regs.lane_unroll[1])==b_k);
    REQUIRE(model.reg(regs.unroll_copy[0])==a_k);
    REQUIRE(model.reg(regs.unroll_copy[1])==b_k);
}

TEST_CASE("LDS index emission rejects dimensions and strides outside its domain", "[isolated-unit][reduction][lds]") {
    using namespace codegen;
    using Catch::Matchers::Message;
    kernel_entry_bindings entry{};
    entry.serial=app::k0_entry_registers.serial;
    entry.inline_payload=app::k0_entry_registers.payload;
    auto input=app::k0_reduction_index_inputs(entry);
    const auto regs=app::k0_reduction_index_registers();
    const auto emit=[&] { return emit_reduction_indices(input, regs, false); };
    SECTION("Tile counts require both free dimensions") {
        input.free_sizes.range=input.free_sizes.range.part(0);
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("LDS index free dimensions"));
    }
    SECTION("A macro tile cannot exceed the 32 bit coordinate space") {
        input.macro_tile[0].value=std::int64_t{1}<<32;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("LDS index macro tile dimension"));
    }
    SECTION("An MFMA tile cannot be wider than its wave") {
        input.mfma_n=input.wave_size*2;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("LDS index geometry"));
    }
    SECTION("A half write address must start on a two byte boundary") {
        ++input.layouts[1].base_bytes;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("LDS index tensor layout"));
    }
}

TEST_CASE("Vector prefetch stores exactly the register slice loaded for each LDS write",
    "[isolated-unit][reduction][prefetch]") {
    using namespace codegen;
    const auto staging=register_name{"staging", make_vector_register_operand(register_index{40}, register_count{4})};
    const auto descriptor=register_name{"descriptor", make_scalar_register_operand(register_index{28}, register_count{4})};
    const auto lane=register_name{"lane_offset", make_vector_register_operand(register_index{11}, register_count{2})};
    const auto address=register_name{"write_address", make_vector_register_operand(register_index{2})};
    const batch_vector_read_coordinates coordinates{
        make_vector_register_operand(register_index{6}, register_count{2}), make_vector_register_operand(register_index{8})};
    auto reads=batch_read_registers{descriptor, {}, lane, {}, coordinates.tile.part(0), coordinates.unroll, coordinates};
    constexpr unsigned row_pitch_bytes=128;
    unsigned slot=0, width=4;
    std::string_view load_name, store_name;
    SECTION("One read moves all four staging dwords") {
        reads.lane_offset.range=lane.range.part(0);
        reads.vector_coordinates->tile=coordinates.tile.part(0);
        load_name="buffer_load_dwordx4";
        store_name="ds_write_b128";
    }
    SECTION("The second of two reads moves only the upper staging pair") {
        slot=1;
        width=2;
        load_name="buffer_load_dwordx2";
        store_name="ds_write_b64";
    }
    reduction_detail::writer writer;
    reduction_detail::input_load(writer, reads, staging, slot);
    reduction_detail::input_lds_write(writer, address, staging, 0, slot, row_pitch_bytes, 0, reads);
    const auto emitted=instructions(writer.assembly);
    REQUIRE(emitted.size()==2);
    REQUIRE(emitted[0]->opcode==load_name);
    REQUIRE(emitted[1]->opcode==store_name);
    const auto loaded=std::get<register_operand>(emitted[0]->operands[0]);
    REQUIRE(loaded.first==(slot==0 ? 40 : 42));
    REQUIRE(loaded.width==width);
    REQUIRE(std::get<register_operand>(emitted[0]->operands[1]).first==(slot==0 ? 11 : 12));
    REQUIRE(std::get<register_operand>(emitted[0]->operands[2]).first==28);
    REQUIRE(std::get<register_operand>(emitted[1]->operands[0]).first==2);
    const auto stored=std::get<register_operand>(emitted[1]->operands[1]);
    REQUIRE(stored.first==loaded.first);
    REQUIRE(stored.width==loaded.width);
    const auto& writes=std::get<reference_instructions>(writer.assembly.sections.back());
    REQUIRE(writes.styles.back().memory_offset.value().bytes==(slot==0 ? 0u : row_pitch_bytes));
}

TEST_CASE("LDS synchronization inserts a barrier only when more than one wave shares data",
    "[isolated-unit][reduction][prefetch]") {
    codegen::reduction_detail::writer writer;
    SECTION("One wave has no inter-wave barrier") {
        codegen::reduction_detail::lds_sync(writer, "after local writes", 64);
        REQUIRE(instructions(writer.assembly).empty());
    }
    SECTION("Two waves wait at the same LDS barrier") {
        codegen::reduction_detail::lds_sync(writer, "after local writes", 128);
        const auto emitted=instructions(writer.assembly);
        REQUIRE(emitted.size()==1);
        REQUIRE(emitted.front()->opcode=="s_barrier");
    }
}

TEST_CASE("Reduction main and drain use the selected FP16 MFMA spelling",
    "[isolated-unit][reduction][mfma][cdna-emission]") {
    using namespace codegen;
    constexpr reduction_main_loop_labels labels{"begin", "end", "prefetch_one", "split_three", "optimized_end", "no_load_end"};
    auto regs = scalar_reduction_fixture{}.loop();
    regs.fp16_mfma_spelling = mfma_operand_suffix::joined_f16;
    const auto loop = emit_reduction_main_loop(regs, labels, {8, 4});
    const auto matches = [](const assembly_instruction* instruction) {
        return instruction->opcode == "v_mfma_f32_16x16x16f16"
            && std::get<std::string>(instruction->operands.front()) == "acc[8:11]";
    };

    SECTION("Both stages in the prefetched loop use the selected instruction name") {
        const auto body = instructions(loop.main);
        CHECK(std::ranges::count_if(body, matches) == 2);
    }
    SECTION("The ordinary no-load path and the optimized drain both use the selected name") {
        const auto body = instructions(loop.ordinary_no_load);
        CHECK(std::ranges::count_if(body, matches) == 4);
    }
}

TEST_CASE("Reduction loop priority is raised for LDS writes only when requested", "[isolated-unit][reduction]") {
    using namespace codegen;
    constexpr reduction_main_loop_labels labels{"begin", "end", "prefetch_one", "split_three", "optimized_end", "no_load_end"};
    auto regs=scalar_reduction_fixture{}.loop();
    regs.emit_priority=GENERATE(true, false);
    CAPTURE(regs.emit_priority);
    const auto loop=emit_reduction_main_loop(regs, labels, {0, 4});
    const auto body=instructions(loop.main);
    std::vector<std::int64_t> levels;
    for (const auto* op:body)
        if (op->opcode=="s_setprio")
            levels.push_back(std::get<std::int64_t>(op->operands.at(0)));
    if (regs.emit_priority) {
        REQUIRE_FALSE(body.empty());
        CHECK(body.front()->opcode=="s_setprio"); // Before the first shared memory write.
        CHECK(levels==std::vector<std::int64_t>{3, 0, 0});
    } else {
        CHECK(levels.empty());
    }
}

TEST_CASE("Reduction prefetch requires a scalar loop count and a four-register accumulator group",
    "[isolated-unit][reduction][prefetch]") {
    using namespace codegen;
    using Catch::Matchers::Message;
    const scalar_reduction_fixture fixture;
    constexpr reduction_prefetch_labels labels{"shadow", "last", "skip_long", "skip_second", "second_end",
        "loop_open", "one_step", "loop_end", "loop_begin"};
    const reduction_prefetch_layout layout{{544, 576}, {32, 1024}, 64, 0x2000};
    constexpr auto last_group=prototype_register_bound-4;

    SECTION("The last complete accumulator group is cleared before use") {
        const auto prefetch=emit_reduction_prefetch(fixture.prefetch(), labels, layout, {last_group, 4});
        const auto body=instructions(prefetch.staging);
        REQUIRE(body.size()>=4);
        REQUIRE(body.front()->opcode=="v_accvgpr_write");
        REQUIRE(std::get<std::string>(body.front()->operands[0])=="acc124");
        REQUIRE(body[3]->opcode=="v_accvgpr_write");
        REQUIRE(std::get<std::string>(body[3]->operands[0])=="acc127");
        REQUIRE(std::get<std::int64_t>(body[3]->operands[1])==0);
    }
    SECTION("A group that crosses the accumulator file end is rejected") {
        REQUIRE_THROWS_MATCHES(emit_reduction_prefetch(fixture.prefetch(), labels, layout, {last_group+1, 4}),
            std::invalid_argument, Message("gfx950 prefetch accumulator range"));
    }
    SECTION("The loop count cannot be lane dependent") {
        const register_name count{"Steps", scalar_reduction_fixture::vector(16)};
        REQUIRE_THROWS_MATCHES(emit_initial_reduction_prefetch(fixture.reads, fixture.staging, count, labels.shadow_init, true),
            std::invalid_argument, Message("reduction register shape"));
    }
}

TEST_CASE("Reduction loop guards reject geometry that cannot use power-of-two masks",
    "[isolated-unit][reduction]") {
    using namespace codegen;
    const scalar_reduction_fixture fixture;
    constexpr reduction_main_loop_labels labels{"begin", "end", "prefetch_one", "split_three", "optimized_end", "no_load_end"};
    auto regs=fixture.loop();
    REQUIRE_NOTHROW(reduction_detail::validate_main_loop(regs, labels));
    SECTION("A non power of two reduction depth is rejected before emission") { regs.depth_u=24; }
    SECTION("A non power of two macro tile is rejected before emission") { regs.tile[1]=24; }
    REQUIRE_THROWS_MATCHES(emit_reduction_main_loop(regs, labels, {0, 4}), std::invalid_argument,
        Catch::Matchers::Message("reduction guards require power-of-two dimensions"));
}

TEST_CASE("Scalar tail emission rejects missing bindings and invalid register groups",
    "[isolated-unit][reduction][tail]") {
    using namespace codegen;
    using Catch::Matchers::Message;
    auto bindings=scalar_reduction_fixture{}.tail();
    const auto emit=[&] { return emit_reduction_tail(bindings); };
    REQUIRE_NOTHROW(reduction_tail_detail::validate(bindings));
    SECTION("A loop counter needs a symbolic binding in emitted instructions") {
        bindings.original_loop_counter.name={};
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("reduction requires named loop counters"));
    }
    SECTION("Resetting the original count must preserve the live loop count") {
        bindings.original_loop_counter.range=bindings.loop_counter.range;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("reduction loop counters overlap"));
    }
    SECTION("An LDS address needs a symbolic binding in emitted instructions") {
        bindings.local_write[0].name={};
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("reduction requires named LDS addresses and serial"));
    }
    SECTION("The accumulator group must be four aligned registers") {
        bindings.accumulator.first=1;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("reduction tail size or accumulator shape"));
    }
    SECTION("Scalar offsets need a symbolic binding in buffer loads") {
        bindings.reads[0].scalar_offsets.name={};
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("reduction requires named buffer load operands"));
    }
}

TEST_CASE("Canonical reduction guards the first prefetch and split tail", "[integration][reduction]") {
    const auto entry=codegen::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto route=app::k0_ordinary_routed_arguments(entry.bindings, codegen::argument_form::pointer_array);
    const auto batch=codegen::emit_batch_addresses(route, app::k0_batch_inputs(entry.bindings),
        app::resolve_k0_batch_registers());
    const auto reduction=app::emit_k0_reduction(entry.bindings, route, batch, app::allocate_k0_reduction_accumulators());
    REQUIRE((reduction.accumulators.first==0 && reduction.accumulators.width==4));
    REQUIRE((reduction.tiles_x.range.first==14 && reduction.tiles_y.range.first==15));
    constexpr std::array staging{18u, 20u, 19u, 21u, 22u, 24u, 23u, 25u};
    REQUIRE(first_prefetch_loads(reduction.spans[2], 0, staging)==0);
    REQUIRE(first_prefetch_loads(reduction.spans[2], 1, staging)==8);
    check_tail(reduction.spans[8], reduction.spans[9]);
}

TEST_CASE("Alternate reduction tiles use the expected prefetch and tail schedule", "[integration][reduction]") {
    check_alternate_reduction();
}

TEST_CASE("MFMA emission uses the supplied operand register pairs", "[isolated-unit][reduction][mfma]") {
    // Deliberately use disjoint, noncanonical A and B operand registers.
    const codegen::reduction_operand_pairs operands{{"packed_a", codegen::make_vector_register_operand(codegen::register_index{22}, codegen::register_count{2})},
        {"packed_b", codegen::make_vector_register_operand(codegen::register_index{34}, codegen::register_count{2})}, {"high_b", codegen::make_vector_register_operand(codegen::register_index{36}, codegen::register_count{2})}};
    codegen::reduction_detail::writer compute;
    codegen::reduction_detail::mfma(compute, operands, {4, 4});
    const auto text=codegen::render_reference_assembly(compute.assembly);
    REQUIRE(text.starts_with("v_mfma_f32_16x16x16_f16 acc[4:7], "
        "v[packed_b+0+0+0:packed_b+0+0+0+1], v[packed_a+0+0+0:packed_a+0+0+0+1], acc[4:7]"));
    REQUIRE_THROWS_MATCHES(codegen::reduction_detail::mfma(compute, operands, {125, 4}),
        std::invalid_argument, Catch::Matchers::Message("reduction MFMA accumulator range"));
}
