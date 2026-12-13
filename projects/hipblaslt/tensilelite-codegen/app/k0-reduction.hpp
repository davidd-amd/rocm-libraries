// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "ordinary-reduction.hpp"

namespace tensilelite::codegen::k0 {

struct ReductionPrograms : ordinary::ReductionPrograms {
    ReferenceProgram ordinary_lds, grouped_lds;
};

inline ReductionPrograms emit_reduction(const RoutedArguments& ordinary,const RoutedArguments& grouped,
    const KernelEntryBindings& entry,const BatchAddresses& bases,const ReductionTraversal& traversal,
    AccumulatorRange accumulators,const kernel::configuration& config=app::k0_configuration) {
    auto reduction=codegen::ordinary::emit_reduction(ordinary.fields,entry,bases,traversal,accumulators,
        config,codegen::ordinary::launch_bindings(config));
    auto ordinary_lds=emit_lds_setup(ordinary.fields,false,config);
    auto grouped_lds=emit_lds_setup(grouped.fields,true,config);
    return {std::move(reduction),std::move(ordinary_lds.instructions),std::move(grouped_lds.instructions)};
}

}
