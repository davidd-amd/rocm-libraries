# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

set(k0_logic_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../library/src/amd_detail/rocblaslt/src/Tensile/Logic")
set(k0_logic_dir "${k0_logic_dir}/asm_full/gfx950/gfx950/GridBased")
set(k0_logic_name gfx950_Cijk_Alik_Bjlk_HSS_BH_Bias_AH_SAV.yaml)
add_test(NAME logic-settings-contract COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_CURRENT_SOURCE_DIR}/test_logic_settings.py"
    "${k0_logic_dir}/${k0_logic_name}")
set_tests_properties(logic-settings-contract PROPERTIES LABELS integration)
