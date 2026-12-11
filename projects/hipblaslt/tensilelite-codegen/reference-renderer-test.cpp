// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "reference-assembly.hpp"

#include <array>
#include <cassert>

int main() {
    namespace cg=tensilelite::codegen;
    const std::array aliases{
        cg::ReferenceAlias{"sgprHeader",cg::s(12,2)},
        cg::ReferenceAlias{"sgprField",cg::ReferenceRelativeAlias{"sgprHeader",1}}
    };
    cg::ReferenceProgram program;
    program.emit("s_mov_b32",{cg::s(13),std::int64_t(20)},
                 {.before="/* set launch field */\n",.comment="// field value",.comment_column=35,
                  .operands={cg::ReferenceRegister{"sgprField"},cg::HexImmediate{}}});
    program.label("done");
    std::ostringstream rendered;
    cg::render_reference_aliases(rendered,aliases);
    cg::render_reference_program(rendered,program,aliases);
    assert(rendered.str()==".set sgprHeader, 12\n.set sgprField, sgprHeader+1\n"
                           "/* set launch field */\ns_mov_b32 s[sgprField], 0x14       // field value\ndone:\n");

    for(const auto bad_alias:{cg::s(11,2),cg::s(12,1)}) {
        auto changed=aliases;
        changed[0].value=bad_alias;
        std::ostringstream invalid;
        bool rejected=false;
        try {
            cg::render_reference_program(invalid,program,changed);
        } catch(const std::invalid_argument&) {
            rejected=true;
        }
        assert(rejected);
    }

    const cg::ReferenceHeader header{"mock_kernel","amdgcn-amd-amdhsa--gfx950",9,7};
    const cg::ReferenceConfig config{6,1,9,1,2,4,8,1,2,4,8,true,false,true};
    cg::KernelAssembly kernel{header,config,"descriptor\n","metadata\n",
                              {{"first\n",{aliases.begin(),aliases.end()},program},{"last\n",{},{}}}};
    const auto assembly=cg::render_reference_assembly(kernel);
    assert(assembly.find(".p2align 9\n.type mock_kernel")!=std::string::npos);
    assert(assembly.find(".p2align 7\ndescriptor\n.text\n/* Num VGPR   =6 */")!=std::string::npos);
    assert(assembly.find("metadata\nmock_kernel:\nfirst\n")!=std::string::npos);
    assert(assembly.ends_with("done:\nlast\n"));
    std::swap(kernel.sections[0],kernel.sections[1]);
    assert(cg::render_reference_assembly(kernel).find("mock_kernel:\nlast\nfirst\n")!=std::string::npos);
}
