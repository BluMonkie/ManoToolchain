# Emulator (`manoemu`)

`manoemu` loads a binary memory image (`.mano`) produced by `manoasm` and executes it as a Mano Basic Computer.

---

## Usage

```sh
manoemu [options] <input_file.mano>
```

### Options

| Option | Description |
|--------|-------------|
| `--help` | Print usage information |
| `--version` | Print version information |
| `--freq <hz>` | Throttle execution to `<hz>` instructions per second (default: unthrottled) |

### Quick Start

```sh
# Assemble and run a program
manoasm tests/assembler/subtract.masm
manoemu tests/assembler/subtract.mano

# One-liner (assemble then immediately run)
manoasm subtract.masm && manoemu subtract.mano
```

---

## Input Format

The emulator expects a flat **big-endian binary** file — exactly the format produced by `manoasm`:

- **Size:** up to 8192 bytes (4096 × 16-bit words)
- **Byte order:** big-endian, most significant byte first
- **Unused words:** default to `0x0000`

The file is loaded verbatim into the emulated 4096-word memory space starting at address `0x000`.

---

## Execution Pipeline

```
Binary (.mano)
      │
      ▼
  ┌──────────┐
  │  Loader  │  Reads the file into the emulated memory array
  └──────────┘
      │
      ▼
  ┌──────────┐
  │   I/O    │  Initialises the terminal for raw, unbuffered input
  │   Init   │
  └──────────┘
      │
      ▼
  ┌──────────┐
  │ Executor │  Fetch → Decode → Execute loop until HLT
  └──────────┘
```

Each cycle of the executor:

1. **Check for pending output** — if `FGO = 0` and interrupts are neither enabled nor active (`!IEN && !in_interrupt`), pass `OUTR` to `IoCtrl` (`process_out()`) and set `FGO ← 1`. (When `IEN = 1` or inside an ISR, output is flushed during periodic I/O checks instead.)
2. **Check for a pending interrupt** — if `IEN = 1` and (`FGI = 1` or `FGO = 1`), perform the interrupt cycle.
3. **Fetch** — read the 16-bit word at `M[PC]` and increment `PC`.
4. **Decode** — classify the word as a memory-reference, register-reference, or I/O instruction.
5. **Execute** — carry out the operation. If `ION` was executed on the previous cycle, `IEN` is promoted to `1` after this instruction completes.

Host I/O polling and output flushing (`check_io()`) run periodically:
- **Unthrottled (default):** every `512` instructions (and immediately on `INP` when `IEN = 0`).
- **Throttled (`--freq <hz>`):** once per `10 ms` tick (`100` ticks/sec), running `max(1, freq / 100)` instructions per tick.

---

## CPU State

At startup all CPU registers and flags are zero-initialised, except:

| State | Initial value | Reason |
|-------|:-------------:|--------|
| `FGO` | `1` | Output device is ready immediately |
| All others | `0` | Zero-initialised |

This matches the architectural initial state described in [IO.md](IO.md).

---

## I/O Model

The emulator models the Mano computer's asynchronous I/O using the host terminal routed through `IoCtrl` (see [Peripherals.md](Peripherals.md) for the UTF-8 and peripheral bus multiplexing protocol):

### Input

- The terminal is placed in **raw mode** (line buffering and automatic echo disabled) so characters are available immediately on keypress without waiting for a newline.
- `is_in_avbl()` checks whether the peripheral response FIFO (`in_buf`) is non-empty or a host input byte is available (`is_input_available()`).
- `process_in()` pops from the peripheral FIFO first; when empty, it reads a host byte into `INPR` and sets `FGI ← 1`.
- Characters are **not echoed automatically**. A program must execute `OUT` after `INP` to echo input.
- Terminal settings are restored on exit via `atexit` (and on `SIGINT`).

### Output

- When `FGO` goes to `0` (set by `OUT`), `process_out()` routes the byte in `OUTR` to terminal output (ASCII and UTF-8 sequences) or to a registered peripheral (`0x80–0xBF`, `0xFF`), then sets `FGO` back to `1`.
- Standard output is buffered (`_IOFBF`) and flushed periodically during `check_io()` via `io_ctrl_flush()`.

> **Platform note:** Two I/O backends are compiled conditionally from `src/common/`:
> - **POSIX (`io_utils_posix.c`):** Configures raw mode via `termios` (disabling `ICANON` and `ECHO`, enabling `ICRNL` and `OPOST | ONLCR`), polls stdin with zero-timeout `select()`, reads with `read()`, and normalizes `DEL` (`0x7F`) to `\b` (`0x08`).
> - **Windows (`io_utils_win32.c`):** Uses Win32 Console APIs (`SetConsoleMode` disabling `ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT` and enabling `ENABLE_VIRTUAL_TERMINAL_INPUT` and `ENABLE_VIRTUAL_TERMINAL_PROCESSING`, with console code pages set to `CP_UTF8`), polls via `PeekConsoleInputA` (or `PeekNamedPipe` / file size for redirected pipes and files), and reads via `ReadConsoleA` / `ReadFile`.

---

## Interrupt Handling

When `IEN = 1` and at least one device flag (`FGI` or `FGO`) is set at the start of a cycle, the emulator performs the hardware interrupt sequence before fetching the next instruction:

| Step | Action |
|------|--------|
| 1 | `M[0x000] ← PC` — save return address |
| 2 | `PC ← 0x001` — jump to ISR |
| 3 | `IEN ← 0` — disable further interrupts |

The ISR at address `0x001` is responsible for servicing the device and re-enabling interrupts. `ION` sets an internal `IEN_pending` flag so interrupts are re-enabled after the *next* instruction (typically `BUN RET I`), preventing an immediate re-interrupt before returning. See [IO.md](IO.md) for an ISR skeleton.

---

## Error Handling

| Condition | Behaviour |
|-----------|-----------|
| Invalid instruction word | Prints `Error: Invalid instruction <word> at <addr>.` to stderr and exits with failure |
| Input file missing or multiple inputs | Prints error to stderr (`ERROR: Missing source file...` or `ERROR: Multiple input files specified.`) and exits with failure |
| Invalid `--freq` argument | Prints validation error to stderr and exits with failure |
| Unreadable file or binary larger than 4096 words | Calls `abort()` |
| Unknown CLI option | Prints error to stderr and exits with failure |

---

## Related

- [Assembler.md](Assembler.md) — Assembler CLI and output format
- [IO.md](IO.md) — I/O registers, flags, and interrupt-driven I/O
- [Peripherals.md](Peripherals.md) — Custom peripheral bus and UTF-8 multiplexing protocol
- [Instructions.md](Instructions.md) — Full instruction set with opcodes and semantics
- [Architecture.md](Architecture.md) — Fetch–decode–execute cycle and CPU architecture
