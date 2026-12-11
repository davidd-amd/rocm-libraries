add_prototype_executable(descriptor-reference-test descriptor-reference-test.cpp)
add_test(NAME descriptor-reference-test COMMAND descriptor-reference-test)
set_tests_properties(descriptor-reference-test PROPERTIES LABELS unit)

add_prototype_executable(descriptor-reference-probe descriptor-reference-probe.cpp)
if(TL_ENABLE_ASSEMBLY_CHECKS)
    add_test(NAME descriptor-reference-probe COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_LIST_DIR}/test_descriptor_reference.py"
        --program "$<TARGET_FILE:descriptor-reference-probe>"
        --symbol-input "${fixture_dir}/k0-reference-symbol.json"
        --span-map "${fixture_dir}/k0-span-map.json"
        --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
        --external-provider "$<TARGET_FILE:external-arguments-probe>"
        --output "${CMAKE_CURRENT_BINARY_DIR}/descriptor-reference")
    set_tests_properties(descriptor-reference-probe PROPERTIES LABELS "integration;cpu-assembly")
endif()
