// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"

#include <nanobind/nanobind.h>
#include <nanobind/stl/string_view.h>

namespace
{
namespace nb = nanobind;
namespace codegen = tensilelite::codegen;
namespace kernel = tensilelite::kernel;

nb::tuple generate_product(std::string_view symbol, kernel::ordinary_profile_id profile)
{
    auto result = kernel::generate_product_k0(symbol, profile);
    if(const auto* error = std::get_if<kernel::generation_error>(&result))
        throw std::runtime_error(error->message);
    const auto& generated = std::get<kernel::generated>(result);
    const auto& source = generated.primary.source;
    const auto& info = generated.info;
    const auto& facts = generated.worker.value();
    nb::dict fields;
    for(const auto& [argument, offset] : info.arguments.slots)
    {
        (void)offset;
        const auto type = argument.type;
        const char* value_type = codegen::pointer(type) ? "address"
            : type == codegen::argument_type::f32 ? "float32"
            : type == codegen::argument_type::u64 ? "uint64" : "uint32";
        fields[nb::str(argument.name.data(), argument.name.size())] = nb::str(value_type);
    }
    return nb::make_tuple(nb::bytes(source.data(), source.size()),
                          nb::str(info.symbol.data(), info.symbol.size()),
                          nb::str(info.target.data(), info.target.size()),
                          info.wavefront,
                          info.lds_bytes,
                          fields,
                          facts.cu_occupancy,
                          facts.prefetch_global_read,
                          facts.math_clocks_unrolled_loop,
                          facts.loop_iters,
                          facts.lds_offset_bias,
                          facts.subtile_unit_scale_vgpr ? nb::cast(*facts.subtile_unit_scale_vgpr) : nb::none(),
                          nb::make_tuple(facts.macro_tile[0], facts.macro_tile[1], facts.macro_tile[2]),
                          facts.threads);
}
}

void bind_product(nanobind::module_& module)
{
    using kernel::ordinary_profile_id;
    nb::enum_<ordinary_profile_id>(module, "ordinary_profile_id")
        .value("product_k0", ordinary_profile_id::product_k0)
        .value("k0_32x16", ordinary_profile_id::k0_32x16);
    module.def("generate_product", &generate_product, nb::arg("symbol"),
               nb::arg("profile") = ordinary_profile_id::product_k0);
}
