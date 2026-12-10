# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

from tensilelite_codegen_probe import GenerationRequest, generate

result = generate(
    GenerationRequest(probe="compute", target="gfx950", wavefront_size=64)
)
unit = result.units[0]
print(result.symbol, unit.language, len(unit.text))
print(next(field for field in result.argument_layout.fields if field.name == "A"))
