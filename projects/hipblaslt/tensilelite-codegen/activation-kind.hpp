// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

namespace tensilelite::codegen {

enum class Activation : unsigned { None=0,Gelu=3,Relu=5,Sigmoid=6,Silu=11,Clamp=13 };

}
