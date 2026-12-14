// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "probe.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <sstream>

namespace codegen=tensilelite::codegen;

namespace {
std::string assembly(const codegen::instruction_sequence& sequence) {
    std::ostringstream text;
    text<<sequence;
    return text.str();
}

bool scalar_register(const codegen::instruction_operand& operand, unsigned first) {
    const auto* reg=std::get_if<codegen::register_operand>(&operand);
    return reg && reg->bank==codegen::operand_bank::scalar && reg->first==first && reg->width==1;
}

enum class decoded_form_check { valid, missing_write, wrong_read, clobbered, unknown_effect };

decoded_form_check check_decoded_form(std::span<const codegen::node> nodes) {
    std::size_t write=nodes.size(), read=nodes.size();
    for(std::size_t i=0;i<nodes.size();++i) {
        const auto* instruction=std::get_if<codegen::assembly_instruction>(&nodes[i]);
        if(!instruction) continue;
        const auto& operands=instruction->operands;
        if(instruction->opcode=="s_lshr_b32" && operands.size()==3
           && scalar_register(operands[0], 84) && scalar_register(operands[1], 52)
           && std::get<std::int64_t>(operands[2])==30)
            write=i;
        if(instruction->opcode=="s_cbranch_scc0" && operands.size()==1
           && std::get<std::string>(operands[0])=="batch_strided") {
            if(i==0) return decoded_form_check::wrong_read;
            const auto* compare=std::get_if<codegen::assembly_instruction>(&nodes[i-1]);
            if(!compare || compare->opcode!="s_cmp_eq_u32" || compare->operands.size()!=2
               || !scalar_register(compare->operands[0], 84)
               || std::get<std::int64_t>(compare->operands[1])!=3)
                return decoded_form_check::wrong_read;
            read=i-1;
            break;
        }
    }
    if(write==nodes.size()) return decoded_form_check::missing_write;
    if(read==nodes.size()) return decoded_form_check::wrong_read;

    constexpr std::array<std::string_view, 9> write_first{
        "s_lshr_b32", "s_and_b32", "s_addc_u32", "s_mov_b32", "s_mov_b64",
        "s_lshl_b32", "s_or_b32", "s_sub_u32", "s_sub_i32"};
    constexpr std::array<std::string_view, 7> no_scalar_write{
        "s_cmp_eq_u32", "s_cmp_lg_u32", "s_cmp_ge_u32", "s_cmp_ge_i32",
        "s_cbranch_scc0", "s_cbranch_scc1", "s_cbranch_vccz"};
    for(std::size_t i=write+1;i<read;++i) {
        const auto* instruction=std::get_if<codegen::assembly_instruction>(&nodes[i]);
        if(!instruction) continue;
        if(instruction->opcode=="v_cmp_eq_f32") {
            if(instruction->operands.empty()) return decoded_form_check::unknown_effect;
            const auto* condition=std::get_if<std::string>(&instruction->operands.front());
            if(!condition || (*condition!="vcc" && *condition!="vcc_lo"))
                return decoded_form_check::unknown_effect;
            continue;
        }
        if(std::find(no_scalar_write.begin(), no_scalar_write.end(), instruction->opcode)
           !=no_scalar_write.end())
            continue;
        if(std::find(write_first.begin(), write_first.end(), instruction->opcode)==write_first.end()
           || instruction->operands.empty())
            return decoded_form_check::unknown_effect;
        const auto* dest=std::get_if<codegen::register_operand>(&instruction->operands.front());
        if(!dest || dest->bank!=codegen::operand_bank::scalar) return decoded_form_check::unknown_effect;
        if(dest->first<=84 && 84-dest->first<dest->width) return decoded_form_check::clobbered;
    }
    return decoded_form_check::valid;
}

}

TEST_CASE("Batched probe guards decode the argument form and restrict the split count", "[isolated-unit]") {
    using codegen::make_scalar_register_operand;
    using codegen::register_index;
    using codegen::register_count;
    using codegen::wavefront_size;
    constexpr auto roles=codegen::batched_probe_registers{make_scalar_register_operand(register_index{84}), make_scalar_register_operand(register_index{85})};
    static_assert((codegen::validate_guard_scalar(roles.decoded_argument_form), true));
    static_assert((codegen::validate_guard_scalar(roles.split_count_scratch), true));

    const auto guard=codegen::emit_batched_argument_guard(make_scalar_register_operand(register_index{10}), make_scalar_register_operand(register_index{11}), roles, "allowed", "stop");
    REQUIRE(guard.decoded_argument_form.first==84);
    REQUIRE(assembly(guard.instructions)==
           "  s_lshr_b32 s84, s10, 30\n  s_cmp_eq_u32 s84, 0\n  s_cbranch_scc1 allowed\n"
           "  s_cmp_eq_u32 s84, 3\n  s_cbranch_scc0 stop\nallowed:\n"
           "  s_and_b32 s85, s11, 4095\n  s_cmp_eq_u32 s85, 1\n  s_cbranch_scc0 stop\n");
    REQUIRE_THROWS_AS(codegen::emit_batched_argument_guard(make_scalar_register_operand(register_index{10}), make_scalar_register_operand(register_index{11}), {make_scalar_register_operand(register_index{84}), make_scalar_register_operand(register_index{84})}, "go", "end"), std::invalid_argument);
    REQUIRE_THROWS_AS(codegen::emit_batched_argument_guard(make_scalar_register_operand(register_index{10}), make_scalar_register_operand(register_index{84}), roles, "go", "end"), std::invalid_argument);
    REQUIRE_THROWS_AS(codegen::emit_batched_argument_guard(make_scalar_register_operand(register_index{10}), make_scalar_register_operand(register_index{11}), {make_scalar_register_operand(register_index{84}, register_count{2}), make_scalar_register_operand(register_index{85})}, "go", "end"), std::invalid_argument);

}

TEST_CASE("Alpha guards use the condition register for the requested wavefront", "[isolated-unit]") {
    using codegen::make_scalar_register_operand;
    using codegen::register_index;
    using codegen::register_count;
    using codegen::wavefront_size;
    REQUIRE(assembly(codegen::emit_alpha_zero_guard(make_scalar_register_operand(register_index{12}), make_scalar_register_operand(register_index{13}), "keep_k", wavefront_size::wave64))==
           "  v_cmp_eq_f32 vcc, s12, 0.0\n  s_cbranch_vccz keep_k\n  s_mov_b32 s13, 0\nkeep_k:\n");
    REQUIRE(assembly(codegen::emit_alpha_zero_guard(make_scalar_register_operand(register_index{12}), make_scalar_register_operand(register_index{13}), "keep_k", wavefront_size::wave32))==
           "  v_cmp_eq_f32 vcc_lo, s12, 0.0\n  s_cbranch_vccz keep_k\n  s_mov_b32 s13, 0\nkeep_k:\n");
    REQUIRE_THROWS_AS(codegen::emit_alpha_zero_guard(codegen::make_vector_register_operand(codegen::register_index{12}), make_scalar_register_operand(register_index{13}), "end", wavefront_size::wave64), std::invalid_argument);
    REQUIRE_THROWS_AS(codegen::emit_alpha_zero_guard(make_scalar_register_operand(register_index{12}), make_scalar_register_operand(register_index{128}), "end", wavefront_size::wave64), std::invalid_argument);
    REQUIRE_THROWS_AS(codegen::emit_alpha_zero_guard(make_scalar_register_operand(register_index{12}), make_scalar_register_operand(register_index{13}), "end", static_cast<wavefront_size>(16)), std::invalid_argument);

}

TEST_CASE("Compute probe pins include the guard registers only in batched mode", "[isolated-unit][probe]") {
    using enum codegen::probe_register_role;
    const auto plain = codegen::reference_probe_register_pins(codegen::compute_probe_mode::compute);
    const auto batched = codegen::reference_probe_register_pins(codegen::compute_probe_mode::batched);
    REQUIRE(batched.size() == plain.size()+2);
    CHECK(plain.back().role == accumulators);
    CHECK(batched[plain.size()].role == decoded_argument_form);
    CHECK(batched[plain.size()].first == 80);
    CHECK(batched.back().role == split_count_scratch);
    CHECK(batched.back().first == 81);
    CHECK(std::equal(plain.begin(), plain.end(), batched.begin(), [](auto a, auto b) {
        return a.role == b.role && a.first == b.first;
    }));
    REQUIRE_THROWS_MATCHES(codegen::reference_probe_register_pins(static_cast<codegen::compute_probe_mode>(-1)),
        std::invalid_argument, Catch::Matchers::Message("invalid compute probe mode"));
}

TEST_CASE("Compute probe rejects an invalid launch binding before composing a kernel", "[integration][probe]") {
    using enum codegen::probe_register_role;
    constexpr auto compute = codegen::compute_probe_mode::compute;
    constexpr auto batched = codegen::compute_probe_mode::batched;
    constexpr auto s = codegen::make_scalar_register_operand;
    auto mode = compute;
    auto wave = codegen::wavefront_size::wave64;
    std::vector<codegen::probe_register_pin> pins;
    std::optional<codegen::batched_probe_registers> guards;
    // Only the role list is relevant here. The rejection precedes argument loads.
    std::array<codegen::probe_argument_slot, static_cast<unsigned>(kernarg)> args{};
    for (unsigned i = 0; i < args.size(); ++i) args[i].role = static_cast<codegen::probe_register_role>(i);
    std::span<const codegen::probe_argument_slot> arguments{args};
    const char* diagnostic = nullptr;

    SECTION("Wave32 cannot execute the wave64 probe") {
        wave = codegen::wavefront_size::wave32;
        diagnostic = "complete compute probe requires wave64";
    }
    SECTION("The ordinary probe does not own optional guard roles") {
        pins = {{decoded_argument_form, 80}};
        diagnostic = "unknown probe register pin";
    }
    SECTION("A pin may be supplied only once") {
        pins = {{size_m, 20}, {size_m, 20}};
        diagnostic = "duplicate or incompatible probe register pin: size_m";
    }
    SECTION("A pin cannot move an ABI register") {
        pins = {{kernarg, 2}};
        diagnostic = "duplicate or incompatible probe register pin: kernarg";
    }
    SECTION("Additional guard registers respect both ends of the reserved range") {
        const auto invalid = GENERATE(79u, 102u);
        mode = batched;
        guards = codegen::batched_probe_registers{
            s(codegen::register_index{invalid}, codegen::register_count{1}),
            s(codegen::register_index{80}, codegen::register_count{1})};
        diagnostic = "batched probe guard requires an unreserved gfx950 scalar register";
    }
    SECTION("The guard pin interval includes both endpoint registers") {
        mode = batched;
        guards = codegen::batched_probe_registers{
            s(codegen::register_index{80}, codegen::register_count{1}),
            s(codegen::register_index{101}, codegen::register_count{1})};
        arguments = {};
        diagnostic = "compute probe requires one slot for each argument role";
    }
    SECTION("Each argument needs one slot") {
        arguments = arguments.first(args.size()-1);
        diagnostic = "compute probe requires one slot for each argument role";
    }
    SECTION("The same argument cannot be loaded twice") {
        args.back().role = args.front().role;
        diagnostic = "invalid or repeated probe argument role";
    }
    SECTION("A non-argument role cannot be assigned a slot") {
        args.back().role = kernarg;
        diagnostic = "invalid or repeated probe argument role";
    }

    REQUIRE_THROWS_MATCHES((void)codegen::build_compute_probe(mode, arguments, pins, wave, guards),
        std::invalid_argument, Catch::Matchers::Message(diagnostic));
}

TEST_CASE("Batched probes reject overlapping bindings and preserve the decoded form until its use", "[integration]") {
    using codegen::make_scalar_register_operand;
    using codegen::register_index;
    using codegen::register_count;
    using codegen::wavefront_size;
    constexpr auto roles=codegen::batched_probe_registers{make_scalar_register_operand(register_index{84}), make_scalar_register_operand(register_index{85})};
    constexpr auto slots=tensilelite::app::k0_compute_probe_argument_slots;
    constexpr auto batched=codegen::compute_probe_mode::batched;
    const auto build_batched=[&](codegen::batched_probe_registers pins) {
        return codegen::build_compute_probe(
            batched, slots, codegen::reference_probe_register_pins(batched), wavefront_size::wave64, pins);
    };
    REQUIRE_THROWS_AS(build_batched({make_scalar_register_operand(register_index{79}), make_scalar_register_operand(register_index{85})}), std::invalid_argument);
    REQUIRE_THROWS_AS(build_batched({make_scalar_register_operand(register_index{84}), make_scalar_register_operand(register_index{52})}), std::invalid_argument);
    REQUIRE_THROWS_AS(build_batched({make_scalar_register_operand(register_index{84}), make_scalar_register_operand(register_index{102})}), std::invalid_argument);
    REQUIRE(build_batched({make_scalar_register_operand(register_index{100}), make_scalar_register_operand(register_index{101})}).usage.scalar==102);
    auto repeated_role=slots;
    repeated_role.front().role=repeated_role.back().role;
    REQUIRE_THROWS_AS(codegen::build_compute_probe(
            batched, repeated_role, codegen::reference_probe_register_pins(batched), wavefront_size::wave64, roles), std::invalid_argument);
    const auto probe=build_batched(roles);
    const auto& nodes=probe.body.nodes();
    REQUIRE(check_decoded_form(nodes)==decoded_form_check::valid);
    REQUIRE(probe.symbol=="native_mfma_batched_probe_not_k0");
    REQUIRE(probe.usage.scalar==86);

    auto wrong_read=nodes;
    const auto read=std::find_if(wrong_read.begin(), wrong_read.end(), [](const auto& node) {
        const auto* instruction=std::get_if<codegen::assembly_instruction>(&node);
        return instruction && instruction->opcode=="s_cbranch_scc0"
               && std::get<std::string>(instruction->operands.front())=="batch_strided";
    });
    REQUIRE(read!=wrong_read.end());
    REQUIRE(read!=wrong_read.begin());
    const auto read_index=std::distance(wrong_read.begin(), read)-1;
    std::get<codegen::assembly_instruction>(wrong_read[read_index]).operands.front()=make_scalar_register_operand(register_index{80});
    REQUIRE(check_decoded_form(wrong_read)==decoded_form_check::wrong_read);

    auto clobbered=nodes;
    clobbered.insert(clobbered.begin()+read_index, codegen::assembly_instruction{"s_mov_b32", {make_scalar_register_operand(register_index{84}), std::int64_t(0)}});
    REQUIRE(check_decoded_form(clobbered)==decoded_form_check::clobbered);
    clobbered[read_index]=codegen::assembly_instruction{"s_mov_b64", {make_scalar_register_operand(register_index{83}, register_count{2}), std::int64_t(0)}};
    REQUIRE(check_decoded_form(clobbered)==decoded_form_check::clobbered);
    clobbered[read_index]=codegen::assembly_instruction{"unclassified", {}};
    REQUIRE(check_decoded_form(clobbered)==decoded_form_check::unknown_effect);

}

TEST_CASE("Ordinary probe loads use the supplied launch slots", "[integration]") {
    using codegen::wavefront_size;
    constexpr auto swapped_loads=[] {
        auto fields=tensilelite::app::k0_launch_fields;
        std::swap(fields[4], fields[5]);
        const auto layout=codegen::make_packed_launch_argument_layout(fields);
        return tensilelite::app::select_k0_compute_probe_argument_slots(layout);
    }();
    static_assert(swapped_loads[0].slot.offset==20 && swapped_loads[1].slot.offset==16);
    constexpr auto compute=codegen::compute_probe_mode::compute;
    const auto ordinary=codegen::build_compute_probe(
        compute, swapped_loads, codegen::reference_probe_register_pins(compute), wavefront_size::wave64);
    REQUIRE(std::string_view(assembly(ordinary.body)).starts_with(
        "  s_load_dword s20, s[0:1], 20\n  s_load_dword s21, s[0:1], 16\n"));
}
