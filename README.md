# ForgeCC

A compiler for **Forge**, a small statically typed language, written from scratch in C++20. It has its own frontend, SSA intermediate representation, optimization passes, register allocators and x86-64 code generator. It does not use LLVM.

> **Status: early development.** The table below lists only what builds and passes tests.

## Contents

- [The language](#the-language)
- [Compiler pipeline](#compiler-pipeline)
- [Status](#status)
- [Building](#building)
- [Repository layout](#repository-layout)
- [Documentation](#documentation)

## The language

```rust
fn fibonacci(n: i64) -> i64 {
    if n <= 1 {
        return n;
    }
    return fibonacci(n - 1) + fibonacci(n - 2);
}

fn main() -> i64 {
    let result: i64 = fibonacci(10);
    print(result);
    return 0;
}
```

The full specification is in [docs/LANGUAGE.md](docs/LANGUAGE.md). It describes the target language; not all of it is implemented yet.

## Compiler pipeline

```mermaid
flowchart LR
    A[.fg source] --> B[Lexer] --> C[Parser] --> D[Semantic analysis]
    D --> E[IR generation] --> F[SSA construction] --> G[Optimization passes]
    G --> H[Instruction selection] --> I[Register allocation] --> J[x86-64 assembly]
    J --> K[cc: assemble and link] --> L[Native executable]
```

## Status

| Component | State |
|---|---|
| Source management and diagnostics | Done |
| Lexer | Done |
| Parser and AST (with error recovery) | Done |
| Semantic analysis (types, scopes, mutability, missing returns) | Done |
| IR, CFG, SSA, verifier | Planned |
| Optimization passes (`-O1`, `-O2`) | Planned |
| x86-64 backend | Planned |
| Register allocation (linear scan, graph colouring) | Planned |
| `forge` command-line driver | Planned |
| Benchmarks against GCC and Clang | Planned |
| Pointers, structs | Later milestone |

## Building

**Requirements:** Linux x86-64, CMake 3.20+, GCC 13+ or Clang 18+, GoogleTest.

```bash
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

On Windows or macOS, run the same steps in the development container (needs Docker):

```bash
scripts/dev.sh
```

| CMake option | Default | Meaning |
|---|---|---|
| `FORGE_BUILD_TESTS` | `ON` | Build the test suite |
| `FORGE_WERROR` | `ON` | Treat warnings as errors |
| `FORGE_SANITIZE` | empty | For example `address,undefined` |

## Repository layout

```text
include/forge/   public headers, one directory per compiler stage
src/             implementation
runtime/         C runtime linked into compiled programs
tests/           GoogleTest suites and Forge test programs
examples/        sample programs
benchmarks/      comparison harness
docs/            language specification and notes
```

## Documentation

- [Language specification](docs/LANGUAGE.md)
- [Design decisions](DESIGN.md)
- [Progress](PROGRESS.md)

## Related project

[HeapForge](https://github.com/Kanavpreet-Singh/HeapForge), a memory allocator written from scratch.

## License

[MIT](LICENSE)
