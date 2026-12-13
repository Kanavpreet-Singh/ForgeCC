# ForgeCC

A compiler for **Forge**, a small statically typed language, written from scratch in C++20. It has its own frontend, SSA intermediate representation, optimization passes, register allocators and x86-64 code generator. It does not use LLVM.

> **Status:** the pipeline is complete from source to native executable for the language described below. Pointers and structs are not implemented yet.

## Contents

- [The language](#the-language)
- [Using forge](#using-forge)
- [Diagnostics](#diagnostics)
- [Compiler pipeline](#compiler-pipeline)
- [Status](#status)
- [Testing](#testing)
- [Benchmarks](#benchmarks)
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

Statically typed with no implicit conversions: `i64`, `f64`, `bool` and fixed-size arrays; `let` / `let mut`; `if` as an expression; `while`, `for` over ranges, `break`, `continue`; functions and recursion; checked array indexing. The specification is in [docs/LANGUAGE.md](docs/LANGUAGE.md).

## Using forge

```bash
forge run program.fg                      # build and execute
forge compile program.fg -O2 -o program   # build a native executable
forge check program.fg                    # diagnostics only
forge emit-ir program.fg -O2              # inspect the IR
forge emit-asm program.fg                 # inspect the assembly
forge compile program.fg --dump-ast
forge compile program.fg --dump-cfg       # Graphviz
forge compile program.fg -O2 --print-after-all
forge compile program.fg --regalloc=graph --stats
```

Exit status: 0 success, 1 errors in the program, 2 bad usage, 3 toolchain failure. `forge run` exits with the program's status.

A loop, before and after optimization:

```text
-O0                                   -O2
bb1:                                  bb1:
  %3 = load.i64 %2                      %13 = phi.i64 [0, bb0], [%10, bb2]
  %4 = cmp.lt.bool %3, 4                %12 = phi.i64 [0, bb0], [%8, bb2]
  condbr %4, bb2, bb4                   %4 = cmp.lt.bool %13, 4
bb2:                                    condbr %4, bb2, bb3
  %5 = load.i64 %1                    bb2:
  %6 = load.i64 %2                      %7 = shl.i64 %13, 3
  %7 = mul.i64 %6, 8                    %8 = add.i64 %12, %7
  %8 = add.i64 %5, %7                   %10 = add.i64 %13, 1
  store %1, %8                          br bb1
  br bb3
```

## Diagnostics

```text
error[E0021]: undefined variable `reslt`
  --> demo.fg:3:12
  |
3 |     return reslt + 5;
  |            ^^^^^ not found in this scope

help: did you mean `result`?
```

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
| Lexer, parser with error recovery, AST | Done |
| Semantic analysis | Done |
| IR, CFG, SSA construction, verifier | Done |
| Optimization passes and `-O0` / `-O1` / `-O2` | Done |
| x86-64 backend, System V ABI | Done |
| Register allocation: linear scan and graph colouring | Done |
| `forge` command-line driver | Done |
| Benchmarks against GCC and Clang | Done |
| Pointers, structs | Not implemented |

## Testing

- Unit tests for each stage, with the IR verified after every optimization pass.
- An independent interference check on the output of both register allocators.
- A corpus of runnable programs, including runtime traps, each run at all six combinations of optimization level and allocator.
- Differential testing: randomly generated programs must print the same output in every configuration. Set `FORGE_FUZZ_SEEDS` for longer runs.
- CI builds with GCC and Clang, and runs the suite under AddressSanitizer and UndefinedBehaviorSanitizer.

## Benchmarks

Median run time in milliseconds, from [the full report](benchmarks/results/RESULTS.md) (Intel Core Ultra 5 125H, Docker on WSL2):

| Workload | forge -O0 | forge -O2 | forge -O2 graph | gcc -O0 | gcc -O2 | clang -O2 |
|---|---:|---:|---:|---:|---:|---:|
| collatz | 2350.9 | 800.7 | 778.5 | 833.8 | 477.3 | 311.3 |
| fib | 66.9 | 62.9 | 65.7 | 80.0 | 16.9 | 25.9 |
| matmul | 22.7 | 20.2 | 12.6 | 19.6 | 3.3 | 4.9 |
| pressure | 37.9 | 39.3 | 26.9 | 27.3 | 16.9 | 40.4 |
| sieve | 47.9 | 37.4 | 42.3 | 50.5 | 20.7 | 20.5 |

Forge performs bounds and division checks that C does not, and most of these workloads are short enough for noise to matter. See [methodology and caveats](benchmarks/README.md). In short: ForgeCC is well behind `-O2` builds of GCC and Clang.

## Building

**Requirements:** Linux x86-64, CMake 3.20+, GCC 13+ or Clang 18+, GoogleTest, and `cc` on the path to assemble and link.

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
tests/           unit, end-to-end and differential tests
examples/        sample programs
benchmarks/      comparison harness
docs/            language specification and notes
```

## Documentation

- [Language specification](docs/LANGUAGE.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Benchmarks](benchmarks/README.md)
- [Design decisions](DESIGN.md)
- [Progress](PROGRESS.md)

## Related project

[HeapForge](https://github.com/Kanavpreet-Singh/HeapForge), a memory allocator written from scratch.

## License

[MIT](LICENSE)
