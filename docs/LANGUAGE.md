# The Forge language

Forge is a small, statically typed, compiled language. Source files use the `.fg` extension.

This document is the specification the compiler is tested against.

## Grammar

```ebnf
program     = { function } ;
function    = "fn" IDENT "(" [ param { "," param } ] ")" [ "->" type ] block ;
param       = [ "mut" ] IDENT ":" type ;
type        = "i64" | "f64" | "bool" | "[" type ";" INT "]" ;

block       = "{" { statement } [ expression ] "}" ;
statement   = "let" [ "mut" ] IDENT [ ":" type ] "=" expression ";"
            | "return" [ expression ] ";"
            | "while" expression block
            | "for" IDENT "in" expression ".." expression block
            | "break" ";"
            | "continue" ";"
            | place assign_op expression ";"
            | expression ";"
            | block_expr ;                      (* "if" and blocks need no ";" *)
assign_op   = "=" | "+=" | "-=" | "*=" | "/=" | "%=" ;
place       = IDENT { "[" expression "]" } ;
```

## Operators, loosest binding first

| Operators | Associativity | Operand types |
|---|---|---|
| `\|\|` | left, short-circuit | `bool` |
| `&&` | left, short-circuit | `bool` |
| `==` `!=` `<` `<=` `>` `>=` | none (`a < b < c` is an error) | matching scalars; ordering needs numbers |
| `\|` | left | `i64` |
| `^` | left | `i64` |
| `&` | left | `i64` |
| `<<` `>>` | left | `i64` |
| `+` `-` | left | `i64`, `f64` |
| `*` `/` `%` | left | `i64`, `f64` (`%` is `i64` only) |
| unary `-` `!` | prefix | number, `bool` |
| `as` | left | `i64` ↔ `f64`, `bool` → `i64` |
| call `f(x)`, index `a[i]` | postfix | |

## Semantics

- There are no implicit conversions. `1 + 2.0` is a type error.
- `let` bindings are immutable unless declared `let mut`. Inner blocks may shadow outer names; redeclaring a name in the same block is an error.
- `if` is an expression. With an `else`, each branch's tail expression is its value and the branch types must match.
- A function body's tail expression is its return value.
- `i64` arithmetic wraps on overflow (two's complement). Shift counts are taken modulo 64. `>>` is arithmetic.
- Integer division or remainder by zero, `i64::MIN / -1`, and out-of-bounds array indexing terminate the program with a runtime error (exit status 101).
- `f64` follows IEEE 754. `as i64` truncates towards zero; NaN and out-of-range values give `i64::MIN`.
- Array elements are scalars. Arrays cannot be copied, assigned as a whole or returned.
- Arrays have a fixed length known at compile time. `[v; N]` repeats a value and `[a, b, c]` lists elements. An array *parameter* refers to the caller's array; writing through it requires the parameter to be `mut`, and the argument must be a mutable variable.
- `print(x)` writes an `i64`, `f64` or `bool` followed by a newline.
- Execution starts at `fn main() -> i64`; the low 8 bits of its result are the exit status.

## Planned, not yet in the language

Pointers and structs are later milestones.
