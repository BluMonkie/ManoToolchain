#include "io_ctrl.h"
#include "common/io_utils.h"
#include <stdint.h>
#include <stdio.h>

static void process_cmd(IoCtrl *io);
static void process_out_reset(IoCtrl *io);
static void process_out_idle(IoCtrl *io, uint8_t c);
static void process_out_payload(IoCtrl *io, uint8_t c);
static void process_out_read_len(IoCtrl *io, uint8_t c);

IoCtrl io_new(struct System *sys) {
    return (IoCtrl) {
        .sys = sys,
    };
}

void process_out(IoCtrl *io, uint8_t c) {
    
    if (io->bus_state == BUS_IDLE && ((c & (1u << 7)) == 0)) {
        // Normal terminal byte
        put_output_char(c);
        return;
    }
    
    if (io->bus_state == BUS_IDLE) {
        process_out_idle(io, c);
    } else if (io->bus_state == BUS_PAYLOAD) {
        process_out_payload(io, c);
    } else if (io->bus_state == BUS_READ_LEN) {
        process_out_read_len(io, c);
    }
}

bool is_in_avbl(IoCtrl *io) {
    return (io->in_head != io->in_tail) || is_input_available();
}

uint8_t process_in(IoCtrl *io) {
    if (io->in_head != io->in_tail) {
        uint8_t c = io->in_buf[io->in_head];
        io->in_head++;

        return c;
    }

    return get_input_char();
}

void io_ctrl_flush() {
    io_flush();
}

bool send_data(IoCtrl *io, uint8_t data) {
    if (io->in_head == (uint8_t)(io->in_tail + 1)) {
        // buffer full
        return false;
    }

    io->in_buf[io->in_tail++] = data;   
    return true;
}

bool register_peripheral(IoCtrl *io, uint8_t dev_id, Peripheral *peripheral) {
    if (dev_id > 14) return false;

    // deregister old peripheral
    remove_peripheral(io, dev_id);

    io->peripherals[dev_id] = peripheral;
    peripheral->io = io;

    return true;
}

void remove_peripheral(IoCtrl *io, int dev_id) {
    Peripheral *old = io->peripherals[dev_id];
    if (old != nullptr && old->handler != nullptr) {
        old->handler(old, CMD_RESET, 0, 0, nullptr);
        old->io = nullptr;
    }
    io->peripherals[dev_id] = nullptr;
}

Peripheral *get_peripheral(IoCtrl *io, int dev_id) {
    return io->peripherals[dev_id];
}

static void process_cmd(IoCtrl *io) {
    Peripheral *peripheral = io->peripherals[io->cur_dev];
    if (peripheral != nullptr && peripheral->enabled) {
        peripheral->handler(peripheral, io->cur_type, io->cur_cmd, io->total_len, io->bus_buf);
    }

    io->bus_state = BUS_IDLE;
    io->buf_idx = 0;
    io->total_len = 0;
}

static void process_out_reset(IoCtrl *io) {
    io->bus_state = BUS_IDLE;
    io->total_len = 0;
    io->buf_idx = 0;
    io->cur_cmd = 0;
    io->cur_dev = 0;
    io->cur_type = CMD_IMMEDIATE;
    io->in_head = 0;
    io->in_tail = 0;

    for (int i = 0; i < 15; i++) {
        Peripheral *p = io->peripherals[i];
        if (p != nullptr && p->handler != nullptr) {
            p->handler(p, CMD_RESET, 0, 0, nullptr);
        }
    }
}

static void process_out_idle(IoCtrl *io, uint8_t c) {
    if ((c & 0b1100'0000) == 0b1000'0000) {
        // Immediate signal
        uint8_t dev_id = (c & 0b0011'1000) >> 3;
        uint8_t cmd = (c & 0b0000'0111);

        io->cur_type = CMD_IMMEDIATE;
        io->cur_dev = dev_id;
        io->cur_cmd = cmd;

        process_cmd(io);
    } else if ((c & 0b1110'0000) == 0b1100'0000) {
        // Byte signal
        uint8_t dev_id = (c & 0b0001'1100) >> 2;
        uint8_t cmd = (c & 0b0000'0011);

        io->cur_type = CMD_BYTE;
        io->cur_dev = dev_id;
        io->cur_cmd = cmd;
        io->total_len = 1;
        io->bus_state = BUS_PAYLOAD;
    } else if ((c & 0b1111'0000) == 0b1110'0000) {
        // Word signal
        uint8_t dev_id = (c & 0b0000'1110) >> 1;
        uint8_t cmd = (c & 0b0000'0001);

        io->cur_type = CMD_WORD;
        io->cur_dev = dev_id;
        io->cur_cmd = cmd;
        io->total_len = 2;
        io->bus_state = BUS_PAYLOAD;
    } else if (c == 0xFF) {
        // Reset signal
        process_out_reset(io);
        return;
    } else if ((c & 0b1111'0000) == 0b1111'0000) {
        // Burst signal
        uint8_t dev_id = (c & 0b0000'1111);

        io->cur_type = CMD_BURST;
        io->cur_dev = dev_id;
        io->cur_cmd = 0;
        io->bus_state = BUS_READ_LEN;
    }
}

static void process_out_payload(IoCtrl *io, uint8_t c) {
    io->bus_buf[io->buf_idx++] = c;
    if (io->buf_idx == io->total_len) {
        process_cmd(io);
    }
}

static void process_out_read_len(IoCtrl *io, uint8_t c) {
    io->total_len = (c == 0) ? 256 : c;
    io->buf_idx = 0;
    io->bus_state = BUS_PAYLOAD;    
}