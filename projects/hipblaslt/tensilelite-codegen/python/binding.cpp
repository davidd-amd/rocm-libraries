// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "probe.hpp"

#include <nanobind/nanobind.h>
#include <nanobind/stl/string_view.h>

#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {

namespace nb = nanobind;
namespace app = tensilelite::app;
namespace codegen = tensilelite::codegen;

const char* value_type(codegen::argument_type value)
{
    switch(value)
    {
    case codegen::argument_type::u32: return "u32";
    case codegen::argument_type::u64: return "u64";
    case codegen::argument_type::f32:
    case codegen::argument_type::f32_pointer: return "f32";
    case codegen::argument_type::f16_pointer: return "f16";
    case codegen::argument_type::void_pointer: return "void";
    }
    throw std::logic_error("Unhandled probe argument type");
}

nb::tuple generate_probe(std::string_view name, std::string_view target, int wavefront_size)
{
    using codegen::compute_probe_mode;
    if(name != "compute" && name != "batched-compute")
        throw std::invalid_argument("probe: expected compute or batched-compute");
    if(target != "gfx950")
        throw std::invalid_argument("target: expected gfx950");
    if(wavefront_size != 64)
        throw std::invalid_argument("wavefront_size: expected 64");

    const auto mode = name == "compute" ? compute_probe_mode::compute : compute_probe_mode::batched;
    const auto probe = codegen::build_compute_probe(mode,
                                                   app::k0_compute_probe_argument_slots,
                                                   codegen::reference_probe_register_pins(mode),
                                                   codegen::wavefront_size::wave64);
    const auto& layout = app::k0_launch_argument_layout;
    const codegen::kernel_descriptor descriptor{probe.symbol, probe.usage};
    std::ostringstream assembly;
    codegen::emit_kernel(assembly, probe.body, layout, descriptor);
    const auto text = assembly.str();

    nb::list fields;
    for(const auto& [argument, offset] : layout.slots)
        fields.append(nb::make_tuple(argument.name,
                                     offset,
                                     codegen::bytes(argument.type),
                                     value_type(argument.type),
                                     codegen::pointer(argument.type) ? "global_buffer" : "by_value"));

    const auto& usage = descriptor.registers;
    return nb::make_tuple(nb::bytes(text.data(), text.size()),
                          probe.symbol,
                          nb::make_tuple(layout.segment_bytes, layout.segment_alignment, nb::tuple(fields)),
                          nb::make_tuple(usage.scalar,
                                         usage.vector,
                                         usage.accumulator_offset,
                                         usage.accumulator_count,
                                         descriptor.group_segment_bytes,
                                         descriptor.private_segment_bytes,
                                         descriptor.max_workgroup_size));
}

}

#ifdef TL_ENABLE_PRODUCT_BINDING
void bind_product(nanobind::module_&);
#endif

NB_MODULE(_probe, module)
{
    module.def("generate_probe", &generate_probe);
#ifdef TL_ENABLE_PRODUCT_BINDING
    bind_product(module);
#endif
}
