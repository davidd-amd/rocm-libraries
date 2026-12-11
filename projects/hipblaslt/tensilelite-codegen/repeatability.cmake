add_prototype_executable(primitive-repeatability primitive-repeatability.cpp)
target_link_libraries(primitive-repeatability PRIVATE compute-probe-builder register-allocation)
add_test(NAME primitive-repeatability COMMAND primitive-repeatability)
set_tests_properties(primitive-repeatability PROPERTIES LABELS unit)

if(TL_ENABLE_ASSEMBLY_CHECKS)
    add_test(NAME probe-repeatability COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_LIST_DIR}/test_probe_repeatability.py"
        "$<TARGET_FILE:generator>" "${TL_LLVM_MC}" "${CMAKE_CURRENT_BINARY_DIR}/repeatability")
    set_tests_properties(probe-repeatability PROPERTIES LABELS integration)
endif()
