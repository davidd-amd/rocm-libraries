// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <iosfwd>

namespace tensilelite::codegen {
void write_gsu_probe(std::ostream& out);
void write_output_setup_probe(std::ostream& out);
void write_beta_zero_output_probe(std::ostream& out);
void write_beta_active_output_probe(std::ostream& out);
}
