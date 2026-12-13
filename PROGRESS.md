# Progress

Only items that build and have passing tests are marked done.

## Phase 1: Foundation
- [x] Repository layout, CMake, CI, development container
- [x] Language specification and design notes

## Phase 2: Frontend
- [x] Source manager and diagnostics
- [x] Lexer
- [x] AST and parser
- [x] Semantic analysis

## Phase 3: IR and optimization
- [x] IR, CFG, verifier
- [x] SSA construction
- [x] Optimization passes and `-O0/-O1/-O2` pipelines

## Phase 4: Backend
- [ ] Instruction selection
- [ ] Liveness, linear scan, spilling
- [ ] Graph-colouring allocator
- [ ] Assembly emission and CLI
- [ ] End-to-end tests

## Phase 8: Benchmarks and documentation
- [ ] Comparison against GCC and Clang
- [ ] Architecture documentation

## Later milestones
- [ ] Pointers
- [ ] Structs
