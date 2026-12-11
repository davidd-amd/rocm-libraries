#include "app/k0-compute-probe-bindings.hpp"
#include "probe.hpp"

#include <array>
#include <cassert>
#include <sstream>
#include <string>

namespace cg = tensilelite::codegen;

std::string generate(cg::ComputeProbeMode mode) {
    namespace app = tensilelite::app;
    auto probe = cg::build_compute_probe(mode, app::k0_compute_probe_argument_slots,
        cg::reference_probe_register_pins(mode), cg::WavefrontSize::wave64);
    std::ostringstream out;
    cg::declarations(out, probe.symbol, probe.body, app::k0_launch_argument_layout, probe.usage);
    return out.str();
}

int main() {
    constexpr std::array modes{cg::ComputeProbeMode::compute, cg::ComputeProbeMode::batched};
    const std::array reference{generate(modes[0]), generate(modes[1])};
    assert(reference[0] != reference[1]);
    for(int i = 0; i != 3; ++i) {
        assert(generate(modes[0]) == reference[0]);
        assert(generate(modes[1]) == reference[1]);
    }

    auto check = [](cg::Reg destination, const std::string& expected) {
        constexpr cg::Slot slot{{"ptr", cg::Value::VoidPointer}, 16};
        std::ostringstream out;
        out << cg::load_argument(slot, destination, cg::s(2, 2));
        assert(out.str() == expected);
    };
    for(int i = 0; i != 3; ++i) {
        check(cg::s(4, 2), "  s_load_dwordx2 s[4:5], s[2:3], 16\n");
        check(cg::s(6, 2), "  s_load_dwordx2 s[6:7], s[2:3], 16\n");
    }
}
