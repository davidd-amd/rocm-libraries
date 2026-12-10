// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT
#include <cstdio>
#include <cstdlib>

#define TL_GUARD(name) \
    extern "C" void __wrap_##name() \
    { \
        std::fputs("TL-22 unexpected HIP call: " #name "\n", stderr); \
        std::abort(); \
    }

#include "hip-guard-symbols.inc"
