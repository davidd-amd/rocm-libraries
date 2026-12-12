// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-output.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr std::array n_edge_zero_elements{
    RemappedEdgeElement{v(20,4),v(28,4),v(32,4),v(9),v(19),{}}};
inline constexpr std::array n_edge_active_elements{
    RemappedEdgeElement{v(20,4),v(32,4),v(36,4),v(9),v(19),v(28,4)}};
inline constexpr std::array m_edge_zero_elements{
    RemappedEdgeElement{v(9),v(22),v(23),v(24),v(25),{}},
    RemappedEdgeElement{v(19),v(26),v(28),v(29),v(30),{}},
    RemappedEdgeElement{v(20),v(31),v(32),v(33),v(34),{}},
    RemappedEdgeElement{v(21),v(35),v(36),v(37),v(38),{}}};
inline constexpr std::array m_edge_active_elements{
    RemappedEdgeElement{v(9),v(23),v(24),v(25),v(26),v(22)},
    RemappedEdgeElement{v(19),v(29),v(30),v(31),v(32),v(28)},
    RemappedEdgeElement{v(20),v(34),v(35),v(36),v(37),v(33)},
    RemappedEdgeElement{v(21),v(39),v(40),v(41),v(42),v(38)}};

inline constexpr std::array<std::string_view,1> n_edge_zero_labels{"label_GW_B0_FD0_VW4_GSU1_Then"};
inline constexpr std::array<std::string_view,1> n_edge_active_labels{"label_GW_B1_FD0_VW4_GSU1_Then"};
inline constexpr std::array<std::string_view,3> m_edge_zero_labels{
    "label_GW_B0_FD0_VW4_GSU1_Else","label_GW_B0_FD0_VW1_GSU1_Else","label_GW_B0_FD0_VW1_GSU1_Then"};
inline constexpr std::array<std::string_view,3> m_edge_active_labels{
    "label_GW_B1_FD0_VW4_GSU1_Else","label_GW_B1_FD0_VW1_GSU1_Else","label_GW_B1_FD0_VW1_GSU1_Then"};
inline constexpr OutputBetaBindings edge_beta{ordinary_beta.beta,ordinary_beta.descriptor_c,coordinate_inputs.stride_c};

inline void write_ordinary_remapped_edge(std::ostream& out,std::span<const RemappedEdgeElement> elements,
    std::span<const std::string_view> labels,std::string_view suffix,const OutputBetaBindings* beta) {
    const StoreCoordinates coordinates{{},coordinate_regs.coordinates,coordinate_regs.row_offsets};
    const RemappedEdgeOutput edge{elements,workspace_edge,{s(58,2),s(62,2)},v(18),v(14)};
    const auto code=emit_remapped_edge_output(output_inputs,{0,4},coordinates,remap,edge,geometry,
        {labels,suffix,"label_GW_End_2"},packed_alpha,beta);
    render_reference_program(out,code,output_aliases());
}

inline void write_ordinary_n_edge_beta_zero(std::ostream& out) {
    write_ordinary_remapped_edge(out,n_edge_zero_elements,n_edge_zero_labels,"_5",nullptr);
}

inline void write_ordinary_m_edge_beta_zero(std::ostream& out) {
    write_ordinary_remapped_edge(out,m_edge_zero_elements,m_edge_zero_labels,"_4",nullptr);
}

inline void write_ordinary_n_edge_beta_active(std::ostream& out) {
    write_ordinary_remapped_edge(out,n_edge_active_elements,n_edge_active_labels,"_Beta_1",&edge_beta);
}

inline void write_ordinary_m_edge_beta_active(std::ostream& out) {
    write_ordinary_remapped_edge(out,m_edge_active_elements,m_edge_active_labels,"_Beta",&edge_beta);
}

}
