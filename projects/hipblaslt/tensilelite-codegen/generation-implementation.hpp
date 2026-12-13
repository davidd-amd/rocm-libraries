// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "descriptor.hpp"
#include "generation.hpp"

namespace tensilelite::codegen {

KernelDescriptor write_k0_kernel(std::ostream& out,const kernel::configuration& config);
KernelDescriptor write_k1_kernel(std::ostream& out,const kernel::configuration& config);
KernelDescriptor write_control_kernel(std::ostream& out,const kernel::configuration& config);

}
