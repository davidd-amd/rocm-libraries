# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)
project(TensileLiteCodegen LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_TESTING "Build the standalone codegen tests" OFF)
include(CTest)
option(TL_ENABLE_ASSEMBLY_CHECKS "Assemble the gfx950 probes with LLVM tools" ON)
option(TL_ENABLE_UNIT_COVERAGE "Build GCC coverage counters for the isolated Catch2 run" OFF)

if(TL_ENABLE_UNIT_COVERAGE)
    if(NOT BUILD_TESTING OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        message(FATAL_ERROR "TL_ENABLE_UNIT_COVERAGE requires BUILD_TESTING and GCC")
    endif()
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    add_compile_options(--coverage -fprofile-abs-path)
    add_link_options(--coverage)
endif()

# Track entry points and composition separately from library behavior. Other C++
# sources default to library scope, including reusable helpers under app/.
function(codegen_source_role role)
    foreach(source IN LISTS ARGN)
        set_property(GLOBAL APPEND PROPERTY TL_COVERAGE_SOURCE_ROLES "${role}	${source}
")
    endforeach()
endfunction()

codegen_source_role(application
    app/generator-command.hpp app/k0-generate.hpp app/kernel-front-composition.hpp
    app/k0-body.hpp app/k0-composition.hpp app/k0-output-composition.hpp
    app/k1-body.hpp app/k1-front.hpp app/k1-address-setup.hpp app/k1-reduction-schedule.hpp
    app/k1-output-regions.hpp probe.cpp probe.hpp python/binding.cpp python/product-binding.cpp)
codegen_source_role(test-support
    descriptor-probe.hpp ordinary-output-fixture.hpp pinned-host-record.hpp
    edge-tail-test-model.hpp grouped-scalar-test-model.hpp ordinary-output-test-model.hpp
    output-lane-test-model.hpp output-setup-test-model.hpp output-variant-input-fixture.hpp
    reduction-indices-test.hpp typed-assembly-test-model.hpp workspace-test-model.hpp)

function(add_prototype_executable name source)
    add_executable(${name} ${source})
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
    if(name STREQUAL "generator" OR name STREQUAL "compare-artifacts")
        codegen_source_role(application "${source}")
    else()
        codegen_source_role(test-support "${source}")
    endif()
endfunction()

add_library(register-allocation OBJECT register-allocation.cpp)
target_compile_options(register-allocation PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_library(probe-planning OBJECT probe-planning.cpp)
target_compile_options(probe-planning PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_library(compute-probe-builder OBJECT probe.cpp)
target_compile_options(compute-probe-builder PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_library(split-traversal OBJECT src/tensilelite/kernel/launch/split-traversal.cpp)
target_include_directories(split-traversal PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(split-traversal PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_prototype_executable(generator main.cpp)
target_link_libraries(generator PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_package(Catch2 3 CONFIG REQUIRED)

    function(add_codegen_catch_executable target source)
        add_executable(${target} "${source}")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -O1)
        target_link_libraries(${target} PRIVATE Catch2::Catch2WithMain)
        codegen_source_role(test-support "${source}")
    endfunction()

    function(add_codegen_unit_test name source)
        set_property(GLOBAL APPEND PROPERTY TL_COVERAGE_UNIT_PROFILE_SOURCES "${source}\n")
        add_codegen_catch_executable(${name} "${source}")
        add_test(NAME ${name} COMMAND ${name} "[isolated-unit]~[integration]")
        set_tests_properties(${name} PROPERTIES LABELS "unit;catch2")
        if(ARGV2 STREQUAL "MIXED")
            add_test(NAME ${name}-composition COMMAND ${name} "[integration]~[isolated-unit]")
            set_tests_properties(${name}-composition PROPERTIES LABELS "integration;catch2")
        endif()
    endfunction()

    function(add_codegen_integration_test target source test)
        add_codegen_catch_executable(${target} "${source}")
        add_test(NAME ${test} COMMAND ${target} "[integration]~[isolated-unit]")
        set_tests_properties(${test} PROPERTIES LABELS "integration;catch2")
    endfunction()

    add_codegen_unit_test(target-architecture-test target-architecture-test.cpp)
    add_codegen_unit_test(cdna-workgroup-budget-test cdna-workgroup-budget-test.cpp)
    add_codegen_unit_test(k0-execution-policy-test k0-execution-policy-test.cpp)
    add_codegen_unit_test(split-traversal-test tests/tensilelite/kernel/launch/split-traversal.test.cpp)
    target_link_libraries(split-traversal-test PRIVATE register-allocation split-traversal)
    add_codegen_unit_test(kernel-configuration-test kernel-configuration-test.cpp MIXED)
    target_link_libraries(kernel-configuration-test PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    add_codegen_unit_test(k1-reduction-tail-test k1-reduction-tail-test.cpp)
    add_codegen_unit_test(k1-output-test k1-output-test.cpp)
    add_codegen_unit_test(k1-output-setup-test k1-output-setup-test.cpp MIXED)
    target_link_libraries(k1-output-setup-test PRIVATE split-traversal)
    add_codegen_unit_test(k1-output-shift-test k1-output-shift-test.cpp)
    add_codegen_unit_test(k1-workspace-store-test k1-workspace-store-test.cpp)
    add_codegen_integration_test(k1-address-reduction-test k1-address-reduction-test.cpp k1-address-reduction-test)
    target_link_libraries(k1-address-reduction-test PRIVATE register-allocation split-traversal)
    add_codegen_unit_test(k1-lowering-test k1-lowering-test.cpp)
    target_link_libraries(k1-lowering-test PRIVATE register-allocation split-traversal)
    add_codegen_unit_test(k0-lowering-test k0-lowering-test.cpp)
    target_link_libraries(k0-lowering-test PRIVATE split-traversal)
    add_codegen_unit_test(probe-planning-test probe-planning-test.cpp)
    target_link_libraries(probe-planning-test PRIVATE probe-planning register-allocation)
    add_codegen_unit_test(k0-layout-test k0-layout-test.cpp)
    target_link_libraries(k0-layout-test PRIVATE register-allocation)
    add_codegen_unit_test(k0-bindings-test k0-bindings-test.cpp)
    target_link_libraries(k0-bindings-test PRIVATE register-allocation)
    add_codegen_unit_test(k0-reduction-tail-test k0-reduction-tail-test.cpp)
    add_codegen_unit_test(activation-test activation-test.cpp)
    add_codegen_unit_test(generator-contract-test generator-contract-test.cpp)
    target_link_libraries(generator-contract-test PRIVATE probe-planning register-allocation split-traversal)

    add_test(NAME generator-cli COMMAND "${CMAKE_COMMAND}"
        "-DGENERATOR=$<TARGET_FILE:generator>"
        "-DOUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/generator-cli"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check-generator-cli.cmake")
    set_tests_properties(generator-cli PROPERTIES LABELS "integration;application")

    set(TL_K0_SPAN_MAP "" CACHE FILEPATH "Pinned K0 span map in the checkpoint fixture tree")
    set(TL_K0_SPAN_VALIDATOR "" CACHE FILEPATH "Checkpoint K0 span-map validator")
    set(TL_K0_REFERENCE_ASSEMBLY "" CACHE FILEPATH "Saved K0 assembly for the CPU argument reference check")
    set(TL_PROBE_REFERENCE_DIR "" CACHE PATH "Directory containing the two saved compute probe assemblies")

    foreach(fixture IN ITEMS "${TL_K0_SPAN_MAP}" "${TL_K0_SPAN_VALIDATOR}"
            "${TL_K0_REFERENCE_ASSEMBLY}")
        if(NOT EXISTS "${fixture}" OR IS_DIRECTORY "${fixture}")
            message(FATAL_ERROR
                "Set TL_K0_SPAN_MAP, TL_K0_SPAN_VALIDATOR and TL_K0_REFERENCE_ASSEMBLY to existing files")
        endif()
    endforeach()
    foreach(probe IN ITEMS probe.gcc.s batched-probe.gcc.s)
        if(NOT TL_PROBE_REFERENCE_DIR OR NOT EXISTS "${TL_PROBE_REFERENCE_DIR}/${probe}")
            message(FATAL_ERROR "Set TL_PROBE_REFERENCE_DIR to the directory containing ${probe}")
        endif()
    endforeach()

    add_test(NAME k0-span-map COMMAND "${Python3_EXECUTABLE}"
        "${TL_K0_SPAN_VALIDATOR}" "${TL_K0_SPAN_MAP}")
    set_tests_properties(k0-span-map PROPERTIES LABELS integration)
    add_subdirectory(logic-settings)

    foreach(test IN ITEMS argument-test compute-test output-test routing-test host-argument-test)
        set(source "${test}.cpp")
        if(test STREQUAL "argument-test")
            set(source test.cpp)
        endif()
        if(test STREQUAL "argument-test" OR test STREQUAL "output-test")
            add_codegen_unit_test(${test} "${source}" MIXED)
        else()
            add_codegen_unit_test(${test} "${source}")
        endif()
    endforeach()

    add_codegen_unit_test(probe-branch-test probe-branch-test.cpp MIXED)
    target_link_libraries(probe-branch-test PRIVATE compute-probe-builder probe-planning register-allocation)

    add_codegen_unit_test(register-allocation-test register-allocation-test.cpp MIXED)
    target_link_libraries(register-allocation-test PRIVATE compute-probe-builder probe-planning register-allocation)

    add_codegen_integration_test(external-record-fixture external-record-fixture.cpp k0-argument-reference)
    target_compile_definitions(external-record-fixture PRIVATE
        TL_K0_REFERENCE_ASSEMBLY_PATH="${TL_K0_REFERENCE_ASSEMBLY}")

    add_codegen_unit_test(descriptor-test descriptor-test.cpp)
    add_codegen_unit_test(batch-test batch-test.cpp MIXED)
    target_compile_definitions(batch-test PRIVATE
        TL_BATCH_CASES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/batch-cases.txt")

    foreach(probe IN ITEMS descriptor-emission-fixture batch-emission-fixture routing-emission-fixture
                          target-descriptor-fixture mfma activations fragments)
        add_prototype_executable(${probe} "${probe}.cpp")
    endforeach()

    function(add_probe_check name target mode)
        set(output_dir "${CMAKE_CURRENT_BINARY_DIR}/probes/${name}")
        set(probe_args
            "-DPROGRAM=$<TARGET_FILE:${target}>"
            "-DMODE=${mode}"
            "-DOUTPUT_DIR=${output_dir}"
            "-DPROBE_REFERENCE_DIR=${TL_PROBE_REFERENCE_DIR}")
        add_test(NAME ${name}-generate COMMAND "${CMAKE_COMMAND}"
            ${probe_args} -P "${CMAKE_CURRENT_SOURCE_DIR}/check-probe.cmake")
        set_tests_properties(${name}-generate PROPERTIES LABELS "integration;generation"
            FIXTURES_SETUP ${name}-assembly-source)

        add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}"
            ${probe_args} -DASSEMBLE=ON "-DLLVM_MC=${TL_LLVM_MC}" "-DLLVM_READOBJ=${TL_LLVM_READOBJ}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/check-probe.cmake")
        set_tests_properties(${name} PROPERTIES LABELS "integration;cpu-assembly"
            FIXTURES_SETUP sibling-checkpoint-probes
            FIXTURES_REQUIRED ${name}-assembly-source
            SKIP_REGULAR_EXPRESSION "CPU assembly disabled by configuration")
    endfunction()

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        find_program(TL_LLVM_MC NAMES llvm-mc HINTS /opt/rocm/lib/llvm/bin REQUIRED)
        find_program(TL_LLVM_READOBJ NAMES llvm-readobj HINTS /opt/rocm/lib/llvm/bin REQUIRED)
        if(NOT EXISTS "${TL_LLVM_MC}" OR NOT EXISTS "${TL_LLVM_READOBJ}")
            message(FATAL_ERROR "CPU assembly checks require existing llvm-mc and llvm-readobj paths")
        endif()
    else()
        set(TL_LLVM_MC "")
        set(TL_LLVM_READOBJ "")
    endif()
    foreach(mode IN ITEMS compute batched-compute)
        add_probe_check(${mode}-probe generator "${mode}")
    endforeach()
    add_probe_check(descriptor-probes descriptor-emission-fixture descriptor)
    add_probe_check(batch-probe batch-emission-fixture batch)
    foreach(probe IN ITEMS mfma activations fragments)
        add_probe_check(${probe}-probe ${probe} stdout)
    endforeach()
    add_probe_check(routing-test-probe routing-emission-fixture stdout)

    set(TL_TARGET_DESCRIPTOR_LLVM_BIN "" CACHE PATH "LLVM bin directory for the multi-architecture descriptor checks")
    if(TL_TARGET_DESCRIPTOR_LLVM_BIN)
        if(NOT TL_ENABLE_ASSEMBLY_CHECKS)
            message(FATAL_ERROR "Multi-architecture descriptor checks require TL_ENABLE_ASSEMBLY_CHECKS")
        endif()
        foreach(tool IN ITEMS llvm-mc llvm-readobj)
            if(NOT EXISTS "${TL_TARGET_DESCRIPTOR_LLVM_BIN}/${tool}")
                message(FATAL_ERROR "TL_TARGET_DESCRIPTOR_LLVM_BIN is missing ${tool}")
            endif()
        endforeach()

        function(add_target_descriptor_check target_id wavefront accumulator_offset)
            set(name "target-descriptor-${target_id}-wave${wavefront}")
            add_test(NAME "${name}" COMMAND "${CMAKE_COMMAND}"
                "-DFIXTURE=$<TARGET_FILE:target-descriptor-fixture>"
                "-DLLVM_MC=${TL_TARGET_DESCRIPTOR_LLVM_BIN}/llvm-mc"
                "-DLLVM_READOBJ=${TL_TARGET_DESCRIPTOR_LLVM_BIN}/llvm-readobj"
                "-DTARGET_ID=${target_id}" "-DWAVEFRONT=${wavefront}"
                "-DACCUMULATOR_OFFSET=${accumulator_offset}"
                "-DOUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/target-descriptors/${name}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check-target-descriptor.cmake")
            set_tests_properties("${name}" PROPERTIES LABELS "integration;application;cpu-assembly")
        endfunction()

        add_target_descriptor_check(gfx908 64 0)
        add_target_descriptor_check(gfx942 64 4)
        add_target_descriptor_check(gfx1100 32 0)
        add_target_descriptor_check(gfx1100 64 0)
        add_target_descriptor_check(gfx1200 32 0)
        add_target_descriptor_check(gfx1250 32 0)
    endif()

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME codegen-sibling-checkpoint COMMAND "${CMAKE_COMMAND}"
            "-DPROBES_DIR=${CMAKE_CURRENT_BINARY_DIR}/probes"
            "-DEXPECTED_HASHES=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/probe-sha256.txt"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/check-sibling-checkpoint.cmake")
        set_tests_properties(codegen-sibling-checkpoint PROPERTIES
            LABELS "integration;cpu-assembly"
            FIXTURES_REQUIRED sibling-checkpoint-probes)
    endif()

    add_codegen_unit_test(artifact-comparison-test artifact-comparison-test.cpp)
    foreach(check IN ITEMS compute-probe-interleaving kernel-configuration-replay)
        add_prototype_executable(${check}-fixture ${check}-fixture.cpp)
        target_link_libraries(${check}-fixture PRIVATE compute-probe-builder probe-planning register-allocation)
        add_test(NAME ${check} COMMAND ${check}-fixture)
        set_tests_properties(${check} PROPERTIES LABELS "integration;application")
    endforeach()
    target_link_libraries(kernel-configuration-replay-fixture PRIVATE split-traversal)

    add_prototype_executable(compare-artifacts compare-artifacts.cpp)
    set(repeatability_tool_args)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND repeatability_tool_args --assembler "${TL_LLVM_MC}")
    endif()
    add_test(NAME probe-repeatability COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-probe-repeatability.py"
        --generator "$<TARGET_FILE:generator>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output-dir "${CMAKE_CURRENT_BINARY_DIR}/repeatability"
        --reference-hashes "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/probe-sha256.txt"
        --reference-revision 5fb6fbf98a49e5ddc303576d72d29034249c1a4a
        --compiler "${CMAKE_CXX_COMPILER}" --compiler-id "${CMAKE_CXX_COMPILER_ID}"
        --compiler-version "${CMAKE_CXX_COMPILER_VERSION}" ${repeatability_tool_args})
    set_tests_properties(probe-repeatability PROPERTIES LABELS integration)

    add_codegen_unit_test(reference-renderer-test reference-renderer-test.cpp)

    add_prototype_executable(reference-renderer-fixture reference-renderer-fixture.cpp)
    target_link_libraries(reference-renderer-fixture PRIVATE register-allocation)
    add_test(NAME reference-renderer-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-14d
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:reference-renderer-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/reference-renderer")
    set_tests_properties(reference-renderer-probe PROPERTIES LABELS integration)

    add_codegen_unit_test(kernel-entry-test kernel-entry-test.cpp)

    add_prototype_executable(kernel-entry-fixture kernel-entry-fixture.cpp)
    set(kernel_entry_tools)
    set(kernel_entry_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        get_filename_component(mc_path "${TL_LLVM_MC}" REALPATH)
        get_filename_component(mc_dir "${mc_path}" DIRECTORY)
        find_program(TL_LLVM_OBJDUMP NAMES llvm-objdump HINTS "${mc_dir}" REQUIRED)
        if(NOT EXISTS "${TL_LLVM_OBJDUMP}")
            message(FATAL_ERROR "Kernel entry checks require an existing llvm-objdump path")
        endif()
        list(APPEND kernel_entry_tools --assembler "${TL_LLVM_MC}"
            --readobj "${TL_LLVM_READOBJ}" --objdump "${TL_LLVM_OBJDUMP}")
        list(APPEND kernel_entry_labels cpu-assembly)
    endif()
    add_test(NAME kernel-entry-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-kernel-entry.py"
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:kernel-entry-fixture>" --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/kernel-entry" ${kernel_entry_tools})
    set_tests_properties(kernel-entry-probe PROPERTIES LABELS "${kernel_entry_labels}")

    add_codegen_unit_test(grouped-arguments-test grouped-arguments-test.cpp MIXED)

    add_codegen_unit_test(grouped-wave-search-test grouped-wave-search-test.cpp MIXED)
    target_link_libraries(grouped-wave-search-test PRIVATE register-allocation)

    add_prototype_executable(grouped-arguments-fixture grouped-arguments-fixture.cpp)
    target_link_libraries(grouped-arguments-fixture PRIVATE register-allocation)
    set(grouped_assembly_args)
    set(grouped_probe_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND grouped_assembly_args --assembler "${TL_LLVM_MC}" --assembly-request grouped-arguments)
        list(APPEND grouped_probe_labels cpu-assembly)
    endif()
    add_test(NAME grouped-arguments-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-03
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:grouped-arguments-fixture>" --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/grouped-arguments" ${grouped_assembly_args})
    add_test(NAME grouped-arguments-repeatability COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-probe-repeatability.py"
        --generator "$<TARGET_FILE:grouped-arguments-fixture>" --comparator "$<TARGET_FILE:compare-artifacts>"
        --output-dir "${CMAKE_CURRENT_BINARY_DIR}/grouped-repeatability"
        --scaffold-request grouped-arguments
        --reference-revision 72b46468583fbf282b8b207e756133547aefc3ad
        --compiler "${CMAKE_CXX_COMPILER}" --compiler-id "${CMAKE_CXX_COMPILER_ID}"
        --compiler-version "${CMAKE_CXX_COMPILER_VERSION}" ${repeatability_tool_args})
    set_tests_properties(grouped-arguments-probe grouped-arguments-repeatability
        PROPERTIES LABELS "${grouped_probe_labels}")

    add_codegen_unit_test(external-arguments-test external-arguments-test.cpp MIXED)
    target_link_libraries(external-arguments-test PRIVATE register-allocation)

    add_prototype_executable(external-arguments-emission-fixture external-arguments-emission-fixture.cpp)
    target_link_libraries(external-arguments-emission-fixture PRIVATE register-allocation)
    set(external_assembly_args)
    set(external_probe_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND external_assembly_args --assembler "${TL_LLVM_MC}" --assembly-request external-arguments
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol external_arguments_probe
            --kernarg-bytes 176 --launch-fields 33)
        list(APPEND external_probe_labels cpu-assembly)
    endif()
    add_test(NAME external-arguments-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-04a
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:external-arguments-emission-fixture>" --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/external-arguments" ${external_assembly_args})
    set_property(TEST k0-argument-reference APPEND PROPERTY FIXTURES_SETUP external-host-reference)
    set_tests_properties(external-arguments-probe PROPERTIES LABELS "${external_probe_labels}"
        FIXTURES_REQUIRED external-host-reference)

    add_codegen_unit_test(descriptor-reference-test descriptor-reference-test.cpp)

    add_prototype_executable(descriptor-reference-fixture descriptor-reference-fixture.cpp)
    set(descriptor_reference_args)
    set(descriptor_reference_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND descriptor_reference_args --assembler "${TL_LLVM_MC}"
            --assembly-request descriptor-reference --readobj "${TL_LLVM_READOBJ}"
            --kernarg-bytes 176 --launch-fields 33)
        list(APPEND descriptor_reference_labels cpu-assembly)
    endif()
    add_test(NAME descriptor-reference-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-04b
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:descriptor-reference-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/descriptor-reference" ${descriptor_reference_args})
    set_tests_properties(external-arguments-probe PROPERTIES FIXTURES_SETUP external-launch-declarations)
    set_tests_properties(descriptor-reference-probe PROPERTIES
        LABELS "${descriptor_reference_labels}" FIXTURES_REQUIRED external-launch-declarations)

    add_codegen_unit_test(batch-transport-test batch-transport-test.cpp MIXED)
    target_link_libraries(batch-transport-test PRIVATE register-allocation)

    add_prototype_executable(batch-transport-emission-fixture batch-transport-emission-fixture.cpp)
    target_link_libraries(batch-transport-emission-fixture PRIVATE register-allocation)
    set(batch_transport_args)
    set(batch_transport_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND batch_transport_args --assembler "${TL_LLVM_MC}" --assembly-request batch-transport
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol batch_transport_probe
            --kernarg-bytes 176 --launch-fields 33)
        list(APPEND batch_transport_labels cpu-assembly)
    endif()
    add_test(NAME batch-transport-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-05
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:batch-transport-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/batch-transport" ${batch_transport_args})
    set_tests_properties(batch-transport-probe PROPERTIES LABELS "${batch_transport_labels}")

    add_codegen_unit_test(reduction-test reduction-test.cpp MIXED)
    target_link_libraries(reduction-test PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)

    add_prototype_executable(reduction-emission-fixture reduction-emission-fixture.cpp)
    target_link_libraries(reduction-emission-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    set(reduction_probe_args)
    set(reduction_probe_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND reduction_probe_args --assembler "${TL_LLVM_MC}" --assembly-request reduction
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol reduction_probe --kernarg-bytes 176 --launch-fields 33)
        list(APPEND reduction_probe_labels cpu-assembly)
    endif()
    add_test(NAME reduction-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-07
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:reduction-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/reduction" ${reduction_probe_args})
    set_tests_properties(reduction-probe PROPERTIES LABELS "${reduction_probe_labels}")

    add_codegen_unit_test(launch-mapping-test launch-mapping-test.cpp)

    add_prototype_executable(launch-mapping-emission-fixture launch-mapping-emission-fixture.cpp)
    set(launch_mapping_args)
    set(launch_mapping_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND launch_mapping_args --assembler "${TL_LLVM_MC}" --assembly-request launch-mapping
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol launch_mapping_probe
            --kernarg-bytes 176 --launch-fields 33)
        list(APPEND launch_mapping_labels cpu-assembly)
    endif()
    add_test(NAME launch-mapping-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-08a
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:launch-mapping-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/launch-mapping" ${launch_mapping_args})
    set_tests_properties(launch-mapping-probe PROPERTIES LABELS "${launch_mapping_labels}")

    add_codegen_unit_test(stagger-traversal-test stagger-traversal-test.cpp)
    target_link_libraries(stagger-traversal-test PRIVATE register-allocation)

    add_prototype_executable(stagger-traversal-emission-fixture stagger-traversal-emission-fixture.cpp)
    target_link_libraries(stagger-traversal-emission-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    set(stagger_probe_args)
    set(stagger_probe_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND stagger_probe_args --assembler "${TL_LLVM_MC}" --assembly-request stagger-traversal
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol stagger_traversal_probe --kernarg-bytes 176 --launch-fields 33)
        list(APPEND stagger_probe_labels cpu-assembly)
    endif()
    add_test(NAME stagger-traversal-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-08b
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:stagger-traversal-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --composition-request stagger-traversal
        --composition-window prefetch.s 1545 1593
        --composition-window tail.s 2890 3080
        --output "${CMAKE_CURRENT_BINARY_DIR}/stagger-traversal" ${stagger_probe_args})
    set_tests_properties(stagger-traversal-probe PROPERTIES LABELS "${stagger_probe_labels}")

    add_codegen_unit_test(gsu-partition-test gsu-partition-test.cpp MIXED)

    add_prototype_executable(gsu-partition-emission-fixture gsu-partition-emission-fixture.cpp)
    target_link_libraries(gsu-partition-emission-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    set(gsu_partition_args)
    set(gsu_partition_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND gsu_partition_args --assembler "${TL_LLVM_MC}" --assembly-request gsu-partition
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol gsu_partition_probe --kernarg-bytes 176 --launch-fields 33)
        list(APPEND gsu_partition_labels cpu-assembly)
    endif()
    add_test(NAME gsu-partition-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-09
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:gsu-partition-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --composition-request gsu-partition
        --composition-window grid.s 1025 1193
        --composition-window read-setup.s 1194 1544
        --composition-window tail.s 2856 3080
        --output "${CMAKE_CURRENT_BINARY_DIR}/gsu-partition" ${gsu_partition_args})
    set_tests_properties(gsu-partition-probe PROPERTIES LABELS "${gsu_partition_labels}")

    add_codegen_unit_test(gsu-workspace-test gsu-workspace-test.cpp MIXED)

    add_prototype_executable(gsu-workspace-emission-fixture gsu-workspace-emission-fixture.cpp)
    target_link_libraries(gsu-workspace-emission-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    set(gsu_workspace_args)
    set(gsu_workspace_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND gsu_workspace_args --assembler "${TL_LLVM_MC}" --assembly-request gsu-workspace
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol gsu_workspace_probe --kernarg-bytes 176 --launch-fields 33)
        list(APPEND gsu_workspace_labels cpu-assembly)
    endif()
    add_test(NAME gsu-workspace-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-10
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:gsu-workspace-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/gsu-workspace" ${gsu_workspace_args})
    set_tests_properties(gsu-workspace-probe PROPERTIES LABELS "${gsu_workspace_labels}")

    add_codegen_unit_test(output-setup-test output-setup-test.cpp MIXED)

    add_prototype_executable(output-setup-emission-fixture output-setup-emission-fixture.cpp)
    target_link_libraries(output-setup-emission-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    set(output_setup_args)
    set(output_setup_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND output_setup_args --assembler "${TL_LLVM_MC}" --assembly-request output-setup
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol output_setup_probe --kernarg-bytes 176 --launch-fields 33)
        list(APPEND output_setup_labels cpu-assembly)
    endif()
    add_test(NAME output-setup-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-07a
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:output-setup-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --composition-request output-setup
        --composition-window ordinary.s 3081 3394
        --output "${CMAKE_CURRENT_BINARY_DIR}/output-setup" ${output_setup_args})
    set_tests_properties(output-setup-probe PROPERTIES LABELS "${output_setup_labels}")
    add_codegen_unit_test(beta-zero-output-test beta-zero-output-test.cpp MIXED)
    target_link_libraries(beta-zero-output-test PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)

    add_prototype_executable(beta-zero-output-emission-fixture beta-zero-output-emission-fixture.cpp)
    target_link_libraries(beta-zero-output-emission-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    set(beta_zero_output_args)
    set(beta_zero_output_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND beta_zero_output_args --assembler "${TL_LLVM_MC}" --assembly-request beta-zero-output
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol beta_zero_output_probe --kernarg-bytes 176 --launch-fields 33)
        list(APPEND beta_zero_output_labels cpu-assembly)
    endif()
    add_test(NAME beta-zero-output-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-07b
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:beta-zero-output-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/beta-zero-output" ${beta_zero_output_args})
    set_tests_properties(beta-zero-output-probe PROPERTIES LABELS "${beta_zero_output_labels}")

    add_codegen_integration_test(beta-active-output-test beta-active-output-test.cpp beta-active-output-test)
    target_link_libraries(beta-active-output-test PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)

    add_prototype_executable(beta-active-output-emission-fixture beta-active-output-emission-fixture.cpp)
    target_link_libraries(beta-active-output-emission-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    set(beta_active_output_args)
    set(beta_active_output_labels integration)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        list(APPEND beta_active_output_args --assembler "${TL_LLVM_MC}" --assembly-request beta-active-output
            --readobj "${TL_LLVM_READOBJ}" --launch-symbol beta_active_output_probe --kernarg-bytes 176 --launch-fields 33)
        list(APPEND beta_active_output_labels cpu-assembly)
    endif()
    add_test(NAME beta-active-output-probe COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-reference-spans.py" --owner TL-07c
        --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --fixture "$<TARGET_FILE:beta-active-output-emission-fixture>"
        --comparator "$<TARGET_FILE:compare-artifacts>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/beta-active-output" ${beta_active_output_args})
    set_tests_properties(beta-active-output-probe PROPERTIES LABELS "${beta_active_output_labels}")

    add_prototype_executable(k0-composition-fixture k0-composition-fixture.cpp)
    target_link_libraries(k0-composition-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        set(TL_K0_REQUEST_YAML "" CACHE FILEPATH "Original TL-02 K0 library request")
        set(TL_K0_GENERATOR_REVISION "" CACHE STRING "Product revision used to build the K0 generator")
        if(NOT EXISTS "${TL_K0_REQUEST_YAML}")
            message(FATAL_ERROR "K0 composition needs TL_K0_REQUEST_YAML")
        endif()
        set(k0_revision_arg)
        if(TL_K0_GENERATOR_REVISION)
            set(k0_revision_arg --generator-revision "${TL_K0_GENERATOR_REVISION}")
        endif()
        foreach(mode IN ITEMS composition repeatability)
            add_test(NAME k0-${mode} COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-composition.py" "${mode}"
                --generator "$<TARGET_FILE:generator>" --fixture "$<TARGET_FILE:k0-composition-fixture>"
                --comparator "$<TARGET_FILE:compare-artifacts>"
                --reference "${TL_K0_REFERENCE_ASSEMBLY}" --span-map "${TL_K0_SPAN_MAP}"
                --request-yaml "${TL_K0_REQUEST_YAML}" ${k0_revision_arg}
                --compiler "${CMAKE_CXX_COMPILER}" --compiler-id "${CMAKE_CXX_COMPILER_ID}"
                --compiler-version "${CMAKE_CXX_COMPILER_VERSION}"
                --assembler "${TL_LLVM_MC}" --readobj "${TL_LLVM_READOBJ}"
                --output-dir "${CMAKE_CURRENT_BINARY_DIR}/k0-${mode}")
            set_tests_properties(k0-${mode} PROPERTIES LABELS "integration;cpu-assembly"
                FIXTURES_REQUIRED k0-composition-map)
        endforeach()
        set_property(TEST k0-span-map APPEND PROPERTY FIXTURES_SETUP k0-composition-map)
    endif()


    if(TL_ENABLE_ASSEMBLY_CHECKS)
        if(NOT EXISTS "${TL_K0_REQUEST_YAML}" OR NOT TL_K0_GENERATOR_REVISION)
            message(FATAL_ERROR "K0 parity needs TL_K0_REQUEST_YAML and TL_K0_GENERATOR_REVISION")
        endif()
        add_test(NAME k0-exact-parity COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-exact-parity.py"
            --generator "$<TARGET_FILE:generator>" --comparator "$<TARGET_FILE:compare-artifacts>"
            --generator-revision "${TL_K0_GENERATOR_REVISION}"
            --reference "${TL_K0_REFERENCE_ASSEMBLY}" --span-map "${TL_K0_SPAN_MAP}" --request-yaml "${TL_K0_REQUEST_YAML}"
            --compiler "${CMAKE_CXX_COMPILER}" --compiler-id "${CMAKE_CXX_COMPILER_ID}"
            --compiler-version "${CMAKE_CXX_COMPILER_VERSION}"
            --assembler "${TL_LLVM_MC}" --readobj "${TL_LLVM_READOBJ}"
            --output-dir "${CMAKE_CURRENT_BINARY_DIR}/k0-exact-parity")
        set_property(TEST k0-span-map APPEND PROPERTY FIXTURES_SETUP k0-exact-map)
        set_property(TEST k0-composition APPEND PROPERTY FIXTURES_SETUP k0-exact-composition)
        set_property(TEST k0-repeatability APPEND PROPERTY FIXTURES_SETUP k0-exact-repeatability)
        set_tests_properties(k0-exact-parity PROPERTIES LABELS "integration;cpu-assembly"
            FIXTURES_REQUIRED "k0-exact-map;k0-exact-composition;k0-exact-repeatability")
    endif()

    function(add_ordinary_k0_parity profile reference_option assembler_option)
        set(reference_dir "${${reference_option}}")
        if(NOT reference_dir)
            return()
        endif()
        set(assembler "${${assembler_option}}")
        if(NOT TL_ENABLE_ASSEMBLY_CHECKS OR NOT EXISTS "${assembler}" OR IS_DIRECTORY "${assembler}")
            message(FATAL_ERROR "${profile} parity requires TL_ENABLE_ASSEMBLY_CHECKS and ${assembler_option}")
        endif()
        foreach(input IN LISTS ARGN)
            if(NOT EXISTS "${reference_dir}/${input}" OR IS_DIRECTORY "${reference_dir}/${input}")
                message(FATAL_ERROR "${reference_option} is missing ${input}")
            endif()
        endforeach()
        set(name "${profile}-exact-parity")
        add_test(NAME "${name}" COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-ordinary-parity.py"
            --profile "${profile}"
            --generator "$<TARGET_FILE:generator>"
            --comparator "$<TARGET_FILE:compare-artifacts>"
            --assembler "${assembler}"
            --reference-dir "${reference_dir}"
            --generator-revision "${TL_K0_GENERATOR_REVISION}"
            --output-dir "${CMAKE_CURRENT_BINARY_DIR}/${name}")
        set_tests_properties("${name}" PROPERTIES LABELS "integration;application;cpu-assembly")
    endfunction()

    set(TL_K0_32X16_REFERENCE_DIR "" CACHE PATH "Retained TL-18 S3 32x16 K0 reference directory")
    set(TL_K0_32X16_LLVM_MC "" CACHE FILEPATH "Pinned AMD LLVM 22 assembler for the TL-18 S3 object")
    add_ordinary_k0_parity(k0-32x16 TL_K0_32X16_REFERENCE_DIR TL_K0_32X16_LLVM_MC
        32x16.yaml 32x16.s 32x16.o)

    set(TL_K0_GFX942_REFERENCE_DIR "" CACHE PATH "Retained gfx942 ordinary K0 reference directory")
    set(TL_K0_GFX942_LLVM_MC "" CACHE FILEPATH "Pinned AMD LLVM 22 assembler for the gfx942 K0 object")
    add_ordinary_k0_parity(k0-gfx942 TL_K0_GFX942_REFERENCE_DIR TL_K0_GFX942_LLVM_MC
        HSS_BH_Bias.yaml kernel.s kernel.o)

    set(TL_K0_GFX942_NT_REFERENCE_DIR "" CACHE PATH "Retained gfx942 K0 reference with non-temporal D stores")
    add_ordinary_k0_parity(k0-gfx942-nt-d TL_K0_GFX942_NT_REFERENCE_DIR TL_K0_GFX942_LLVM_MC
        HSS_BH_Bias.yaml kernel.s kernel.o)

    set(TL_K0_GFX90A_REFERENCE_DIR "" CACHE PATH "Retained ordinary gfx90a K0 reference")
    set(TL_K0_GFX90A_LLVM_MC "" CACHE FILEPATH "Pinned AMD LLVM 22 assembler for the gfx90a K0 object")
    add_ordinary_k0_parity(k0-gfx90a TL_K0_GFX90A_REFERENCE_DIR TL_K0_GFX90A_LLVM_MC HSS.yaml kernel.s kernel.o)

    set(TL_K1_REFERENCE_DIR "" CACHE PATH "Pinned grouped K1 capture directory for the TL-16 checks")
    if(TL_ENABLE_ASSEMBLY_CHECKS AND TL_K1_REFERENCE_DIR)
        foreach(input IN ITEMS capture.json kernel.s solution.yaml)
            if(NOT EXISTS "${TL_K1_REFERENCE_DIR}/${input}")
                message(FATAL_ERROR "TL_K1_REFERENCE_DIR is missing ${input}")
            endif()
        endforeach()
        add_prototype_executable(k0-k1-repeatability-fixture k0-k1-repeatability-fixture.cpp)
        target_link_libraries(k0-k1-repeatability-fixture PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)
        set(k1_args
            --generator "$<TARGET_FILE:generator>" --comparator "$<TARGET_FILE:compare-artifacts>"
            --generator-revision "${TL_K0_GENERATOR_REVISION}"
            --k0-reference "${TL_K0_REFERENCE_ASSEMBLY}" --k1-reference-dir "${TL_K1_REFERENCE_DIR}"
            --compiler "${CMAKE_CXX_COMPILER}" --compiler-id "${CMAKE_CXX_COMPILER_ID}"
            --compiler-version "${CMAKE_CXX_COMPILER_VERSION}"
            --assembler "${TL_LLVM_MC}" --readobj "${TL_LLVM_READOBJ}")
        add_test(NAME k1-exact-parity COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k1.py" parity ${k1_args}
            --output-dir "${CMAKE_CURRENT_BINARY_DIR}/k1-exact-parity")
        add_test(NAME k0-k1-repeatability COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k1.py" repeatability ${k1_args}
            --fixture "$<TARGET_FILE:k0-k1-repeatability-fixture>"
            --output-dir "${CMAKE_CURRENT_BINARY_DIR}/k0-k1-repeatability")
        set_tests_properties(k1-exact-parity PROPERTIES LABELS "integration;cpu-assembly"
            FIXTURES_SETUP k1-parity)
        set_tests_properties(k0-k1-repeatability PROPERTIES LABELS "integration;cpu-assembly"
            FIXTURES_REQUIRED "k0-exact-audits;k1-parity")
    endif()

    option(TL_ENABLE_CODE_OBJECT_CONTRACT "Run the gfx950 product build contract" OFF)
    if(TL_ENABLE_CODE_OBJECT_CONTRACT)
        foreach(input IN ITEMS PYTHON CLANG READOBJ K0_SOURCE HELPER)
            set(TL_CODE_OBJECT_${input} "" CACHE FILEPATH "Pinned gfx950 build contract input: ${input}")
            if(NOT EXISTS "${TL_CODE_OBJECT_${input}}")
                message(FATAL_ERROR "Set TL_CODE_OBJECT_${input} for code-object-build-contract")
            endif()
        endforeach()
        add_test(NAME code-object-build-contract COMMAND "${TL_CODE_OBJECT_PYTHON}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-code-object-build.py"
            --python-source "${CMAKE_CURRENT_SOURCE_DIR}/../tensilelite"
            --source "${TL_CODE_OBJECT_K0_SOURCE}" --helper "${TL_CODE_OBJECT_HELPER}"
            --clang "${TL_CODE_OBJECT_CLANG}" --readobj "${TL_CODE_OBJECT_READOBJ}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/code-object-build-contract")
        set_tests_properties(code-object-build-contract PROPERTIES LABELS "integration;cpu-assembly")
    endif()

    option(TL_ENABLE_SOLUTION_RECORD_CONTRACT "Run the gfx950 library record contract" OFF)
    if(TL_ENABLE_SOLUTION_RECORD_CONTRACT)
        foreach(input IN ITEMS PYTHON EXPORT SHARD OBJECT)
            set(TL_SOLUTION_RECORD_${input} "" CACHE FILEPATH "Pinned library record input: ${input}")
            if(NOT EXISTS "${TL_SOLUTION_RECORD_${input}}")
                message(FATAL_ERROR "Set TL_SOLUTION_RECORD_${input} for solution-library-record-contract")
            endif()
        endforeach()
        add_test(NAME solution-library-record-contract COMMAND "${TL_SOLUTION_RECORD_PYTHON}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-solution-records.py"
            --python-source "${CMAKE_CURRENT_SOURCE_DIR}/../tensilelite"
            --export "${TL_SOLUTION_RECORD_EXPORT}" --shard "${TL_SOLUTION_RECORD_SHARD}"
            --object "${TL_SOLUTION_RECORD_OBJECT}"
            --receipt "${CMAKE_CURRENT_BINARY_DIR}/solution-library-record-contract/receipt.json")
        set_tests_properties(solution-library-record-contract PROPERTIES LABELS integration)
    endif()

    option(TL_ENABLE_TUNING_JIT_CONTRACT "Exercise independent tuning and compilation on CPU" OFF)
    if(TL_ENABLE_TUNING_JIT_CONTRACT)
        foreach(input IN ITEMS PYTHON LOGIC HELPER CLANG READOBJ)
            set(TL_TUNING_JIT_${input} "" CACHE FILEPATH "Pinned tuning and JIT input: ${input}")
            if(NOT EXISTS "${TL_TUNING_JIT_${input}}")
                message(FATAL_ERROR "Set TL_TUNING_JIT_${input} for tuning-jit-consumers")
            endif()
        endforeach()
        set(TL_TUNING_JIT_GENERATOR "$<TARGET_FILE:generator>" CACHE STRING "Generator executable")
        add_test(NAME tuning-jit-consumers COMMAND "${TL_TUNING_JIT_PYTHON}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-tuning-jit.py"
            --python-source "${CMAKE_CURRENT_SOURCE_DIR}/../tensilelite"
            --logic "${TL_TUNING_JIT_LOGIC}" --helper "${TL_TUNING_JIT_HELPER}"
            --clang "${TL_TUNING_JIT_CLANG}" --readobj "${TL_TUNING_JIT_READOBJ}"
            --generator "${TL_TUNING_JIT_GENERATOR}"
            --receipt "${CMAKE_CURRENT_BINARY_DIR}/tuning-jit-consumers/receipt.json")
        set_tests_properties(tuning-jit-consumers PROPERTIES LABELS "integration;cpu-assembly")
    endif()

    add_codegen_integration_test(argument-route-audit-test argument-route-audit-test.cpp argument-route-audit-test)
    target_link_libraries(argument-route-audit-test PRIVATE register-allocation)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME argument-route-audit-probe COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-audit.py"
            --generator "$<TARGET_FILE:generator>" --comparator "$<TARGET_FILE:compare-artifacts>"
            --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/argument-route-audit"
            --interval 13 29 --interval 46 244 --interval 376 490 --interval 556 564
            --interval 720 803 --interval 804 820 --interval 935 941 --interval 994 994
            --interval 1594 1699)
        set_property(TEST k0-exact-parity APPEND PROPERTY FIXTURES_SETUP k0-exact-audits)
        set_tests_properties(argument-route-audit-probe PROPERTIES LABELS integration
            FIXTURES_REQUIRED k0-exact-audits)
    endif()

    add_codegen_integration_test(batch-split-audit-test batch-split-audit-test.cpp batch-split-audit-test)
    target_link_libraries(batch-split-audit-test PRIVATE register-allocation)

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME batch-split-audit-probe COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-audit.py"
            --generator "$<TARGET_FILE:generator>" --comparator "$<TARGET_FILE:compare-artifacts>"
            --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/batch-split-audit"
            --interval 1006 1014 --interval 1015 1019 --interval 1025 1080
            --interval 1194 1222 --interval 1223 1257 --interval 1258 1312
            --interval 1313 1347 --interval 1348 1428 --interval 1429 1442
            --interval 1443 1471 --interval 1594 1699 --interval 1700 1724
            --interval 2856 2889 --interval 3153 3319)
        set_tests_properties(batch-split-audit-probe PROPERTIES LABELS integration
            FIXTURES_REQUIRED k0-exact-audits)
    endif()

    add_codegen_integration_test(epilogue-audit-test epilogue-audit-test.cpp epilogue-audit-test)
    target_link_libraries(epilogue-audit-test PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME epilogue-audit-probe COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-audit.py"
            --generator "$<TARGET_FILE:generator>" --comparator "$<TARGET_FILE:compare-artifacts>"
            --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/epilogue-audit"
            --interval 2133 2792 --interval 3081 3152 --interval 3320 3394
            --interval 3395 4765 --interval 4766 6362)
        set_tests_properties(epilogue-audit-probe PROPERTIES LABELS integration
            FIXTURES_REQUIRED k0-exact-audits)
    endif()

    add_codegen_integration_test(edge-tail-audit-test edge-tail-audit-test.cpp edge-tail-audit-test)
    target_link_libraries(edge-tail-audit-test PRIVATE compute-probe-builder probe-planning register-allocation split-traversal)

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME edge-tail-audit-probe COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-audit.py"
            --generator "$<TARGET_FILE:generator>" --comparator "$<TARGET_FILE:compare-artifacts>"
            --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/edge-tail-audit"
            --interval 935 941 --interval 942 993 --interval 1025 1080 --interval 1443 1471
            --interval 1545 1564 --interval 1592 1593 --interval 1725 1825 --interval 1985 2132
            --interval 2793 2855 --interval 2856 2889 --interval 2890 2893 --interval 2894 2943 --interval 2944 3080
            --interval 3081 3152 --interval 3153 3319 --interval 3320 3394
            --interval 3395 4765 --interval 4766 6362)
        set_tests_properties(edge-tail-audit-probe PROPERTIES LABELS integration
            FIXTURES_REQUIRED k0-exact-audits)
    endif()

    add_codegen_integration_test(combined-feature-audit-test combined-feature-audit-test.cpp combined-feature-audit-test)
    target_link_libraries(combined-feature-audit-test PRIVATE register-allocation split-traversal)

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME combined-feature-audit-probe COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/check-k0-audit.py"
            --generator "$<TARGET_FILE:generator>" --comparator "$<TARGET_FILE:compare-artifacts>"
            --span-map "${TL_K0_SPAN_MAP}" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/combined-feature-audit"
            --interval 1006 1014 --interval 1015 1019 --interval 1025 1080
            --interval 1081 1193 --interval 1194 1222 --interval 1223 1257
            --interval 1258 1312 --interval 1313 1347 --interval 1348 1428
            --interval 1429 1442 --interval 1443 1471 --interval 1472 1544
            --interval 1545 1564 --interval 1594 1699 --interval 1700 1724
            --interval 2856 2889 --interval 2890 2893 --interval 3081 3152
            --interval 3153 3319 --interval 3320 3394)
        set_tests_properties(combined-feature-audit-probe PROPERTIES LABELS integration
            FIXTURES_REQUIRED k0-exact-audits)
    endif()

endif()

option(TL_ENABLE_PYTHON_BINDING "Build the private TensileLite probe package" OFF)
if(TL_ENABLE_PYTHON_BINDING)
    add_subdirectory(python)
endif()

if(TL_ENABLE_UNIT_COVERAGE)
    get_property(source_roles GLOBAL PROPERTY TL_COVERAGE_SOURCE_ROLES)
    string(JOIN "" source_roles ${source_roles})
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/coverage-source-roles.tsv"
        CONTENT "${source_roles}")
    get_property(profile_sources GLOBAL PROPERTY TL_COVERAGE_UNIT_PROFILE_SOURCES)
    # Object libraries shared with isolated test executables.
    string(JOIN "" profile_sources ${profile_sources}
        "register-allocation.cpp\n" "probe-planning.cpp\n" "probe.cpp\n"
        "src/tensilelite/kernel/launch/split-traversal.cpp\n")
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/coverage-unit-profile-sources.txt"
        CONTENT "${profile_sources}")
endif()
