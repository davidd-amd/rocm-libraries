// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "epilogue.hpp"
#include <iostream>
int main() {
    using tensilelite::codegen::activation_dispatch;
    using tensilelite::codegen::s;
    using tensilelite::codegen::v;
    std::cout<<activation_dispatch(s(60),v(24),v(25),s(61),s(62),"test");
}
