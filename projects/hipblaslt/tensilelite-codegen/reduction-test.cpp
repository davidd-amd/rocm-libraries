// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reduction.hpp"
#include "reduction-indices-test.hpp"
#include "reduction-writer.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

namespace {

namespace app=tensilelite::app;
namespace codegen=tensilelite::codegen;

std::vector<const codegen::assembly_instruction*> instructions(const codegen::kernel_assembly& assembly) {
    std::vector<const codegen::assembly_instruction*> result;
    for (const auto& section:assembly.sections)
        if (const auto* instructions=std::get_if<codegen::reference_instructions>(&section))
            for (const auto& node:instructions->sequence.nodes())
                if (const auto* instruction=std::get_if<codegen::assembly_instruction>(&node))
                    result.push_back(instruction);
    return result;
}

unsigned first_prefetch_loads(const codegen::kernel_assembly& assembly,unsigned full_steps,std::span<const unsigned> order) {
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

void check_tail(const codegen::kernel_assembly& guard,const codegen::kernel_assembly& tail) {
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
    const auto step=std::find_if(body.begin(),body.end(),[](const auto* insn) {
        return (insn->opcode=="s_sub_u32" || insn->opcode=="s_sub_i32") &&
            insn->operands.size()==3 &&
            std::get_if<codegen::register_operand>(&insn->operands[0]) &&
            std::get<codegen::register_operand>(insn->operands[0]).first==12;
    });
    REQUIRE(step!=body.end());
    REQUIRE(std::get<std::int64_t>((*step)->operands.at(2))==16);
    REQUIRE(std::any_of(body.begin(),step,[](const auto* insn) { return insn->opcode=="v_lshlrev_b64"; }));
    REQUIRE(std::any_of(body.begin(),step,[](const auto* insn) { return insn->opcode=="v_mfma_f32_16x16x16_f16"; }));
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
    const auto entry=codegen::emit_kernel_entry(app::k0_entry_inputs,regs);
    const auto route=app::k0_ordinary_routed_arguments(entry.bindings,codegen::argument_form::pointer_array);
    auto input=app::k0_batch_inputs(entry.bindings,app::k0_source_profile::product);
    input.macro_tile_y.value=16;
    input.scalar_offset_steps=geometry.scalar_steps;
    const auto bindings=app::resolve_k0_batch_registers(geometry);
    const auto batch=codegen::emit_batch_addresses(route,input,bindings);
    const auto reduction=app::emit_k0_reduction(
        entry.bindings,route,batch,app::allocate_k0_reduction_accumulators(),
        app::k0_loop_counter,app::k0_original_loop_counter,config);

    constexpr std::array expected_staging{18u,22u,19u,23u,20u,24u,21u,25u,26u,28u,27u,29u};
    REQUIRE(first_prefetch_loads(reduction.spans[2],0,expected_staging)==0);
    for (const auto k:{32u,41u,73u}) {
        CAPTURE(k);
        REQUIRE(first_prefetch_loads(reduction.spans[2],k/32,expected_staging)==12);
    }

    for (unsigned span:{5u,6u}) {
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
    check_tail(reduction.spans[8],reduction.spans[9]);
    const auto tail=instructions(reduction.spans[9]);
    constexpr std::array tail_staging{6u,10u,7u,11u,8u,12u,9u,13u,14u,16u,15u,17u};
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

SCENARIO("Scalar reduction loads use the supplied staging and address registers", "[reduction][half-load]") {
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
            {"staging",make_vector_register_operand(staging_start_vgpr,staging_vgpr_count)},
            {"lane_offset",make_vector_register_operand(lane_offset_vgpr)},
            {"descriptor",make_scalar_register_operand(descriptor_start_sgpr,buffer_descriptor_sgpr_count)},
            {"scalar_offsets",make_scalar_register_operand(scalar_offsets_start_sgpr,scalar_offset_sgpr_count)},
        };
        enum buffer_load_operand_slot : unsigned {
            destination_slot, lane_offset_slot, descriptor_slot, scalar_offset_slot, buffer_load_operand_count,
        };
        const auto check_register=[](const codegen::instruction_operand& operand,codegen::register_operand expected) {
            const auto* actual=std::get_if<codegen::register_operand>(&operand);
            REQUIRE(actual!=nullptr);
            CHECK(actual->bank==expected.bank);
            CHECK(actual->first==expected.first);
            CHECK(actual->width==expected.width);
        };
        const auto check_buffer_address=[&](const auto& load) {
            const auto& operands=load.instruction.operands;
            REQUIRE(operands.size()==buffer_load_operand_count);
            check_register(operands[lane_offset_slot],bindings.lane_offset.range);
            check_register(operands[descriptor_slot],bindings.descriptor.range);
            REQUIRE(load.style.memory_offset.has_value());
            CHECK(load.style.memory_offset->offen);
            CHECK(load.style.memory_offset->bytes==0);
        };

        WHEN("The first element is loaded") {
            constexpr unsigned first_element_index=0;
            const auto load=codegen::reduction_detail::make_half_load(bindings,first_element_index);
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
            const auto load=codegen::reduction_detail::make_half_load(bindings,second_element_index);
            THEN("The high half load writes the start of the upper staging pair and uses the first scalar offset register") {
                constexpr unsigned upper_staging_pair_start_slot=2;
                constexpr register_index upper_staging_vgpr{
                    static_cast<unsigned>(staging_start_vgpr)+upper_staging_pair_start_slot};
                const auto expected_destination=make_vector_register_operand(upper_staging_vgpr);
                CHECK(load.instruction.opcode=="buffer_load_short_d16_hi");
                check_buffer_address(load);
                check_register(load.instruction.operands[destination_slot],expected_destination);
                check_register(load.instruction.operands[scalar_offset_slot],
                    make_scalar_register_operand(scalar_offsets_start_sgpr));
            }
        }
    }
}

TEST_CASE("Reduction indices honor caller registers and cover every LDS lane", "[reduction][lds]") {
    tensilelite::test::check_reduction_indices();
}

TEST_CASE("Asymmetric LDS tiles derive distinct A and B offsets", "[reduction][lds]") {
    tensilelite::test::check_asymmetric_reduction_indices();
}

TEST_CASE("Canonical reduction guards the first prefetch and split tail", "[reduction]") {
    const auto entry=codegen::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto route=app::k0_ordinary_routed_arguments(entry.bindings,codegen::argument_form::pointer_array);
    const auto batch=codegen::emit_batch_addresses(route,app::k0_batch_inputs(entry.bindings),
        app::resolve_k0_batch_registers());
    const auto reduction=app::emit_k0_reduction(entry.bindings,route,batch,app::allocate_k0_reduction_accumulators());
    REQUIRE((reduction.accumulators.first==0 && reduction.accumulators.width==4));
    REQUIRE((reduction.tiles_x.range.first==14 && reduction.tiles_y.range.first==15));
    constexpr std::array staging{18u,20u,19u,21u,22u,24u,23u,25u};
    REQUIRE(first_prefetch_loads(reduction.spans[2],0,staging)==0);
    REQUIRE(first_prefetch_loads(reduction.spans[2],1,staging)==8);
    check_tail(reduction.spans[8],reduction.spans[9]);
}

TEST_CASE("Alternate reduction tiles use the expected prefetch and tail schedule", "[reduction]") {
    check_alternate_reduction();
}

TEST_CASE("MFMA emission uses the supplied operand register pairs", "[reduction][mfma]") {
    // Deliberately use disjoint, noncanonical A and B operand registers.
    const codegen::reduction_operand_pairs operands{{"packed_a",codegen::make_vector_register_operand(codegen::register_index{22},codegen::register_count{2})},
        {"packed_b",codegen::make_vector_register_operand(codegen::register_index{34},codegen::register_count{2})},{"high_b",codegen::make_vector_register_operand(codegen::register_index{36},codegen::register_count{2})}};
    codegen::reduction_detail::writer compute;
    codegen::reduction_detail::mfma(compute,operands,{4,4});
    const auto text=codegen::render_reference_assembly(compute.assembly);
    REQUIRE(text.starts_with("v_mfma_f32_16x16x16_f16 acc[4:7], "
        "v[packed_b+0+0+0:packed_b+0+0+0+1], v[packed_a+0+0+0:packed_a+0+0+0+1], acc[4:7]"));
}
