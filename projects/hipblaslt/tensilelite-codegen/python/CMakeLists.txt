# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

find_package(Python 3.10 REQUIRED COMPONENTS Interpreter Development.Module)
if(NOT COMMAND nanobind_add_module)
    find_package(nanobind CONFIG REQUIRED)
endif()

# Reuse the same builder object code that the standalone generator uses.
set_target_properties(compute-probe-builder probe-planning register-allocation PROPERTIES POSITION_INDEPENDENT_CODE ON)
nanobind_add_module(_probe binding.cpp)
target_include_directories(_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(_probe PRIVATE compute-probe-builder probe-planning register-allocation)
target_compile_options(_probe PRIVATE -Wall -Wextra -Werror)

if(TL_ENABLE_PRODUCT_BINDING)
    set_target_properties(split-traversal PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_sources(_probe PRIVATE product-binding.cpp)
    target_link_libraries(_probe PRIVATE split-traversal)
    target_compile_definitions(_probe PRIVATE TL_ENABLE_PRODUCT_BINDING)
    set(package_dir "${CMAKE_CURRENT_BINARY_DIR}/tensilelite_codegen_probe")
    file(MAKE_DIRECTORY "${package_dir}")
    set_target_properties(_probe PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "$<1:${package_dir}>"
        RUNTIME_OUTPUT_DIRECTORY "$<1:${package_dir}>")
    foreach(source __init__.py worker.py)
        configure_file("tensilelite_codegen_probe/${source}" "${package_dir}/${source}" COPYONLY)
    endforeach()
endif()

install(TARGETS _probe
    LIBRARY DESTINATION tensilelite_codegen_probe COMPONENT tl-python-probe
    RUNTIME DESTINATION tensilelite_codegen_probe COMPONENT tl-python-probe)
install(FILES tensilelite_codegen_probe/__init__.py tensilelite_codegen_probe/worker.py
    DESTINATION tensilelite_codegen_probe COMPONENT tl-python-probe)

if(BUILD_TESTING)
    set(product_test_arg)
    if(TL_ENABLE_PRODUCT_BINDING)
        set(product_test_arg --product-profiles)
    endif()
    add_test(NAME codegen-python-binding COMMAND "${Python_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/test_binding.py"
        --cmake "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --config "$<CONFIG>"
        --generator "$<TARGET_FILE:generator>"
        --worker-source "${CMAKE_CURRENT_SOURCE_DIR}/../../tensilelite/tensilelite/create_library/run.py"
        ${product_test_arg})
    set_tests_properties(codegen-python-binding PROPERTIES LABELS integration)
endif()
