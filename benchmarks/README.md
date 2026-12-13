# Benchmarks

Compares ForgeCC with GCC and Clang on five workloads written twice, once in Forge and once in C.

| Workload | Stresses |
|---|---|
| `fib` | Recursive calls |
| `sieve` | Array writes, nested loops |
| `matmul` | `f64` arithmetic, array indexing |
| `collatz` | Integer division and branches |
| `pressure` | More live variables than registers |

## Running

```bash
scripts/dev.sh 'cmake -S . -B /build -G Ninja && cmake --build /build && python3 benchmarks/run.py --forge /build/bin/forge'
```

Results go to [results/RESULTS.md](results/RESULTS.md) and `results/results.json`.

## Method

- Every toolchain must print the same output for a workload, otherwise the script stops.
- Run time is wall clock of the whole process: median of 10 runs after one warm-up, with the range shown.
- Compile time is the median of 5 full compile-and-link runs.
- C is built with `-fwrapv`, so signed overflow wraps as it does in Forge.
- "Asm instructions" counts instruction lines in the assembly for the program only, not the runtime.

## Read the numbers with care

- The comparison is not like for like: Forge checks array bounds and division operands, C does not.
- `fib`, `sieve`, `matmul` and `pressure` finish in under 100 ms. Process start-up and scheduling noise are a visible share of that; differences of a few milliseconds mean nothing.
- The recorded run used Docker on a laptop under WSL2, with no CPU pinning or frequency control.
- Five small programs say little about general performance.

## What the results have shown

- The first run had `forge -O2` slower than `gcc -O0` on `collatz`, because `n % 2` and `n / 2` used `idiv`. Adding shift sequences for powers of two took it from about 2100 ms to about 800 ms.
- Graph colouring spills less than linear scan on `pressure` and runs it faster.
- `mem2reg` alone can raise register pressure: `pressure` spills more at `-O1` than at `-O0`.
- `gcc -O2` and `clang -O2` remain far ahead on most workloads. Inlining and loop optimizations are the main things ForgeCC lacks.
