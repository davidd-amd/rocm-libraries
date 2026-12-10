// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "compute.hpp"
#include <iostream>
int main() {
    using tensilelite::codegen::ComputeRegisters;
    using tensilelite::codegen::MfmaTile;
    using tensilelite::codegen::reduction;
    using tensilelite::codegen::s;
    using tensilelite::codegen::tile_coordinates;
    using tensilelite::codegen::v;
    MfmaTile tile{s(68),s(20),s(21),s(22),s(24,2),s(26,2),s(28),s(29),s(69)};
    ComputeRegisters roles{v(0),v(1),v(2),v(3),v(4),v(7),v(8,2),v(10,2),v(18,4),v(14,2),v(16,2),s(70,2),s(72,2),s(74),0};
    std::cout<<tile_coordinates(roles,s(2),s(3))<<reduction(tile,roles,"gemm");
}
