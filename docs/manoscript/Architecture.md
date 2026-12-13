# ManoScript Compiler Architecture

`manoscript` is a single-binary, multi-pass compiler written in C23 that translates ManoScript (`.ms`) into Mano Basic Computer assembly (`.masm`).

---

## 1. Compilation Pipeline

```
  .ms source + builtins.ms
         │
         ▼
     [ Lexer ]          (lexer.c)       ──▶ Token stream (--dump-tokens)
         │
         ▼
     [ Parser ]         (parser.c)      ──▶ AST (--dump-ast)
         │
         ▼
  [ Semantic Analyzer ] (analyzer.c)    ──▶ Type-checked AST + SymbolMap
         │
         ▼
   [ Code Generator ]   (codegen.c)     ──▶ ManoInst IR + Intrinsics
         │
         ▼
    [ Optimizer ]       (optimizer.c)   ──▶ Optimized ManoInst IR (--optimize)
         │
         ▼
   [ ASM Writer ]       (asm_writer.c)  ──▶ .masm output
```

---

## 2. Compiler Modules (`src/manoscript/`)

### CLI & Driver (`main.c`, `cli.c`, `cli.h`)
- Parses command-line flags (`--help`, `--version`, `--output`, `--optimize`, `--dump-tokens`, `--dump-ast`, `--debug`).
- Loads the user's `.ms` source file and the embedded/bundled standard library (`builtins.ms`).
- Orchestrates each compiler stage and writes the final `.masm` file.

### Lexer (`lexer.c`, `lexer.h`)
- Scans source text into tokens (keywords, identifiers, decimal integer literals, `u16` literals with `u` suffix, char/string literals with escape sequences, operators, and punctuation).
- Strips `//` line comments.
- Tracks source locations for error reporting.

### Parser & AST (`parser.c`, `parser.h`, `ast.h`)
- Recursive-descent / precedence-climbing parser producing an arena-allocated AST.
- Represents declarations (`var`, `fun`, `struct`, `enum`), statements (`if`, `while`, `repeat`, `break`, `continue`, `return`, `asm`, blocks), and expressions.
- Supports `@` prefix resolution for builtin symbols.

### Semantic Analyzer & Symbol Table (`analyzer.c`, `analyzer.h`, `symbol_map.c`, `symbol_map.h`)
- **Name resolution:** Resolves scopes (global, function, block, `static` locals) and `@` builtin references.
- **Type checking & inference:** Infers `var` types from initializers, checks operator/call/assignment compatibility, and enforces array-to-slice coercion and equal-size `as` casts.
- **Reachability / Call graph:** Marks used functions (including builtins) so unused functions are not emitted.
- **Recursion check:** Detects direct and mutual recursion in statically resolved calls and rejects them.

### Code Generator (`codegen.c`, `codegen.h`, `intrinsics.inc`, `intrinsics.h`)
- Lowers the typed AST into a flat list of `ManoInst` instructions.
- Manages stackless function frames, temporaries (`qXX`), constants (`aXX`), indirect address pointers (`iXX`), and compiler labels (`mXX`).
- Emits inline `asm { ... }` blocks with `$var` address substitution and `%label` local label mangling (`uXX`).
- Lazily emits only the software intrinsics (`__mul`, `__div`, `__memcpy`, etc.) referenced by the program.
- Attaches optional `--debug` comments (e.g., original variable names).

### Optimizer (`optimizer.c`, `optimizer.h`)
- Runs when `--optimize` is enabled.
- Performs peephole optimization on the generated `ManoInst` sequence before assembly emission (currently eliminating redundant `STA X` immediately followed by an unlabeled `LDA X` with the same indirection).

### Assembly Writer (`asm_writer.c`, `asm_writer.h`)
- Formats the final `ManoInst` list into valid `.masm` text (`ORG 2` ... `END`).

### Diagnostics & Debug (`debug.c`, `debug.h`)
- Implements `--dump-tokens` and `--dump-ast` printers for inspecting intermediate representations.

---

## 3. Memory Management (`src/common/`)

The compiler uses arena allocation (`arena.h`) for AST nodes, symbols, and generated instructions, avoiding per-node `free()` calls and simplifying lifetime management across passes. Dynamic arrays are backed by `vector.h`.
