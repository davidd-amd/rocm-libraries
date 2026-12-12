// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../output-batch-addresses.hpp"

namespace tensilelite::codegen {

inline constexpr auto gfx950_gemm_output_batch_names=OutputBatchNames{
    {"sgprAddressC","sgprSrdC","sgprStrideC1J","sgprStrideCK","sgprGSULog2BpeC"},
    {"sgprAddressD","sgprSrdD","sgprStrideD1J","sgprStrideDK","sgprGSULog2BpeD"},
    "sgprArgType","sgprGSU","sgprWorkGroup1","sgprWorkGroup2","sgprKernArgAddress",
    "MT1","BufferOOB","Srd127_96"};

}
