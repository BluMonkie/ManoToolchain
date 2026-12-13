# Peripheral Bus & UTF-8 Transparent I/O Protocol

> **Note:** This peripheral bus and UTF-8 multiplexing protocol is **not** a feature documented in M. Morris Mano's *Computer System Architecture*. It is a custom protocol built on top of the Mano Basic Computer's existing `INPR`/`OUTR` and `FGI`/`FGO` I/O infrastructure, preserving compatibility with standard ASCII terminal programs while allowing optional peripherals and multi-byte UTF-8 output.

---

## 1. Architectural Overview

The emulator's I/O controller (`IoCtrl`) multiplexes **ASCII + UTF-8 terminal output** and up to **8 hardware peripherals (`dev_id` `0–7`)** over the Mano Basic Computer's native 8-bit `OUTR` (`OUT` / `FGO`) and `INPR` (`INP` / `FGI`) interface without requiring memory-mapped I/O or new CPU instructions.

### Design Principles
- **Backward Compatible with Standard I/O:** Standard 7-bit ASCII (`0x00–0x7F`) and multi-byte UTF-8 sequences route directly to terminal output with zero escape prefixes or mode switches. Existing Mano programs continue to work unchanged.
- **Single-Byte Peripheral Headers:** When the bus is idle (`BUS_IDLE`), bytes in `0x80–0xBF` (outside an active UTF-8 sequence) and `0xFF` act as single-byte headers for `CMD_IMMEDIATE`, `CMD_BYTE`, `CMD_WORD`, `CMD_BURST`, and `CMD_RESET`.
- **Self-Terminating Transactions:** Once a packet's expected payload bytes arrive, the controller dispatches the packet and automatically reverts to `BUS_IDLE`.
- **Full 8-Bit Payloads:** Inside `CMD_BYTE`, `CMD_WORD`, and `CMD_BURST` payloads (`BUS_PAYLOAD`), all `0x00–0xFF` values are buffered verbatim without UTF-8 filtering or header interpretation.
- **Atomic Delivery:** Multi-byte packets are buffered in `IoCtrl.bus_buf` until all expected bytes arrive, then dispatched atomically to the target peripheral's `CmdHandler` (if registered and `enabled`).
- **Input Priority FIFO:** `INPR` defaults to host keyboard/stdin input, prioritizing a 256-byte ring buffer (`in_buf`, holding up to 255 queued bytes) whenever a peripheral queues response bytes via `send_data()`.

---

## 2. Output Bus Protocol (`OUTR` / `OUT`)

### 2.1 Top-Level Byte Routing (`BUS_IDLE`)

| Byte Range | Binary Pattern | Target & Behavior |
| :--- | :--- | :--- |
| **`0x00 – 0x7F`** | `0xxxxxxx` | **ASCII / ANSI Terminal Output.** Sent directly to `put_output_char()`. |
| **`0x80 – 0xBF`** | `10xxxxxx` | **Peripheral Packet Header.** Opens a self-terminating transaction for `dev_id` `0–7`. |
| **`0xC0 – 0xDF`** | `110xxxxx` | **UTF-8 2-Byte Lead.** Sent to `put_output_char()`; enters `BUS_UTF8_PAYLOAD` expecting `1` continuation byte. |
| **`0xE0 – 0xEF`** | `1110xxxx` | **UTF-8 3-Byte Lead.** Sent to `put_output_char()`; enters `BUS_UTF8_PAYLOAD` expecting `2` continuation bytes. |
| **`0xF0 – 0xF7`** | `11110xxx` | **UTF-8 4-Byte Lead.** Sent to `put_output_char()`; enters `BUS_UTF8_PAYLOAD` expecting `3` continuation bytes. |
| **`0xF8 – 0xFE`** | `11111000..11111110` | **Reserved / Unassigned.** Ignored in `BUS_IDLE`. |
| **`0xFF`** | `11111111` | **Global Bus Reset.** Resets bus state, clears the `INPR` FIFO, and sends `CMD_RESET` to all registered peripherals. |

During `BUS_UTF8_PAYLOAD`, incoming `10xxxxxx` (`0x80–0xBF`) continuation bytes are sent to `put_output_char()` until `total_len` continuation bytes have been received, at which point the bus returns to `BUS_IDLE`. If a non-`10xxxxxx` byte arrives before the sequence finishes, the bus immediately exits `BUS_UTF8_PAYLOAD` to `BUS_IDLE` and re-processes that byte as a new top-level byte.

---

### 2.2 Peripheral Packet Header Encoding (`0x80 – 0xBF` & `0xFF`)

| Header Range | Bit Pattern | `CmdType` | Devices (`dev_id`) | Sub-Cmd (`cmd`) | Trailing Bytes | Total Packet Size |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`0x80 – 0x9F`** | `10 0 ddd cc` | `CMD_IMMEDIATE` | `0–7` | `0–3` (`cc`) | `0` | **1 byte** |
| **`0xA0 – 0xAF`** | `10 10 ddd c` | `CMD_BYTE` | `0–7` | `0–1` (`c`) | `1` (`uint8_t`) | **2 bytes** |
| **`0xB0 – 0xB7`** | `10 110 ddd` | `CMD_WORD` | `0–7` | `0` | `2` (`uint8_t[2]`) | **3 bytes** |
| **`0xB8 – 0xBF`** | `10 111 ddd` | `CMD_BURST` | `0–7` | `0` | `1` (`Len`) + `N` | **`2 + N` bytes** |
| **`0xFF`** | `1111 1111` | `CMD_RESET` | All (`0–7`) | `0` | `0` | **1 byte** |

#### Burst Length (`Len`) Rule
- The byte immediately following a `0xB8–0xBF` header (`BUS_READ_LEN`) specifies the payload length `N`.
- Values `1–255` transfer `1–255` bytes.
- Value **`0` represents `256` bytes** (`total_len = (c == 0) ? 256 : c`), allowing full 256-byte transfers with an 8-bit length byte.

---

### 2.3 Header Bit-Decoding Reference

| Packet Type | Header Mask Check | `dev_id` Extraction | `cmd` Extraction |
| :--- | :--- | :--- | :--- |
| `CMD_IMMEDIATE` | `(c & 0b11100000) == 0b10000000` | `(c & 0b00011100) >> 2` | `c & 0b00000011` |
| `CMD_BYTE` | `(c & 0b11110000) == 0b10100000` | `(c & 0b00001110) >> 1` | `c & 0b00000001` |
| `CMD_WORD` | `(c & 0b11111000) == 0b10110000` | `c & 0b00000111` | `0` |
| `CMD_BURST` | `(c & 0b11111000) == 0b10111000` | `c & 0b00000111` | `0` |

---

### 2.4 Bus State Machine (`process_out`)

```text
                  +--------------------------------------------------+
                  |                     BUS_IDLE                     |
                  |  0x00..0x7F -> Terminal                          |
                  |  0xC0..0xF7 -> Terminal + BUS_UTF8_PAYLOAD       |
                  |  0xFF       -> Global CMD_RESET                  |
                  +-----+--------------------+-----------------+-----+
                        |                    |                 |
             0x80..0x9F |         0xA0..0xB7 |      0xB8..0xBF |
           (IMMEDIATE)  |       (BYTE/WORD)  |       (BURST)   |
                        v                    |                 v
               [Dispatch(len=0)]             |        +----------------+
                        |                    |        |  BUS_READ_LEN  |
                        |                    |        |  Len=0 -> 256  |
                        |                    |        +--------+-------+
                        |                    |                 |
                        |                    v                 v
                        |        +----------------------------------+
                        |        |           BUS_PAYLOAD            |
                        |        |  Raw 0x00..0xFF -> bus_buf[idx]  |
                        |        |  Loop until idx == total_len     |
                        |        +----------------+-----------------+
                        |                         |
                        |                [Dispatch(buf, len)]
                        |                         |
                        +------------>------------+
                                     |
                                     v
                              (Auto-return to
                                 BUS_IDLE)
```

---

## 3. Input Bus Protocol (`INPR` / `INP` & `FGI`)

Because the Mano `INP` instruction has no device address operand, `INPR` uses a **256-byte ring-buffer priority FIFO** (`in_buf`, capacity 255 bytes):

1. **Peripheral Response Queuing (`send_data`):** In response to an `OUTR` command, a peripheral pushes raw 8-bit response bytes (`0x00–0xFF`) into `IoCtrl.in_buf` via `send_data(io, data)`. Returns `false` if the FIFO is full.
2. **Input Availability (`is_in_avbl` / `FGI`):** Returns `true` (`FGI = 1`) if `(in_head != in_tail)` **or** host input is ready (`is_input_available()`).
3. **Byte Retrieval (`process_in` / `INP`):**
   - If `in_head != in_tail`, pops and returns `in_buf[in_head++]` (wrapping at 256 via `uint8_t`).
   - Once `in_head == in_tail` (FIFO empty), `INPR` reverts to reading host input (`get_input_char()`).

---

## 4. Peripheral Slot Map (`dev_id` `0 – 7`)

Up to 8 peripherals can be attached to `IoCtrl` via `register_peripheral(io, dev_id, peripheral)`. All 8 slots share the same packet structure:

| `dev_id` | `CMD_IMMEDIATE` (`0x80–0x9F`) | `CMD_BYTE` (`0xA0–0xAF`) | `CMD_WORD` (`0xB0–0xB7`) | `CMD_BURST` (`0xB8–0xBF`) |
| :--- | :--- | :--- | :--- | :--- |
| **`0`** | `0x80..0x83` (`cmd 0..3`) | `0xA0..0xA1` (`cmd 0..1`) | `0xB0` | `0xB8` |
| **`1`** | `0x84..0x87` (`cmd 0..3`) | `0xA2..0xA3` (`cmd 0..1`) | `0xB1` | `0xB9` |
| **`2`** | `0x88..0x8B` (`cmd 0..3`) | `0xA4..0xA5` (`cmd 0..1`) | `0xB2` | `0xBA` |
| **`3`** | `0x8C..0x8F` (`cmd 0..3`) | `0xA6..0xA7` (`cmd 0..1`) | `0xB3` | `0xBB` |
| **`4`** | `0x90..0x93` (`cmd 0..3`) | `0xA8..0xA9` (`cmd 0..1`) | `0xB4` | `0xBC` |
| **`5`** | `0x94..0x97` (`cmd 0..3`) | `0xAA..0xAB` (`cmd 0..1`) | `0xB5` | `0xBD` |
| **`6`** | `0x98..0x9B` (`cmd 0..3`) | `0xAC..0xAD` (`cmd 0..1`) | `0xB6` | `0xBE` |
| **`7`** | `0x9C..0x9F` (`cmd 0..3`) | `0xAE..0xAF` (`cmd 0..1`) | `0xB7` | `0xBF` |

---

## 5. C Reference Header (`src/manoemu/io_ctrl.h`)

```c
#pragma once

#include <stdint.h>

typedef enum {
    CMD_IMMEDIATE,
    CMD_BYTE,
    CMD_WORD,
    CMD_BURST,
    CMD_RESET,
} CmdType;

typedef enum {
    BUS_IDLE,
    BUS_READ_LEN,
    BUS_PAYLOAD,
    BUS_UTF8_PAYLOAD,
} BusState;

typedef struct Peripheral Peripheral;
typedef struct IoCtrl IoCtrl;

typedef void (*CmdHandler)(Peripheral *self, CmdType type, uint8_t cmd, uint16_t len, uint8_t *buf);

struct Peripheral {
    bool enabled;
    uint8_t dev_id;
    void *ctx;
    IoCtrl *io;
    CmdHandler handler;
};

struct IoCtrl {
    struct System *sys;
    Peripheral *peripherals[8];

    BusState bus_state;
    CmdType cur_type;
    uint8_t cur_dev;
    uint8_t cur_cmd;
    uint16_t total_len;
    uint16_t buf_idx;
    uint8_t bus_buf[256];

    uint8_t in_buf[256];
    uint8_t in_head;
    uint8_t in_tail;
};

IoCtrl io_new(struct System *sys);
void process_out(IoCtrl *io, uint8_t c);
bool is_in_avbl(IoCtrl *io);
uint8_t process_in(IoCtrl *io);
void io_ctrl_flush();
bool send_data(IoCtrl *io, uint8_t data);

bool register_peripheral(IoCtrl *io, uint8_t dev_id, Peripheral *peripheral);
void remove_peripheral(IoCtrl *io, int dev_id);
Peripheral *get_peripheral(IoCtrl *io, int dev_id);
```

---

## Related

- [IO.md](IO.md) — Standard Mano I/O registers, flags, and interrupt-driven I/O
- [Emulator.md](Emulator.md) — Emulator execution pipeline and I/O model
