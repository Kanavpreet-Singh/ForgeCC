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
)
target_include_directories(forgecore PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(forgecore PUBLIC forge_options)
