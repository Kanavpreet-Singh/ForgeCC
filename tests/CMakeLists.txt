find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(forge_tests
    diagnostics_test.cpp
    lexer_test.cpp
    parser_test.cpp
    semantic_test.cpp
    ir_test.cpp
    optimizer_test.cpp
)
target_link_libraries(forge_tests PRIVATE forgecore GTest::gtest_main)
gtest_discover_tests(forge_tests)
