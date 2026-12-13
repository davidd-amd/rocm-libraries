// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "compute.hpp"
#include <catch2/catch_test_macros.hpp>
#include <set>
using namespace tensilelite::codegen;

TEST_CASE("Compute emission rejects overlapping register ranges") {
    mfma_tile tile{make_scalar_register_operand(register_index{68}),make_scalar_register_operand(register_index{20}),make_scalar_register_operand(register_index{21}),make_scalar_register_operand(register_index{22}),make_scalar_register_operand(register_index{24},register_count{2}),make_scalar_register_operand(register_index{26},register_count{2}),make_scalar_register_operand(register_index{28}),make_scalar_register_operand(register_index{29}),make_scalar_register_operand(register_index{69})};
    compute_registers roles{make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{1}),make_vector_register_operand(register_index{2}),make_vector_register_operand(register_index{3}),make_vector_register_operand(register_index{4}),make_vector_register_operand(register_index{7}),make_vector_register_operand(register_index{8},register_count{2}),make_vector_register_operand(register_index{10},register_count{2}),make_vector_register_operand(register_index{18},register_count{4}),make_vector_register_operand(register_index{14},register_count{2}),make_vector_register_operand(register_index{16},register_count{2}),make_scalar_register_operand(register_index{70},register_count{2}),make_scalar_register_operand(register_index{72},register_count{2}),make_scalar_register_operand(register_index{74}),0};
    REQUIRE_NOTHROW(validate_compute(tile,roles));
    auto bad=roles; bad.address_scratch=make_vector_register_operand(register_index{2},register_count{2});
    REQUIRE_THROWS_AS(validate_compute(tile,bad), std::invalid_argument);
    bad=roles; bad.exec_inner=make_scalar_register_operand(register_index{20},register_count{2});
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
