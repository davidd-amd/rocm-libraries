// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "compute.hpp"
#include <catch2/catch_test_macros.hpp>
#include <set>
using namespace tensilelite::codegen;

TEST_CASE("Compute emission rejects overlapping register ranges") {
    mfma_tile tile{s(68),s(20),s(21),s(22),s(24,2),s(26,2),s(28),s(29),s(69)};
    compute_registers roles{v(0),v(1),v(2),v(3),v(4),v(7),v(8,2),v(10,2),v(18,4),v(14,2),v(16,2),s(70,2),s(72,2),s(74),0};
    REQUIRE_NOTHROW(validate_compute(tile,roles));
    auto bad=roles; bad.address_scratch=v(2,2);
    REQUIRE_THROWS_AS(validate_compute(tile,bad), std::invalid_argument);
    bad=roles; bad.exec_inner=s(20,2);
    REQUIRE_THROWS_AS(validate_compute(tile,bad), std::invalid_argument);
    const auto program=reduction(tile,roles,"test");
    REQUIRE(!program.nodes().empty());
}

TEST_CASE("Instruction sequences reject self append") {
    instruction_sequence sequence;
    sequence.emit("s_endpgm");
    REQUIRE_THROWS_AS(sequence.append(sequence), std::invalid_argument);
}

TEST_CASE("MFMA output lanes cover each active element once") {
    for(unsigned m:{1,15,16,17,31,32}) for(unsigned n:{1,15,16,17,31,32}) {
        CAPTURE(m, n);
        std::set<std::pair<unsigned,unsigned>> outputs;
        for(unsigned tid=0;tid<256;++tid) for(unsigned accumulator=0;accumulator<4;++accumulator) {
            const auto wave=tid/64,lane=tid%64;
            const auto row=(wave%2)*16+lane%16;
            const auto column=(wave/2)*16+(lane/16)*4+accumulator;
            if(row<m && column<n) REQUIRE(outputs.insert({row,column}).second);
        }
        REQUIRE(outputs.size()==m*n);
    }
}

TEST_CASE("MFMA reduction lanes cover each active input once") {
    for(unsigned k:{0,1,3,4,15,16,17,31,32,33,63,64,65}) {
        CAPTURE(k);
        std::set<std::pair<unsigned,unsigned>> a;
        for(unsigned step=0;step<k;step+=16) for(unsigned lane=0;lane<64;++lane)
            for(unsigned component=0;component<4;++component) {
                const auto row=lane%16;
                const auto reduction=step+(lane/16)*4+component;
                if(reduction<k) REQUIRE(a.insert({row,reduction}).second);
            }
        REQUIRE(a.size()==16*k);
    }
}
