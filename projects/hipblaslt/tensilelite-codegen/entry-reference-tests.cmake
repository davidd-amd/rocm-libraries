add_prototype_executable(reference-renderer-test reference-renderer-test.cpp)
add_test(NAME reference-renderer-test COMMAND reference-renderer-test)
set_tests_properties(reference-renderer-test PROPERTIES LABELS unit)

function(add_mapped_region_check name owner)
    add_prototype_executable(${name} "${name}.cpp")
    if(NOT DEFINED fixture_dir)
        set(fixture_dir "${span_map_dir}")
    endif()
    add_test(NAME ${name} COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-mapped-regions.py"
        --program "$<TARGET_FILE:${name}>" --reference "${TL_K0_REFERENCE_ASSEMBLY}"
        --map "${fixture_dir}/k0-span-map.json" --owner "${owner}" ${ARGN})
    set_tests_properties(${name} PROPERTIES LABELS integration)
endfunction()

add_mapped_region_check(reference-renderer-probe TL-14d)
