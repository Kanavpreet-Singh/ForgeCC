# Design decisions

Each entry records a choice, why it was made, and what it costs.

## D1. C++20, GCC 13+ / Clang 18+, Linux x86-64
C++20 is fully usable on the compilers in Ubuntu 24.04, which C++23 is not. The backend targets the System V AMD64 ABI only. Windows and macOS hosts use the container in `docker/`.

## D2. Own the whole middle and back end
No LLVM. ForgeCC lowers to its own IR, optimizes it, allocates registers and prints GNU assembly. The system `cc` is used only to assemble and link.

## D3. A small C runtime
`print` and runtime traps are implemented in `runtime/` as a static library linked into every Forge program. Writing number formatting in assembly would add volume without saying anything about compiler design. Generated programs depend only on libc.

## D4. Locals start in memory, then are promoted to SSA
IR generation gives every local a stack slot accessed with `load`/`store`. A separate pass (`mem2reg`, Cytron et al.) promotes scalar slots to SSA values. IR generation stays simple, and SSA construction is testable on its own. At `-O0` the promotion is skipped.

## D5. Two register allocators behind one interface
Linear scan is the default. Graph colouring (Chaitin-Briggs) is selectable, so the two can be compared on the same input.

## D6. Diagnostics carry byte spans
Every token, AST node and IR instruction that can fail keeps a `SourceSpan`. Line and column are computed only when a diagnostic is rendered.
