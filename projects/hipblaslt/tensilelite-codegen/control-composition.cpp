// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation-implementation.hpp"

#include "app/control-configuration.hpp"
#include "app/control-launch.hpp"
#include "app/control-pre-main.hpp"
#include "app/control-reduction.hpp"
#include "app/k0-output.hpp"

namespace tensilelite::codegen {

KernelDescriptor write_control_kernel(std::ostream& out,const kernel::configuration& config) {
    static const auto symbol=control::kernel_symbol(app::k0_16x16_configuration);
    auto launch=control::write_launch_prefix(out,config);
    const auto split=k0::emit_split_partition(std::move(launch.split),std::move(launch.tile),launch.entry,
        launch.ordinary.fields,control::read_scratch,config.depth_u,control::split_count_scratch);
    const auto pre_main=control::write_pre_main(out,launch.entry,launch.ordinary,split,launch.aliases,config);
    const auto& fields=launch.ordinary.fields;
    constexpr auto accumulators=control::reduction_accumulators;
    const auto serial=control::entry_registers.serial;
    auto& aliases=launch.aliases;
    const auto render=[&](const ReferenceProgram& program) { render_reference_program(out,program,aliases); };

    control::write_main_reduction(out,aliases);
    const auto optimized=k0::emit_output_setup(accumulators,pre_main.descriptors,split.tile,fields,launch.entry,
        OutputSetupRoute::OptimizedNoLoad,config,serial);
    const auto epilogue_aliases=output_epilogue_aliases(optimized.epilogue);
    aliases.insert(aliases.end(),epilogue_aliases.begin(),epilogue_aliases.end());
    render(optimized.arguments);
    render(optimized.store.instructions);
    render(optimized.scale_and_bias);
    render(k0::emit_optimized_output(optimized,split.tile,fields,config.macro_tile));

    control::write_reduction_tail(out,aliases);
    const auto output=k0::emit_output(accumulators,pre_main.descriptors,split.tile,fields,launch.entry,config,serial);
    render(output.setup.arguments);
    render(output.setup.store.instructions);
    render(k0::emit_workspace_stores(split,fields,pre_main.workspace,accumulators,output.setup.store,config.macro_tile));
    render(output.setup.scale_and_bias);
    render(output.ordinary.beta_zero);
    render(output.ordinary.beta_active);
    render(k0::end_kernel_reference());
    return control::reference_declarations(symbol,config).kernel;
}

}
