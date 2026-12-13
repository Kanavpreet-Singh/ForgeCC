# Progress

Only items that build and have passing tests are marked done.

## Done
- [x] Repository layout, CMake, CI, development container
- [x] Source manager and diagnostics
- [x] Lexer, parser with error recovery, AST
- [x] Semantic analysis
- [x] IR, CFG, verifier, SSA construction
- [x] Optimization passes and `-O0/-O1/-O2` pipelines
- [x] Instruction selection, liveness, spilling
- [x] Linear scan and graph-colouring allocators
- [x] Assembly emission, runtime, `forge` CLI
- [x] End-to-end, differential and allocator tests; sanitizer runs
- [x] Comparison against GCC and Clang
- [x] Language, architecture and benchmark documentation

## Pending
- [ ] Pointers
- [ ] Structs
- [ ] Inlining and loop optimizations
- [ ] Coalescing in the graph-colouring allocator
- [ ] Splitting live intervals in linear scan
- [ ] Debug information
