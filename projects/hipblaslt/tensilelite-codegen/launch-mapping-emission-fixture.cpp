// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-descriptor.hpp"
#include "launch-mapping.hpp"
#include "reduction-indices.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;

void save(const std::filesystem::path& path, std::string_view contents) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << contents;
}

} // namespace

int main(int argc, char** argv) {
    if (argc!=2 && (argc!=3 || std::string_view(argv[1])!="--emit-launch-mapping-probe")) return 2;
    try {
        using c::make_scalar_register_operand;
        using c::register_index;
        using c::register_count;
        using c::make_vector_register_operand;
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto& e=entry.bindings;
        const auto lds_inputs=app::k0_reduction_index_inputs(e);
        const auto setup=c::emit_reduction_indices(lds_inputs, app::k0_reduction_index_registers(), false);
        const c::register_name x{"sgprWorkGroup0", e.workgroups.range.part(0)};
        const c::register_name y{"sgprWorkGroup1", e.workgroups.range.part(1)};
        const c::register_name batch{"sgprWorkGroup2", e.workgroups.range.part(2)};
        const c::grid_inputs grid{x, setup.tile_count_x, setup.tile_count_y, e.gsu};
        const c::grid_decode_registers regs{x, y, batch, make_scalar_register_operand(register_index{16}), make_vector_register_operand(register_index{12}, register_count{2})};
        auto xcc=c::emit_xcc_remap({x, e.wgm, e.workgroup_count, "label_skip_WGMXCC", "label_XCCG_nonzero"},
            {make_scalar_register_operand(register_index{52}), make_scalar_register_operand(register_index{53}), make_scalar_register_operand(register_index{49}), make_scalar_register_operand(register_index{50}), make_scalar_register_operand(register_index{51}), make_vector_register_operand(register_index{12}, register_count{4})});
        auto ordinary=c::emit_grid_decode(grid, make_scalar_register_operand(register_index{17}), regs, c::ordinary_grid_exit{"label_MultiGemmEnd"});
        auto grouped=c::emit_grid_decode(grid, make_scalar_register_operand(register_index{17}), regs, c::grouped_grid_exit{
            lds_inputs.free_sizes, "label_EarlyStop_if_wg_exceed", "label_NoEarlyStop_wgExceed"});
        // The complete kernel normalizes the split grid Y before WGM in TL-09.
        // This assembly fixture supplies the same register binding at that seam.
        auto mapped=c::emit_workgroup_mapping(grouped.x, {grouped.y}, grouped.batch,
            {e.wgm, setup.tile_count_x, setup.tile_count_y, "label_WGMPositive", "label_WGM"},
            {x, y, make_scalar_register_operand(register_index{16}), make_scalar_register_operand(register_index{17}), make_scalar_register_operand(register_index{18}), make_scalar_register_operand(register_index{19}), make_scalar_register_operand(register_index{20}), make_vector_register_operand(register_index{12}, register_count{4})});
        const std::array fragments{&xcc, &ordinary.instructions, &grouped.instructions, &mapped.instructions};
        if (argc==2) {
            const std::filesystem::path out=argv[1];
            if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
            for (std::size_t i=0;i<fragments.size();++i)
                save(out/(std::to_string(i+1)+".s"), c::render_reference_assembly(*fragments[i]));
            return 0;
        }

        c::kernel_assembly aliases;
        for (const auto& role:{x, y, batch, e.wgm, e.gsu, setup.tile_count_x, setup.tile_count_y, lds_inputs.free_sizes})
            aliases.sections.emplace_back(c::reference_alias{role.name, role.range});
        constexpr std::string_view symbol="launch_mapping_probe";
        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(aliases)
            << c::render_reference_assembly(xcc)
            << c::render_reference_assembly(ordinary.instructions)
            << c::render_reference_assembly(grouped.instructions)
            << "label_MultiGemmEnd:\n"
            << c::render_reference_assembly(mapped.instructions)
            << "s_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        save(argv[2], source.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
