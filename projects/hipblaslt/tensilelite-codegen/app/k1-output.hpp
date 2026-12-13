// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../k1-output.hpp"
#include "kernel-configurations.hpp"

namespace tensilelite::app {

inline constexpr auto k1_store_remap=[] {
    using namespace codegen;
    return store_remap{make_vector_register_operand(register_index{7}),make_vector_register_operand(register_index{8}),make_vector_register_operand(register_index{4}),make_vector_register_operand(register_index{5}),make_vector_register_operand(register_index{6}),8,20,
        {"sgprStrideD1J",make_scalar_register_operand(register_index{42})},{"sgprSrdD",make_scalar_register_operand(register_index{16},register_count{4})},{"sgprSizeI",make_scalar_register_operand(register_index{24})},{"sgprSizeJ",make_scalar_register_operand(register_index{25})},
        make_vector_register_operand(register_index{10},register_count{4}),make_vector_register_operand(register_index{21}),make_vector_register_operand(register_index{14}),make_vector_register_operand(register_index{15}),make_vector_register_operand(register_index{9}),make_scalar_register_operand(register_index{58},register_count{2}),make_scalar_register_operand(register_index{60},register_count{2})};
}();

inline constexpr auto k1_output_registers=[] {
    using namespace codegen;
    return k1_output_register_bindings{
        {make_vector_register_operand(register_index{28},register_count{4}),make_vector_register_operand(register_index{32},register_count{4}),make_vector_register_operand(register_index{36},register_count{4}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{20}),make_scalar_register_operand(register_index{12})},
        {make_vector_register_operand(register_index{20},register_count{4}),make_vector_register_operand(register_index{28},register_count{4}),make_vector_register_operand(register_index{32},register_count{4}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{19}),make_scalar_register_operand(register_index{58})},
        {make_vector_register_operand(register_index{28},register_count{4}),make_vector_register_operand(register_index{36},register_count{4}),make_vector_register_operand(register_index{40},register_count{4}),make_vector_register_operand(register_index{32},register_count{4}),make_vector_register_operand(register_index{19}),make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{20}),make_scalar_register_operand(register_index{12})},
        {make_vector_register_operand(register_index{20},register_count{4}),make_vector_register_operand(register_index{32},register_count{4}),make_vector_register_operand(register_index{36},register_count{4}),make_vector_register_operand(register_index{28},register_count{4}),make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{19}),make_scalar_register_operand(register_index{58})},
        {{{make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{22}),make_vector_register_operand(register_index{23}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{24}),make_vector_register_operand(register_index{25})},{make_vector_register_operand(register_index{19}),make_vector_register_operand(register_index{26}),make_vector_register_operand(register_index{28}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{29}),make_vector_register_operand(register_index{30})},
          {make_vector_register_operand(register_index{20}),make_vector_register_operand(register_index{31}),make_vector_register_operand(register_index{32}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{33}),make_vector_register_operand(register_index{34})},{make_vector_register_operand(register_index{21}),make_vector_register_operand(register_index{35}),make_vector_register_operand(register_index{36}),make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{37}),make_vector_register_operand(register_index{38})}}},
        {{{make_vector_register_operand(register_index{9}),make_vector_register_operand(register_index{23}),make_vector_register_operand(register_index{24}),make_vector_register_operand(register_index{22}),make_vector_register_operand(register_index{25}),make_vector_register_operand(register_index{26})},{make_vector_register_operand(register_index{19}),make_vector_register_operand(register_index{29}),make_vector_register_operand(register_index{30}),make_vector_register_operand(register_index{28}),make_vector_register_operand(register_index{31}),make_vector_register_operand(register_index{32})},
          {make_vector_register_operand(register_index{20}),make_vector_register_operand(register_index{34}),make_vector_register_operand(register_index{35}),make_vector_register_operand(register_index{33}),make_vector_register_operand(register_index{36}),make_vector_register_operand(register_index{37})},{make_vector_register_operand(register_index{21}),make_vector_register_operand(register_index{39}),make_vector_register_operand(register_index{40}),make_vector_register_operand(register_index{38}),make_vector_register_operand(register_index{41}),make_vector_register_operand(register_index{42})}}},
        make_vector_register_operand(register_index{14}),make_vector_register_operand(register_index{18}),make_scalar_register_operand(register_index{28},register_count{2}),make_scalar_register_operand(register_index{62},register_count{2})};
}();

inline constexpr codegen::k1_optimized_output_label_set k1_optimized_output_labels{
    {"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB","label_GW_B0_FD0_VW4_OptNLL_MB_Then"},
    "","label_GW_End"};

inline constexpr codegen::k1_output_labels k1_zero_output_labels{
    "label_GW_B0_GSU1","label_GW_B0_FD0_GSU1","label_GW_B0_FD0_VW4_GSU1_Then","label_GW_B0_FD0_VW4_GSU1_Else",
    "label_GW_B0_FD0_VW4_GSU1_NonEdge","label_GW_B0_FD0_VW4_GSU1_NonEdgeEnd",
    "label_GW_B0_FD0_VW1_GSU1_Else","label_GW_B0_FD0_VW1_GSU1_Then",
    {"_6","_5","_4"}};

inline constexpr codegen::k1_output_labels k1_active_output_labels{
    "label_GW_B1_GSU1","label_GW_B1_FD0_GSU1","label_GW_B1_FD0_VW4_GSU1_Then","label_GW_B1_FD0_VW4_GSU1_Else",
    "label_GW_B1_FD0_VW4_GSU1_NonEdge","label_GW_B1_FD0_VW4_GSU1_NonEdgeEnd",
    "label_GW_B1_FD0_VW1_GSU1_Else","label_GW_B1_FD0_VW1_GSU1_Then",
    {"_Beta_2","_Beta_1","_Beta"}};

inline codegen::k1_output_parameters k1_output_inputs(codegen::output_lanes lanes,codegen::output_lds_offsets lds,
    codegen::accumulator_range accumulators) {
    using namespace codegen;
    return {lanes,
        {"sgprWorkGroup0",make_scalar_register_operand(register_index{2})},{"sgprWorkGroup1",make_scalar_register_operand(register_index{3})},{"sgprNumWorkGroups0",make_scalar_register_operand(register_index{14})},{"sgprNumWorkGroups1",make_scalar_register_operand(register_index{15})},
        {"sgprSrdC",make_scalar_register_operand(register_index{20},register_count{4})},{"sgprAlpha",make_scalar_register_operand(register_index{36},register_count{2})},{"sgprBeta",make_scalar_register_operand(register_index{37})},{"sgprActivationType",make_scalar_register_operand(register_index{56})},
        {"sgpractivationAlpha",make_scalar_register_operand(register_index{54})},{"sgpractivationBeta",make_scalar_register_operand(register_index{55})},{"vgprValuC",make_vector_register_operand(register_index{0},register_count{44})},
        accumulators,lds,grouped_gfx950.tile,k1_store_remap,{"BufferOOB",0xfffff000}};
}

inline codegen::k1_store_regions emit_k1_stores(codegen::output_lanes lanes,codegen::output_lds_offsets lds,
    codegen::accumulator_range accumulators) {
    return codegen::emit_k1_output(k1_output_inputs(lanes,lds,accumulators),k1_output_registers,k1_optimized_output_labels,k1_zero_output_labels,k1_active_output_labels,"label_GW_End_2");
}

} // namespace tensilelite::app
