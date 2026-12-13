# ManoScript ABI & Low-Level Reference

This document describes how ManoScript compiles to Mano assembly (`masm`), including memory layout, type representation, name mangling, calling conventions, and intrinsics.

---

## 1. Program & Memory Layout

ManoScript targets the 12-bit-addressed, 16-bit-word Mano Basic Computer (4096 words of memory, addresses `0x000`–`0xFFF`).

- **Entry point:** `ORG 2` (addresses `0` and `1` are reserved by the Mano hardware for the interrupt return address and interrupt service routine vector).
- **Static initialization:** `static` variable initializers run at the start of the program before top-level statements.
- **Top-level code:** Executes sequentially from top to bottom, ending with `HLT`.
- **Emitted sections (in order):**
  1. Static initializers & top-level statements (`HLT` at end)
  2. Used functions (user-defined and `@` builtins, with each function's parameter and return slots embedded inline)
  3. Used intrinsics (`__mul`, `__div`, `__memcpy`, etc.)
  4. Remaining global, local, and static variables (`DEC ...`)
  5. Constants (`DEC ...`)
  6. Compiler temporaries (`qXX, DEC 0`)
  7. Indirect address table (`iXX, AND <target>`)

Unused functions and intrinsics are omitted from the output.

---

## 2. Type Representation & Layout

All values are stored in **16-bit words** with no padding or alignment gaps.

| Type | Size (words) | Representation |
|---|---|---|
| `i16` | 1 | Two's complement signed 16-bit integer |
| `u16` | 1 | Unsigned 16-bit integer |
| `bool` | 1 | `0` = `false`, `1` = `true` |
| `enum` | 1 | Underlying 16-bit integer value |
| `T*` | 1 | 12-bit memory address in low bits |
| `fun (...) -> R` | 1 | Entry address of the function (`eXX`) |
| `T[N]` | `N * sizeof(T)` | Contiguous elements, `arr[0]` at lowest address |
| `T[]` (slice) | 2 | Word 0: pointer to first element; Word 1: length (`u16`) |
| `struct` | `sum(sizeof(field))` | Fields laid out sequentially in declaration order |

- **Strings:** `"abc"` is a `u16[3]` constant array (one character per word, **not** null-terminated).
- **Large values:** Types larger than 1 word (arrays, structs, slices) are copied word-for-word using `__memcpy` on assignment or parameter passing.

---

## 3. Name Mangling

The compiler generates short base-36 assembly labels by category:

| Prefix | Meaning |
|---|---|
| `e` | Function entry point (e.g., `e00`) |
| `w` | Variable / parameter / return slot (e.g., `w02`) |
| `a` | Constant (e.g., `a00`) |
| `q` | Temporary word (e.g., `q00`) |
| `i` | Indirect address pointer (`i00, AND target`) |
| `m` | Compiler-generated control-flow / intrinsic label |
| `u` | Local `%label` inside an `asm { ... }` block |

---

## 4. Calling Convention

ManoScript uses a **stackless, static-allocation** calling convention: every function has fixed memory slots for its return address, parameters, and local variables.

### Function Frame Layout

```masm
e00, HEX 0          / Return address written here by BSA
     BUN m05        / Jump over parameter & return slots
w02, DEC 0          / Parameter 0 (1 word)
w03, DEC 0          / Return slot (if multi-word or named return)
m05, ...            / Function body
     BUN e00 I      / Return to caller
```

### Parameter Passing

- **Parameters & return slots:** Stored inside the function frame right after `BUN m05` (parameters are emitted in reverse order, followed by the return slot).
- **1-word parameters:** Caller stores each argument directly into the callee's parameter slot (`STA wXX`) before `BSA eXX`.
- **Multi-word parameters (structs, arrays, slices):** Caller copies the value into the callee's multi-word parameter slot (via `qXX` / `__memcpy`) before `BSA eXX`.

### Return Values

- **1-word return value:** Returned in `AC` (and/or stored in the named return variable slot before `BUN eXX I`).
- **Multi-word return value:** Stored in the function's return slot; the caller copies it out after `BSA eXX` returns.
- **No return value:** `AC` is unspecified on return.

### Indirect Calls (Function Pointers)

Calling through a `fun (...) -> R` variable stores the target address into a temporary/pointer and jumps via indirect `BSA` / `BUN` dispatch.

### Reentrancy

Because parameters, locals, and the return address (`eXX`) live at fixed addresses, **recursion and reentrant calls are not supported**. If an interrupt handler calls a function that is already active in the main program, the return address and locals will be overwritten.

---

## 5. Operators & Intrinsics

Operations not natively supported by the Mano CPU are lowered to software subroutines (intrinsics):

| Category | Intrinsics |
|---|---|
| Arithmetic | `__mul`, `__div`, `__ugndiv`, `__rem`, `__ugnrem` |
| Bitwise / Shift | `__or`, `__xor`, `__lsh`, `__rsh` |
| Comparisons | `__cmp_eq`, `__cmp_neq`, `__cmp_ugn_ls`, `__cmp_ugn_gr`, `__cmp_ugn_lseq`, `__cmp_ugn_greq` |
| Memory | `__memcpy` |

- **Signed comparisons (`<`, `>`, `<=`, `>=`):** Bias both operands by adding `0x8000` (`INT16_MAX + 1`) and then call the unsigned comparison intrinsic.
- **Logical shifts (`<<`, `>>`):** Always shift in `0` bits, even for `i16`.

---

## 6. Interrupts

- Address `0` stores the interrupted PC; address `1` is patched with `BUN` to `_interrupt_service_routine + 1` (skipping the `HEX 0` slot) once `@set_interrupt` is called.
- `_interrupt_service_routine` saves/restores CPU state (`AC`, `E`, etc.) around invoking the registered input/output handlers.
