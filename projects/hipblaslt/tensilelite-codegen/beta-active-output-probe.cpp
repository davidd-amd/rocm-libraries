// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "gsu-probe-body.hpp"
#include "mapped-probe.hpp"

int main(int argc,char** argv) {
    namespace cg=tensilelite::codegen;
    return cg::run_mapped_probe(argc,argv,cg::write_beta_active_output_probe);
}
