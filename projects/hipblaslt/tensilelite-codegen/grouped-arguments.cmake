add_prototype_executable(grouped-arguments-test grouped-arguments-test.cpp)
target_link_libraries(grouped-arguments-test PRIVATE register-allocation)
add_test(NAME grouped-arguments-test COMMAND grouped-arguments-test)
set_tests_properties(grouped-arguments-test PROPERTIES LABELS unit)
if(TL_ENABLE_ASSEMBLY_CHECKS)
    add_test(NAME grouped-arguments-probe COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_LIST_DIR}/test_grouped_arguments.py" "$<TARGET_FILE:grouped-arguments-test>"
        "${TL_LLVM_MC}" "${fixture_dir}/k0-span-map.json" "${CMAKE_CURRENT_BINARY_DIR}/grouped-arguments")
    set_tests_properties(grouped-arguments-probe PROPERTIES LABELS "integration;cpu-assembly")
endif()
