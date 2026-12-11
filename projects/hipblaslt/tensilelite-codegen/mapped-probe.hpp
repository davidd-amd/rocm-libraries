// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <iostream>
#include <sstream>
#include <string_view>

namespace tensilelite::codegen {

inline int run_mapped_probe(int argc,char** argv,void (*generate)(std::ostream&)) {
    if(argc==1) {
        generate(std::cout);
    } else if(argc==2 && std::string_view(argv[1])=="--verify-repeatability") {
        std::ostringstream first,repeat;
        generate(first);
        generate(repeat);
        if(first.view()!=repeat.view()) {
            std::cerr<<"probe assembly changed between generations in the same process\n";
            return 1;
        }
        std::cout<<first.view();
    } else {
        return 2;
    }
    return !std::cout.good();
}

}
