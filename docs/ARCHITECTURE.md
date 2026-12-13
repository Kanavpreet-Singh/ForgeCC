# Architecture

## Pipeline

```mermaid
flowchart TD
    S[.fg source] --> L[lexer]
    L -->|tokens| P[parser]
    P -->|AST| A[semantic analysis]
    A -->|typed AST| G[IR generation]
    G -->|IR with stack slots| M[mem2reg]
    M -->|SSA IR| O[optimization passes]
    O --> V[verifier]
    V --> I[instruction selection]
    I -->|machine IR, virtual registers| R[register allocation]
    R -->|machine IR, physical registers| E[emitter]
    E -->|GNU assembly| C[cc] --> X[executable]
    RT[libforgert.a] --> C
```

| Directory | Responsibility |
|---|---|
| `support` | Source files, spans, diagnostics, spelling suggestions |
| `lexer`, `parser`, `ast` | Text to syntax tree |
| `semantic` | Names, types, mutability, missing returns |
| `ir` | Instructions, dominators, lowering, verifier |
| `optimizer` | One file per pass, plus the pass manager |
| `backend` | Instruction selection, liveness, allocators, emitter |
| `driver`, `cli` | Pipeline glue and the `forge` command |

Dependencies point downwards only: the IR knows nothing about x86-64, and passes know nothing about the syntax tree.

## Frontend

The lexer and parser are handwritten. Binary operators use precedence climbing over a single table. After a syntax error the parser skips to the next statement boundary and continues, so one run reports several errors. Recursion depth is bounded so hostile input cannot overflow the stack.

Semantic analysis resolves every name to an index into its function's local table, so later stages never look names up again. A `Never` type marks code that cannot fall through (`return`, `break`, `while true` without `break`). That one rule covers both missing-return detection and the typing of `if` branches that return early.

## Intermediate representation

Three-address code in basic blocks. Every instruction that produces a value defines a new register, and mutable variables are memory (`alloca`, `load`, `store`):

```text
bb1:
  %3 = load.i64 %2
  %4 = cmp.lt.bool %3, 4
  condbr %4, bb2, bb4
```

`mem2reg` then builds SSA form: phi nodes are placed at the iterated dominance frontier of each variable's stores, and a walk of the dominator tree renames uses. Dominators come from the Cooper-Harvey-Kennedy algorithm.

The verifier checks terminators, phi placement and inputs, single definition, that definitions dominate uses, and operand types. The tests run it after every pass.

## Optimization passes

| Pass | What it does | O1 | O2 |
|---|---|:-:|:-:|
| `mem2reg` | Promote scalar slots to SSA values | yes | yes |
| constant folding | Evaluate instructions with constant operands | yes | yes |
| dead code elimination | Mark from side effects, sweep the rest, including dead phi cycles | yes | yes |
| CFG simplification | Fold branches, remove trivial phis and empty blocks, merge chains | yes | yes |
| constant propagation | Sparse conditional: finds constants through phis, ignoring dead edges | | yes |
| algebraic simplification | Identities; multiply, divide and remainder by powers of two become shifts | | yes |
| common subexpression elimination | Reuse an identical computation from a dominating block | | yes |
| unreachable block elimination | Drop blocks with no path from the entry | | yes |

At `-O2` the passes repeat until nothing changes, with a bound of eight rounds.

Rules that keep optimized programs behaving like unoptimized ones:

- Operations that trap (`/ 0`, `MIN / -1`, failed bounds checks) are never folded away or deleted.
- `f64` identities are limited to those valid for NaN, infinities and signed zero.
- Constant folding reproduces the hardware: integers wrap, shift counts are masked, out-of-range float-to-int gives `i64::MIN`.

## Backend

**Instruction selection** maps each IR instruction to x86-64, keeping virtual registers. Phi nodes become copies on incoming edges; critical edges are split first, and cyclic copies are broken with a temporary. A comparison used only by the following branch is fused into `cmp` + `jcc`.

**Calling convention** is System V AMD64: six integer and eight float arguments in registers, the rest on the stack. All XMM registers are caller-saved, so a float live across a call is spilled.

**Liveness** is solved over the machine CFG for physical and virtual registers together. Fixed uses (`idiv`, shift counts, arguments, call clobbers) are just live ranges of physical registers, so both allocators respect them without special cases.

**Register allocation.** `r10`, `r11`, `xmm14` and `xmm15` are reserved for spill traffic, so spill code never needs a second allocation round.

| | Linear scan | Graph colouring |
|---|---|---|
| Model | One interval per value (hull of its live range) | Exact interference graph |
| Spill choice | The interval that ends furthest away | Lowest loop-weighted cost per degree |
| Copies | Register hints | Biased colouring |

The interval hull makes linear scan assume interference in lifetime holes, which is why it spills more on register-heavy code (see [benchmarks](../benchmarks/results/RESULTS.md)).

**Stack frame**, from high to low addresses: return address, saved `rbp`, used callee-saved registers, array and scalar slots, spill slots, outgoing arguments. `rsp` is 16-byte aligned at every call.

## Runtime

`runtime/forge_rt.c` provides `print` and the trap handlers. Forge functions are emitted as `fg_<name>`, so a program may define `exit` or `printf` without colliding with libc.

## Known limitations

- Linux x86-64 only.
- No pointers, structs, strings, heap or modules yet.
- No inlining, loop optimizations or instruction scheduling.
- Array indexing is always bounds checked unless the index is a constant in range.
- Deep recursion overflows the native stack and ends with a segmentation fault; there is no stack check.
- No debug information is emitted.
