find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(forge_tests
    diagnostics_test.cpp
    lexer_test.cpp
    parser_test.cpp
    semantic_test.cpp
    ir_test.cpp
    optimizer_test.cpp
    regalloc_test.cpp
)
target_link_libraries(forge_tests PRIVATE forgecore GTest::gtest_main)
gtest_discover_tests(forge_tests)

add_executable(forge_e2e_tests e2e_test.cpp)
target_link_libraries(forge_e2e_tests PRIVATE forge_options GTest::gtest_main)
target_compile_definitions(forge_e2e_tests PRIVATE
    FORGE_BINARY="$<TARGET_FILE:forge>"
    FORGE_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
add_dependencies(forge_e2e_tests forge)
gtest_discover_tests(forge_e2e_tests DISCOVERY_MODE PRE_TEST)
