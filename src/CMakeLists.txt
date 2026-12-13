add_library(forgecore STATIC
    support/source.cpp
    support/diagnostics.cpp
    support/suggest.cpp
    lexer/token.cpp
    lexer/lexer.cpp
    ast/type.cpp
    ast/dump.cpp
    parser/parser.cpp
    semantic/analyzer.cpp
    ir/ir.cpp
    ir/analysis.cpp
    ir/verifier.cpp
    ir/irgen.cpp
    optimizer/utils.cpp
    optimizer/mem2reg.cpp
    optimizer/constant_folding.cpp
    optimizer/dce.cpp
    optimizer/simplify_cfg.cpp
    optimizer/constant_propagation.cpp
    optimizer/cse.cpp
    optimizer/algebraic.cpp
    optimizer/pass_manager.cpp
    backend/machine.cpp
    backend/isel.cpp
    backend/liveness.cpp
    backend/linear_scan.cpp
    backend/graph_coloring.cpp
    backend/regalloc.cpp
    backend/emitter.cpp
    backend/codegen.cpp
    driver/compiler.cpp
)
target_include_directories(forgecore PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(forgecore PUBLIC forge_options)

# The runtime is plain C and is linked into compiled Forge programs, so it is
# built without the compiler's sanitizer and warning options.
add_library(forgert STATIC ${PROJECT_SOURCE_DIR}/runtime/forge_rt.c)
target_compile_options(forgert PRIVATE -O2 -Wall -Wextra)
set_target_properties(forgert PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

add_executable(forge cli/main.cpp)
target_link_libraries(forge PRIVATE forgecore)
target_compile_definitions(forge PRIVATE FORGE_VERSION="${PROJECT_VERSION}")
set_target_properties(forge PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
add_dependencies(forge forgert)

include(GNUInstallDirs)
install(TARGETS forge RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS forgert ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/forge)
