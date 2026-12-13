# ManoScript

ManoScript is a low-level, statically typed programming language designed for compiling to the Mano Basic Computer. Its features are chosen to map efficiently onto that architecture: every value occupies a single 16-bit word, and inline assembly is a first-class feature for when you need to drop down to Mano assembly (`masm`).

## Table of Contents

1. [Grammar](#grammar)
2. [Getting Started](#getting-started)
3. [Program Structure](#program-structure)
4. [Comments](#comments)
5. [Variables](#variables)
6. [Data Types](#data-types)
7. [User-Defined Types](#user-defined-types)
8. [Derived Types](#derived-types)
9. [Type Sizes](#type-sizes)
10. [Conversions](#conversions)
11. [Functions](#functions)
12. [Operators](#operators)
13. [Control Flow](#control-flow)
14. [Builtins](#builtins)
15. [Intrinsics](#intrinsics)
16. [Inline Assembly](#inline-assembly)
17. [Limitations](#limitations)
18. [Reserved Keywords](#reserved-keywords)
19. [Quick Reference](#quick-reference)

---

## Grammar

The formal grammar is available in [EBNF](https://en.wikipedia.org/wiki/Extended_Backus%E2%80%93Naur_form) notation: [ManoScriptGrammar.ebnf](ManoScriptGrammar.ebnf).

## Getting Started

A small program:

```ms
fun sum_to(n: i16) -> total: i16 {
    var i = 1;
    total = 0;
    while (i <= n) {
        total = total + i;
        i = i + 1;
    }
}

@println("Sum of 1..10:");
@print_i16(sum_to(10));
```

Compile it to Mano assembly with the `manoscript` compiler:

```sh
bin/manoscript --optimize --output bin/test.masm bin/test.ms
```

| Option            | Description                                              |
|-------------------|----------------------------------------------------------|
| `--help`          | Print usage information                                  |
| `--version`       | Print version information                                |
| `--output <file>` | Path of the generated `.masm` file                       |
| `--optimize`      | Enables optimizations                                    |
| `--dump-tokens`   | Prints the token stream produced by the lexer            |
| `--dump-ast`      | Prints the parsed abstract syntax tree                   |
| `--debug`         | Adds debug comments to the generated assembly, such as the original (unmangled) variable names |

The generated `.masm` file can then be assembled and run with the Mano toolchain (`manoasm` and `manoemu`).

## Program Structure

A ManoScript file is executed from top to bottom. There is no required `main` function; top-level statements are allowed alongside declarations.

```ms
var greeting: u16[] = "Hello";

fun double(n: i16) -> r: i16 {
    r = n * 2;
}

@println(greeting);          // top-level statement
var x = double(21);          // top-level declaration
```

A program is a sequence of declarations (`var`, `fun`, `struct`, `enum`) and statements.

### Entry and exit

Execution begins at address 2 (`ORG 2`) and runs the program from top to bottom. The generated program ends with `HLT`.

### Unused code

Functions are only emitted into the generated assembly if they are used. This applies to every function, including [builtins](#builtins) and [intrinsics](#intrinsics), so unused code does not take up memory on the Mano Basic Computer.

## Comments

Line comments start with `//` and run to the end of the line.

```ms
// This is a comment
var x = 1; // So is this
```

## Variables

Variables are declared with `var`. A type annotation, an initializer, or both must be provided; if the initializer is present, the type may be omitted and is inferred.

```ms
var x: i16;          // type only
var y: i16 = 0;      // type and initializer
var z = 0;           // type inferred from initializer (i16)
```

Declarations may be prefixed with `static`:

```ms
static var counter: i16 = 0;
```

The initializer of a `static` variable runs once, when the program starts, rather than when execution reaches the declaration. Compared with an ordinary global, the main benefit of `static` is that it avoids polluting the surrounding namespace.

Inside a function, a `static` variable keeps its value between calls, which makes it useful for one-time setup:

```ms
fun init_once() {
    static var done = false;
    if (!done) {
        // ... one-time setup ...
        done = true;
    }
}
```

Declarations are allowed anywhere a statement is, including inside blocks.

## Data Types

### Primitive types

ManoScript has three primitive types. Each occupies one 16-bit word.

| Type   | Description              | Literal examples        |
|--------|--------------------------|-------------------------|
| `i16`  | Signed 16-bit integer    | `10`, `-3`              |
| `u16`  | Unsigned 16-bit integer  | `10u`, `'K'`            |
| `bool` | Boolean                  | `true`, `false`         |

```ms
var signed: i16 = 10;     // number literals are i16 by default
var unsigned: u16 = 10u;  // the 'u' suffix makes a literal u16
var cond: bool = true;
var ch: u16 = 'K';        // character literals are u16 holding the ASCII value
```

A `bool` occupies one word: `true` is stored as `1` and `false` as `0`.

Integer literals are decimal-only (no `0x` hex or `0b` binary prefixes).

Character and string literals support the following escape sequences: `\n` (newline), `\r` (carriage return), `\t` (tab), `\0` (NUL), `\b` (backspace), `\e` (ESC, `0x1B`), `\\`, `\'`, `\"`, and `\xHH` (two-digit hex byte).

### Strings

String literals are fixed-size arrays of `u16` (`u16[N]`), with one character per word. The type of `"Hello world"` is `u16[11]`. Strings are **not** null-terminated: the length is either known at compile time (from the array type) or travels with the value (in a slice), so `@len` is the way to find a string's length.

```ms
var msg: u16[11] = "Hello world";
var inferred = "Hello world";   // also u16[11]
```

Because arrays coerce to slices where a slice is required (see [Conversions](#conversions)), a string can be passed anywhere a `u16[]` is expected:

```ms
var view: u16[] = "Hello world";
@println("Hello world");
```

## User-Defined Types

### Structs

A struct groups named fields. Fields are separated by commas (a trailing comma is allowed). Struct values are constructed with `Name { field = value, ... }` and fields are accessed with `.`.

```ms
struct Point {
    x: i16,
    y: i16,
}

var pt = Point {
    x = 10,
    y = 20,
};

var px = pt.x;
```

Fields omitted from a struct literal are zero-initialized.

### Enums

An enum defines a set of named constants. Values may be given explicitly (including negative values); members without an explicit value take the next value after the previous member, starting from 0.

```ms
enum Color {
    RED,
    BLUE = 10,
    GREEN = 32,
}

var col = Color.RED;
```

Enum values occupy one word and can be converted to and from integer types with `as`:

```ms
var code = col as i16;
```

## Derived Types

Types can be built from other types using postfix modifiers. Modifiers can be chained.

| Syntax    | Meaning                             |
|-----------|-------------------------------------|
| `T*`      | Pointer to `T`                      |
| `T[N]`    | Fixed-size array of `N` elements    |
| `T[]`     | Slice (pointer plus length)         |
| `fun (A, B) -> R` | Function pointer            |

### Pointers

Use `&` to take an address and `*` to dereference.

```ms
var x: i16 = 5;
var ptr: i16* = &x;
var value = *ptr;
```

### Arrays

Arrays have a fixed size known at compile time and are indexed with `[]`. Use `@len` to get the number of elements.

```ms
var arr: i16[5];
arr[0] = 42;
var n = @len(arr);   // 5
```

### Slices

A slice is a pointer together with a length. A slice is created by indexing an array with a range expression `start..end`, where `start` is included and `end` is **excluded**.

- A range expression is only allowed inside an array index expression (`arr[a..b]`).
- `start` and `end` do not need to be constants; any expression may be used.

```ms
var arr: i16[5];
var first4: i16[] = arr[0..4];    // elements 0, 1, 2, 3
var n = 2;
var tail: i16[] = arr[n..@len(arr)];
```

Use `@len` to get a slice's length:

```ms
var count = @len(first4);   // 4
```

Slices can be sliced in the same way, and slices are indexed like arrays:

```ms
var rest: u16[] = msg[1..@len(msg)];   // everything after the first element
```

## Type Sizes

All sizes are measured in 16-bit words.

| Type                          | Size                                          |
|-------------------------------|-----------------------------------------------|
| `i16`, `u16`, `bool`          | 1 word                                        |
| Pointers (`T*`)               | 1 word                                        |
| Function pointers             | 1 word                                        |
| Array `T[N]`                  | `N` × size of `T`                             |
| Slice `T[]`                   | 2 words (word 1 holds the pointer, word 2 the length) |
| Struct instance               | Sum of the sizes of all its fields            |
| Enum value                    | 1 word                                        |

Struct and enum *declarations* are compile-time constructs only and take no space at runtime; only instances of a struct occupy memory.

### Copying values

Values larger than one word (arrays, structs, and slices) are copied by value when they are assigned or passed to a function, using the `__memcpy` [intrinsic](#intrinsics). Copying a slice copies its two words (pointer and length), not the elements it refers to.

## Conversions

ManoScript has almost no implicit conversions.

- **Array to slice:** an array coerces to a slice automatically wherever a slice is required (for example, when passed to a slice parameter or assigned to a slice variable).
- **Everything else** must be converted explicitly with `as`.

### Casting

Use `as` to convert a value to another type. A cast is allowed between any two types **of the same size**. `as` binds tighter than multiplicative operators but looser than unary operators.

```ms
var a: i16 = -1;
var b = a as u16;        // i16 -> u16 (1 word each)
var p = &a;
var addr = p as u16;     // pointer -> u16 (1 word each)
```

## Functions

Functions are declared with `fun`. Parameters are written `name: type`. Return values are **named**: the return clause `-> name: type` declares a variable that is automatically returned when the function ends. Assign to it to set the result.

```ms
fun add(a: i16, b: i16) -> sum: i16 {
    sum = a + b;
}
```

A function with no return clause returns nothing:

```ms
fun greet() {
    @println("Hi");
}
```

A bare `return;` ends the function early and returns the current value of the named return variable.

```ms
fun clamp(v: i16, max: i16) -> r: i16 {
    r = v;
    if (v > max) {
        r = max;
        return;
    }
}
```

> Functions currently support at most one return value.

### Parameters and arguments

Arguments are passed by value, and parameters behave like ordinary local variables that the function may assign to without affecting the caller. Values larger than one word are copied (see [Copying values](#copying-values)). Because a slice is a pointer plus a length, a function that takes a slice can modify the elements of the caller's array:

```ms
fun zero_out(buf: u16[]) {
    var i = 0u;
    while (i < @len(buf)) {
        buf[i] = 0u;
        i = i + 1u;
    }
}
```

### Local functions

Function declarations are allowed inside blocks, including inside other functions.

```ms
fun outer() {
    fun helper(x: u16) -> y: u16 { y = x + 1u; }
    var z = helper(1u);
}
```

### Function pointers

Function pointers use the type syntax `fun (ParamTypes) -> ReturnType`.

```ms
var fun_ptr: fun (i16, i16) -> i16 = add;
var result = fun_ptr(1, 2);
```

A function name used as a value (without `()`) is a function pointer; no `&` is needed. Omit the `-> R` part for functions that return nothing, and call a pointer stored in a struct field like any other call:

```ms
var callback: fun (u16) = on_key;
callback('x');
```

## Operators

### Precedence

From highest to lowest precedence:

| Level | Operators                          | Associativity | Notes                                      |
|-------|------------------------------------|---------------|--------------------------------------------|
| 1     | `()` call, `[]` index/slice, `.`   | Left          | Postfix                                    |
| 2     | `+` `-` `~` `*` `&` `!` (unary)    | Right         | `*` is dereference, `&` is address-of      |
| 3     | `as`                               | Left          | Type cast                                  |
| 4     | `*` `/` `%`                        | Left          |                                            |
| 5     | `+` `-`                            | Left          |                                            |
| 6     | `<<` `>>`                          | Left          |                                            |
| 7     | `\|` `&` `^`                       | Left          | All three share one level                  |
| 8     | `<` `<=` `>` `>=` `==` `!=`        | None          | Cannot be chained                          |
| 9     | `&&`                               | Left          |                                            |
| 10    | `\|\|`                             | Left          |                                            |
| 11    | `=`                                | Right         | Assignment                                 |

> **Note:** Unlike C, the bitwise operators bind *tighter* than comparisons, so `a & mask == 0` parses as `(a & mask) == 0`. The bitwise operators `|`, `&` and `^` all share a single precedence level, so use parentheses when mixing them.

### Arithmetic behavior

Integer arithmetic wraps on overflow, as is natural for fixed-width 16-bit values.

Division and remainder are implemented in software (see [Intrinsics](#intrinsics)). Signed division truncates toward zero, and the remainder has the same sign as the dividend.

Division by zero is not checked. In the current signed implementation the quotient is `0` and the remainder is the dividend, but this is an implementation detail and may change; do not rely on it.

Shifts are **logical**: `>>` always shifts in zeros, even on `i16` values, so it does not preserve the sign. (`<<` and `>>` use the `__lsh` and `__rsh` intrinsics.)

### Assignment

Assignment is an expression and is right-associative. There are no compound assignment operators (`+=`, etc.) or increment/decrement operators.

```ms
a = b = 0;
x = x + 1;
```

## Control Flow

Control-flow bodies may be a single statement or a `{ ... }` block. Conditions must be wrapped in parentheses.

### if / else

```ms
if (cond) {
    @println("Foo");
} else {
    @println("Bar");
}
```

### while

```ms
while (cond) {
    @println("woo");
    if (true) {
        continue;   // jump to the next iteration
    } else {
        break;      // leave the loop
    }
}
```

### repeat

`repeat (n)` executes its body `n` times. `n` can be any expression; it is evaluated once, before the loop starts, so changing its operands inside the body does not affect the iteration count.

```ms
repeat (10) {
    @println("woo2");
}

var count = 3;
repeat (count * 2) {     // runs 6 times
    count = count + 1;   // does not change the number of iterations
}
```

## Builtins

Builtins are the standard library. They are ordinary ManoScript functions, written in [builtins.ms](../../src/manoscript/builtins.ms), and are always available. Inside `builtins.ms` they are declared like any other function, but they are called from your program with an `@` prefix:

```ms
@println("Hello");
var n = @parse_i16("-42");
```

The `@` prefix marks any top-level builtin name, not only functions: builtin structs, enums and variables use it too, both in expressions and in types (for example `@Color.RED` or `c: @Color`). Names that start with an underscore (such as `_interrupt_state`) are internal and not part of the public interface.

Like any function, a builtin is only emitted if it is used, so unused builtins cost no memory.

`@len` is the one builtin that is provided by the compiler itself rather than written in `builtins.ms`.

| Builtin        | Description                                           |
|----------------|-------------------------------------------------------|
| `@len(x) -> u16` | Number of elements in the array or slice `x`        |

### Output

| Builtin                  | Description                                                     |
|--------------------------|-----------------------------------------------------------------|
| `@print_char(c: u16)`    | Waits until the output device is ready, then prints one character |
| `@print_str(str: u16[])` | Prints every character of a string or `u16` slice               |
| `@println(str: u16[])`   | Prints a string followed by a newline                           |
| `@print_u16(n: u16)`     | Prints `n` in decimal                                           |
| `@print_i16(n: i16)`     | Prints `n` in decimal, with a leading `-` when negative         |
| `@print_u16_hex(n: u16)` | Prints `n` as `0x` followed by four uppercase hex digits        |
| `@print_bool(b: bool)`   | Prints `true` or `false`                                        |

### Input

| Builtin                                  | Description                                                         |
|------------------------------------------|---------------------------------------------------------------------|
| `@read_available() -> bool`              | Returns whether an input character is waiting (does not block)      |
| `@read_char() -> u16`                    | Waits for a character, echoes it, and returns it                    |
| `@read_char_silent() -> u16`             | Same as `read_char` but without echo                                |
| `@read_str(buf: u16[]) -> u16`           | Reads (and echoes) characters into `buf` until a newline or until `buf` is full; returns the number of characters stored. The newline is not stored. |
| `@read_str_silent(buf: u16[]) -> u16`    | Same as `read_str` but without echo                                 |
| `@parse_u16(str: u16[]) -> u16`          | Parses a decimal number. Digits are not validated.                  |
| `@parse_i16(str: u16[]) -> i16`          | Parses a decimal number with an optional leading `-`                |

### Interrupt-driven I/O

By default, input and output are polled. These builtins switch to interrupt-driven I/O.

```ms
enum InterruptKind { IN, OUT, IN_OUT, DISABLED }
```

| Builtin                                              | Description                                                   |
|------------------------------------------------------|---------------------------------------------------------------|
| `@set_interrupt(int: @InterruptKind)`                | Enables interrupts for input (`IN`), output (`OUT`) or both (`IN_OUT`); `DISABLED` turns interrupts off. The first call installs the interrupt service routine. |
| `@register_input_handler(handler: fun (u16))`        | Sets the function called with each received character         |
| `@register_output_handler(handler: fun () -> u16)`   | Sets the function that returns the next character to output when the output device is ready |

A handler that was never registered does nothing. See [Limitations](#limitations) for a restriction on what handlers may call.

```ms
fun on_key(ch: u16) {
    @print_char(ch);
}

@register_input_handler(on_key);
@set_interrupt(@InterruptKind.IN);
```

### Strings and memory

| Builtin                                    | Description                                                    |
|--------------------------------------------|----------------------------------------------------------------|
| `@str_eq(a: u16[], b: u16[]) -> bool`      | Returns whether two strings have the same length and contents  |
| `@memset(dest: u16[], val: u16)`           | Sets every element of `dest` to `val`                          |
| `@memcpy(dest: u16[], src: u16[])`         | Copies `@len(src)` elements from `src` to `dest`. There is no bounds check, and the slices should not overlap. |
| `@reverse(arr: u16[])`                     | Reverses `arr` in place                                        |
| `@to_lower(str: u16[])`                    | Converts ASCII letters to lowercase in place                   |
| `@to_upper(str: u16[])`                    | Converts ASCII letters to uppercase in place                   |

### Characters

| Builtin                           | Description                                  |
|-----------------------------------|----------------------------------------------|
| `@is_digit(c: u16) -> bool`       | `'0'` to `'9'`                               |
| `@is_lower_alpha(c: u16) -> bool` | `'a'` to `'z'`                               |
| `@is_upper_alpha(c: u16) -> bool` | `'A'` to `'Z'`                               |
| `@is_alpha(c: u16) -> bool`       | Either lowercase or uppercase letter         |

### Math

| Builtin                                    | Description                                         |
|--------------------------------------------|-----------------------------------------------------|
| `@abs(n: i16) -> u16`                      | Absolute value                                      |
| `@min_u16(a, b)` / `@max_u16(a, b)`        | Minimum / maximum of two `u16` values               |
| `@min_i16(a, b)` / `@max_i16(a, b)`        | Minimum / maximum of two `i16` values               |
| `@clamp_u16(x, lo, hi)`                    | Limits a `u16` to the range `lo..=hi`               |
| `@clamp_i16(x, lo, hi)`                    | Limits an `i16` to the range `lo..=hi`              |

### System

| Builtin                                  | Description                                              |
|------------------------------------------|----------------------------------------------------------|
| `@halt()`                                | Stops the machine (`HLT`)                                |
| `@panic(msg: u16[])`                     | Prints `msg` followed by a newline, then halts           |
| `@assert(cond: bool, msg: u16[])`        | Calls `@panic(msg)` if `cond` is false                   |

### Terminal control

These builtins print ANSI escape sequences, so they only work on a terminal (or emulator) that understands them.

| Builtin                          | Description                                              |
|----------------------------------|----------------------------------------------------------|
| `@set_font_color(c: @Color)`     | Sets the text color                                      |
| `@set_bg_color(c: @Color)`       | Sets the background color                                |
| `@set_style(s: @Style)`          | Applies a text style                                     |
| `@reset_style()`                 | Resets color and style                                   |
| `@clear_screen()`                | Clears the screen and moves the cursor to the top-left   |
| `@clear_line()`                  | Clears the current line and returns to its start         |
| `@hide_cursor()` / `@show_cursor()`             | Hides or shows the cursor                 |
| `@save_cursor()` / `@restore_cursor()`          | Saves or restores the cursor position     |
| `@enter_alt_screen()` / `@exit_alt_screen()`    | Switches to or from the alternate screen buffer |

`@Color` contains the 16 standard ANSI colors (`BLACK`, `RED`, `GREEN`, `YELLOW`, `BLUE`, `MAGENTA`, `CYAN`, `WHITE`, and their `BRIGHT_` variants), followed by the CSS named colors mapped onto the 256-color palette (such as `ORANGE`, `TEAL` or `REBECCA_PURPLE`). CSS names that clash with the ANSI names carry a `PURE_` prefix (`PURE_RED`, `PURE_BLUE`, and so on).

`@Style` contains `RESET`, `BOLD`, `DIM`, `ITALIC`, `UNDERLINE`, `BLINK`, `REVERSE`, `HIDDEN` and `STRIKETHROUGH`.

```ms
@set_font_color(@Color.ORANGE);
@set_style(@Style.BOLD);
@println("Hello");
@reset_style();
```

## Intrinsics

The Mano Basic Computer has no hardware instructions for many common operations (multiplication, division, shifts, OR, XOR, most comparisons, block copies). For these, the compiler lowers the operator to a call to a special subroutine called an **intrinsic**.

Intrinsics are not written by the programmer. They are generated by the compiler, and like all functions each one is only emitted if the program uses an operation that needs it. Each use of one of these operators therefore costs a subroutine call rather than a single instruction, which is worth keeping in mind in tight loops.

The names below are the labels that appear in the generated assembly.

| Intrinsic          | Used for                                                  |
|--------------------|-----------------------------------------------------------|
| `__cmp_ugn_ls`     | `<` (unsigned; also signed, see below)                    |
| `__cmp_ugn_gr`     | `>` (unsigned; also signed)                               |
| `__cmp_ugn_lseq`   | `<=` (unsigned; also signed)                              |
| `__cmp_ugn_greq`   | `>=` (unsigned; also signed)                              |
| `__cmp_eq`         | `==`                                                      |
| `__cmp_neq`        | `!=`                                                      |
| `__lsh`            | `<<`                                                      |
| `__rsh`            | `>>`                                                      |
| `__or`             | `\|`                                                      |
| `__xor`            | `^`                                                       |
| `__mul`            | `*`                                                       |
| `__div`            | `/` on signed integers                                    |
| `__ugndiv`         | `/` on unsigned integers                                  |
| `__rem`            | `%` on signed integers                                    |
| `__ugnrem`         | `%` on unsigned integers                                  |
| `__memcpy`         | Copying blocks of memory (e.g. assigning arrays and structs) |

### Signed comparisons

There are no separate signed comparison routines, because the Mano Basic Computer has no signed-overflow flag to build one on. Signed `<`, `>`, `<=` and `>=` reuse the unsigned routines instead: the compiler first adds `INT16_MAX + 1` (0x8000) to both operands, which flips the sign bit and maps signed ordering onto unsigned ordering, then calls the unsigned intrinsic.

For example, `-32768` becomes `0` and `32767` becomes `65535`, so comparing the biased values as unsigned gives the same result as comparing the originals as signed.

## Inline Assembly

Use an `asm { ... }` block to write Mano assembly directly inside ManoScript. Two substitutions are available inside the block:

| Syntax  | Replaced with                                                                 |
|---------|-------------------------------------------------------------------------------|
| `$var`  | The label/address of the ManoScript variable `var` (direct or indirect)       |
| `%name` | A compiler-generated label, local to the enclosing block                      |

`$` is not an address-of operator. It is a compile-time bridge between ManoScript and assembly and is only valid inside `asm` blocks.

```ms
var ch = 'T';
asm {
    LDA $ch
    %loop, SKO
    BUN %loop
    OUT
}
```

Local labels declared with `%` are unique to each block, so the same label name can be reused in different `asm` blocks without clashing. Labels can be referenced before they are defined.

Inside an `asm` block the usual Mano assembly syntax applies:

- A label is written `label, INSTRUCTION`.
- An `I` suffix makes the operand indirect (`STA $ptr I`).
- `/` starts a comment.
- Data can be declared with pseudo-instructions such as `DEC 1`.

`$name` works with local variables, parameters and named return values. This `read_char` builtin reads a character into its return variable `c`:

```ms
fun read_char() -> c: u16 {
    asm {
        %loop, SKI
        BUN %loop
        CLA
        INP
        STA $c
    }
}
```

## Limitations

- **No recursion.** ManoScript has a stackless calling model: each function uses fixed storage, so a function cannot be active more than once at the same time. The compiler rejects direct and mutual recursion in statically resolved calls. Reaching an already-active function through a function pointer cannot be detected and is **undefined behavior**.
- **One return value.** A function can have at most one named return value.
- **Division by zero is unspecified.** See [Arithmetic behavior](#arithmetic-behavior).
- **Operators cost calls.** Many operators compile to subroutine calls (see [Intrinsics](#intrinsics)).
- **Interrupt handlers and shared functions.** An interrupt can fire while the main program is in the middle of any function. If a handler (or the interrupt service routine) calls a function that the interrupted code is also executing, that is the same reentrancy problem as recursion and is undefined behavior. Keep handlers self-contained, or only have them call functions the main program is not using at the same time.

## Reserved Keywords

The following words are reserved and cannot be used as identifiers (variable, function, struct, enum or field names):

| | | | |
|---|---|---|---|
| `var` | `fun` | `struct` | `enum` |
| `static` | `asm` | `if` | `else` |
| `while` | `repeat` | `break` | `continue` |
| `return` | `as` | `true` | `false` |

The names of the primitive types (`i16`, `u16`, `bool`) are not keywords. They are only recognised where a type is expected, so a variable can technically share one of those names:

```ms
var i16: i16 = 4;   // valid, but best avoided
```

## Quick Reference

```ms
// Variables
var x: i16 = 0;
var y = 10u;
static var s = 1;

// Types: i16, u16, bool, T*, T[N], T[], fun (A) -> R
var str = "abc";            // u16[3]
var sl: u16[] = str;        // array -> slice coercion
var part = str[0..2];       // end excluded
var n = @len(str);
var u = n as u16;           // casts need equal sizes

// Structs and enums
struct P { x: i16, y: i16 }
enum E { A, B = 5 }
var p = P { x = 1, y = 2 };
var e = E.A;

// Functions
fun f(a: i16) -> r: i16 { r = a + 1; }

// Control flow
if (c) { } else { }
while (c) { break; continue; }
repeat (n) { }

// Builtins and assembly
@println("hi");
asm { LDA $x }
```
