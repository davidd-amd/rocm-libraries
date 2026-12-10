# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

find_package(Python 3.10 REQUIRED COMPONENTS Interpreter Development.Module)
find_package(nanobind CONFIG REQUIRED)

# Reuse the same builder object code that the standalone generator uses.
set_target_properties(compute-probe-builder register-allocation PROPERTIES POSITION_INDEPENDENT_CODE ON)
nanobind_add_module(_probe binding.cpp)
target_include_directories(_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(_probe PRIVATE compute-probe-builder register-allocation)
target_compile_options(_probe PRIVATE -Wall -Wextra -Werror)

install(TARGETS _probe
    LIBRARY DESTINATION tensilelite_codegen_probe COMPONENT tl-python-probe
    RUNTIME DESTINATION tensilelite_codegen_probe COMPONENT tl-python-probe)
install(FILES tensilelite_codegen_probe/__init__.py tensilelite_codegen_probe/worker.py
    DESTINATION tensilelite_codegen_probe COMPONENT tl-python-probe)

if(BUILD_TESTING)
    add_test(NAME codegen-python-binding COMMAND "${Python_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/test_binding.py"
        --cmake "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --config "$<CONFIG>"
        --generator "$<TARGET_FILE:generator>"
        --worker-source "${CMAKE_CURRENT_SOURCE_DIR}/../../tensilelite/tensilelite/create_library/run.py")
    set_tests_properties(codegen-python-binding PROPERTIES LABELS integration)
endif()
