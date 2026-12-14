// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-entry.hpp"
#include "entry.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <optional>

namespace {

namespace c=tensilelite::codegen;

// Execute just the instructions in the entry fragments. A queued scalar
// memory result cannot be read until a wait publishes it.
struct entry_machine {
    static constexpr std::uint64_t address=0x1fffffff0;
    std::array<std::uint32_t, 26> memory;
    std::array<std::optional<std::uint32_t>, 128> regs{}, pending{};
    std::uint32_t serial=0, lds=0, priority=0;
    bool scc=false;

    std::uint32_t read(c::register_operand reg) const {
        REQUIRE(reg.bank==c::operand_bank::scalar);
        REQUIRE(reg.width==1);
        REQUIRE(!pending.at(reg.first));
        return regs.at(reg.first).value();
    }
    std::uint64_t read(const c::instruction_operand& operand) const {
        if (const auto* reg=std::get_if<c::register_operand>(&operand)) {
            if (reg->width==1) return read(*reg);
            REQUIRE(reg->width==2);
            return read(reg->part(0))|(std::uint64_t(read(reg->part(1)))<<32);
        }
        return std::get<std::int64_t>(operand);
    }
    void write(c::register_operand range, std::uint64_t value) {
        REQUIRE(range.bank==c::operand_bank::scalar);
        REQUIRE(range.width<=2);
        for (unsigned i=0;i<range.width;++i) {
            REQUIRE(!pending.at(range.first+i));
            regs.at(range.first+i)=static_cast<std::uint32_t>(value>>(i*32));
        }
    }
    void wait() {
        for (unsigned i=0;i<pending.size();++i) if (pending[i]) {
            regs[i]=pending[i];
            pending[i].reset();
        }
    }

    std::string execute(std::initializer_list<const c::kernel_assembly*> fragments) {
        std::vector<c::node> nodes;
        for (const auto* fragment:fragments) for (const auto& section:fragment->sections) {
            if (const auto* block=std::get_if<c::reference_instructions>(&section))
                nodes.insert(nodes.end(), block->sequence.nodes().begin(), block->sequence.nodes().end());
            if (const auto* label=std::get_if<c::reference_label>(&section)) nodes.emplace_back(c::assembly_label{std::string(label->name)});
        }
        for (std::size_t pc=0;pc<nodes.size();++pc) {
            const auto* inst=std::get_if<c::assembly_instruction>(&nodes[pc]);
            if (!inst) continue;
            const auto& op=inst->opcode;
            const auto& args=inst->operands;
            const auto value=[&](unsigned i) { return read(args.at(i)); };
            const auto dest=[&] { return std::get<c::register_operand>(args.at(0)); };
            const auto put=[&](std::uint64_t val) { write(dest(), val); };
            if (op=="s_branch" || (op=="s_cbranch_scc0" && !scc) || (op=="s_cbranch_scc1" && scc)) {
                const auto& name=std::get<std::string>(args[0]);
                const auto match=std::find_if(nodes.begin()+pc+1, nodes.end(), [&](const auto& node) {
                    const auto* label=std::get_if<c::assembly_label>(&node);
                    return label && label->name==name;
                });
                if (match==nodes.end()) return name;
                pc=match-nodes.begin();
            } else if (op.starts_with("s_load_dword")) {
                const auto addr=value(1)+value(2);
                REQUIRE(addr>=address);
                REQUIRE((addr-address)%4==0);
                for (unsigned i=0;i<dest().width;++i) {
                    REQUIRE(!pending.at(dest().first+i));
                    pending.at(dest().first+i)=memory.at((addr-address)/4+i);
                }
            } else if (op=="s_waitcnt") {
                REQUIRE(std::get<std::string>(args[0])=="lgkmcnt(0)");
                wait();
            } else if (op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=value(1)+value(2)+(op=="s_addc_u32" && scc);
                put(sum);
                scc=sum>>32;
            } else if (op=="s_and_b32") put(value(1)&value(2));
            else if (op=="s_lshr_b32") put(value(1)>>value(2));
            else if (op=="s_cmp_eq_u32") scc=value(0)==value(1);
            else if (op=="s_mov_b64") put(value(1));
            else if (op=="s_mov_b32") {
                if (const auto* target=std::get_if<std::string>(&args[0])) {
                    REQUIRE(*target=="m0");
                    lds=value(1);
                } else put(value(1));
            } else if (op=="s_setprio") priority=value(0);
            else if (op=="v_mov_b32") {
                REQUIRE(dest().bank==c::operand_bank::vector);
                REQUIRE(dest().first==51);
                REQUIRE(std::get<c::register_operand>(args[1]).first==0);
                serial=137; // Mock hardware's initial v0 value.
            } else if (op=="s_endpgm") return op;
            else REQUIRE((op=="s_nop" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1"));
        }
        return {};
    }
};

void check_paths(const c::kernel_entry& entry, const c::kernel_entry_inputs& in, const c::kernel_entry_registers& r) {
    constexpr std::uint64_t record_pointer=0xc0012345aa123456;
    const auto& bindings=entry.bindings;
    for (auto path:{c::entry_path::legacy, c::entry_path::preload})
        for (unsigned kind=0;kind<4;++kind) {
            CAPTURE(path, kind);
            const bool ordinary=kind==0 || kind==3;
            entry_machine m{};
            for (unsigned i=0;i<m.memory.size();++i) m.memory[i]=0x1000+i;
            m.memory[0]=(kind<<30)|513;
            m.memory[1]=0xcafe00b9;
            m.memory[2]=0x11223344;
            m.memory[3]=654;
            if (!ordinary) {
                m.memory[4]=record_pointer&0xffffffff;
                m.memory[5]=record_pointer>>32;
            }
            m.write(r.kernarg.range, m.address);
            for (unsigned i=0;i<3;++i) m.write(r.incoming_workgroups.part(i), 100+i);
            if (path==c::entry_path::preload) {
                for (unsigned i=0;i<in.preload.dwords;++i) m.write(r.incoming_preload.part(i), m.memory[i]);
                REQUIRE(m.execute({&entry.preload, &entry.common}).empty());
            } else {
                REQUIRE(m.execute({&entry.legacy, &entry.preload, &entry.common}).empty());
            }
            REQUIRE(m.read(c::instruction_operand{bindings.argument_base.range})==(ordinary ? m.address+16 : record_pointer));
            REQUIRE(m.read(bindings.gemm_count)==513);
            REQUIRE(m.read(bindings.decoded_type)==kind);
            REQUIRE(m.read(bindings.arg_type.range)==kind);
            REQUIRE(m.read(bindings.workgroup_count)==654);
            REQUIRE(m.read(bindings.wgm.range)==0x11223344);
            REQUIRE(m.read(bindings.stagger.range)==0xcafe);
            REQUIRE(m.read(bindings.gsu.range)==0xb9);
            REQUIRE(m.priority==3);
            REQUIRE(m.lds==0x4920);
            REQUIRE(m.serial==137);
            for (unsigned i=0;i<3;++i) REQUIRE(m.read(bindings.workgroups.range.part(i))==100+i);
            for (unsigned i=0;i<bindings.inline_payload.width;++i) {
                const auto slot=bindings.inline_payload.part(i).first;
                const bool queued=ordinary && path==c::entry_path::preload && i>=7;
                REQUIRE(m.pending[slot].has_value()==queued);
                REQUIRE(m.regs[slot].has_value()==(ordinary && !queued));
            }
            const auto expected=ordinary ? path==c::entry_path::preload ? c::entry_payload::pending : c::entry_payload::ready
                                         : c::entry_payload::absent;
            REQUIRE(bindings.inline_state(path, static_cast<c::argument_form>(kind))==expected);
            REQUIRE(m.execute({&entry.dispatch})==(ordinary ? "" : in.labels.grouped));
            if (ordinary) {
                m.wait();
                for (unsigned i=0;i<bindings.inline_payload.width;++i)
                    REQUIRE(m.read(bindings.inline_payload.part(i))==m.memory[i+4]);
            } else {
                m.write(r.grouped_n.range, 1);
                REQUIRE(m.execute({&entry.grouped_early_stop}).empty());
                m.write(r.grouped_n.range, 0);
                REQUIRE(m.execute({&entry.grouped_early_stop})=="s_endpgm");
            }
        }
}

} // namespace

TEST_CASE("Kernel entry preserves preload and legacy argument state for every route", "[isolated-unit]") {
    auto in=tensilelite::app::k0_entry_inputs;
    auto r=tensilelite::app::k0_entry_registers;
    static_assert(tensilelite::app::k0_entry_inputs.preload.user_sgprs()==13);
    in.lds_bytes=0x4920;
    r.gemm_count=c::make_scalar_register_operand(c::register_index{50});
    r.decoded_type=c::make_scalar_register_operand(c::register_index{51});
    r.packed_info=c::make_scalar_register_operand(c::register_index{52});
    r.workgroup_count=c::make_scalar_register_operand(c::register_index{53});
    r.payload=c::make_scalar_register_operand(c::register_index{60}, c::register_count{22});
    r.grouped_n.range=c::make_scalar_register_operand(c::register_index{61});
    r.serial.range=c::make_vector_register_operand(c::register_index{51});
    check_paths(c::emit_kernel_entry(in, r), in, r);

    r.packed_info=r.incoming_preload.part(1);
    REQUIRE_THROWS_AS((void)c::emit_kernel_entry(in, r), std::invalid_argument);
}

TEST_CASE("Kernel entry rejects bindings that do not match the preload ABI", "[isolated-unit][kernel-entry]") {
    using Catch::Matchers::Message;
    auto inputs=tensilelite::app::k0_entry_inputs;
    auto regs=tensilelite::app::k0_entry_registers;
    const auto emit=[&] { return c::emit_kernel_entry(inputs, regs); };
    SECTION("The launch header must contain consecutive dwords") {
        inputs.header[1].offset=8;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
            Message("kernel entry requires the four packed header dwords"));
    }
    SECTION("The first unsupported store priority is rejected") {
        inputs.store_priority=4;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument,
            Message("unsupported kernel entry preload configuration"));
    }
    SECTION("The incoming workgroup range must immediately follow the preload") {
        regs.incoming_workgroups=c::make_scalar_register_operand(c::register_index{14}, c::register_count{3});
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("kernel entry ABI register ranges"));
    }
    SECTION("The workgroup coordinates are delivered in scalar registers") {
        regs.workgroups.range=c::make_vector_register_operand(c::register_index{2}, c::register_count{3});
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("kernel entry scalar binding"));
    }
}

TEST_CASE("Inline loads publish packed values before the caller uses them", "[isolated-unit][kernel-entry]") {
    const auto kernarg=c::make_scalar_register_operand(c::register_index{0}, c::register_count{2});
    const auto extent=c::make_scalar_register_operand(c::register_index{4});
    const auto pointer=c::make_scalar_register_operand(c::register_index{6}, c::register_count{2});
    const auto one=c::make_scalar_register_operand(c::register_index{8});
    const std::array fields{
        c::argument_load{{{"extent", c::argument_type::u32}, 0}, extent},
        c::argument_load{{{"matrix", c::argument_type::f32_pointer}, 4}, pointer}
    };
    const c::kernel_assembly loads{{c::reference_instructions{c::inline_arguments(fields, kernarg, one), {}}}};
    tensilelite::test::instruction_machine m;
    m.memory={63, 0xbaadf00d, 0x01234567};
    m.write(kernarg, m.base);
    REQUIRE(m.execute(loads).empty());
    REQUIRE(m.read(extent)==63);
    REQUIRE(m.read(pointer)==0x01234567baadf00d);
    REQUIRE(m.read(one)==1);
    REQUIRE(m.read(kernarg)==m.base);
}

TEST_CASE("Entry preload leaves two user registers for the launch packet address",
          "[isolated-unit][kernel-entry]") {
    const auto [preloaded, first_workgroup] =
        GENERATE(Catch::Generators::table<unsigned, unsigned>({{0, 2}, {11, 13}, {14, 16}}));
    const c::entry_preload placement{.dwords=preloaded, .dword_offset=0,
        .hardware_entry_offset=0x100, .reference_padding_nops=64};
    CHECK(placement.user_sgprs()==first_workgroup);
}
