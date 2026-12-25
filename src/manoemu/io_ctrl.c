#include "io_ctrl.h"
#include <assert.h>
#include <stdint.h>

static void process_cmd(IoCtrl *io);
static void process_out_reset(IoCtrl *io);
static void process_out_idle(IoCtrl *io, uint8_t c);
static void process_out_payload_utf8(IoCtrl *io, uint8_t c);
static void process_out_payload(IoCtrl *io, uint8_t c);
static void process_out_read_len(IoCtrl *io, uint8_t c);

IoCtrl io_new(struct System *sys, RawIoHandler io_handler) {
    assert(io_handler.in_avbl_handler != nullptr && io_handler.in_handler != nullptr && io_handler.out_handler != nullptr && io_handler.io_flush_handler != nullptr);

    return (IoCtrl) {
        .sys = sys,
        .raw_io = io_handler,
    };
}

void process_out(IoCtrl *io, uint8_t c) {
    if (io->bus_state == BUS_IDLE) {
        process_out_idle(io, c);
    } else if (io->bus_state == BUS_UTF8_PAYLOAD) {
        process_out_payload_utf8(io, c);
    } else if (io->bus_state == BUS_PAYLOAD) {
        process_out_payload(io, c);
    } else if (io->bus_state == BUS_READ_LEN) {
        process_out_read_len(io, c);
    }
}

bool is_in_avbl(IoCtrl *io) {
    return (io->in_head != io->in_tail) || io->raw_io.in_avbl_handler(io->raw_io.ctx);
}

uint8_t process_in(IoCtrl *io) {
    if (io->in_head != io->in_tail) {
        uint8_t c = io->in_buf[io->in_head];
        io->in_head = (io->in_head + 1) % IN_BUS_SIZE;

        return c;
    }

    return io->raw_io.in_handler(io->raw_io.ctx);
}

void io_ctrl_flush(IoCtrl *io) {
    io->raw_io.io_flush_handler(io->raw_io.ctx);
}

bool send_data(IoCtrl *io, uint8_t data) {
    if (io->in_head == (io->in_tail + 1) % IN_BUS_SIZE) {
        // buffer full
        return false;
    }

    io->in_buf[io->in_tail] = data;   
    io->in_tail = (io->in_tail + 1) % IN_BUS_SIZE;
    return true;
}

bool register_peripheral(IoCtrl *io, uint8_t dev_id, Peripheral *peripheral) {
    if (dev_id > 7) return false;

    // deregister old peripheral
    remove_peripheral(io, dev_id);

    io->peripherals[dev_id] = peripheral;
    peripheral->io = io;
    peripheral->dev_id = dev_id;

    return true;
}

void remove_peripheral(IoCtrl *io, int dev_id) {
    assert(dev_id >= 0 && dev_id <= 7);

    Peripheral *old = io->peripherals[dev_id];
    if (old != nullptr && old->handler != nullptr) {
        old->handler(old, CMD_RESET, 0, 0, nullptr);
        old->io = nullptr;
    }
    io->peripherals[dev_id] = nullptr;
}

Peripheral *get_peripheral(IoCtrl *io, int dev_id) {
    assert(dev_id >= 0 && dev_id <= 7);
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

    for (int i = 0; i < 8; i++) {
        Peripheral *p = io->peripherals[i];
        if (p != nullptr && p->handler != nullptr) {
            p->handler(p, CMD_RESET, 0, 0, nullptr);
        }
    }
}

static void process_out_idle(IoCtrl *io, uint8_t c) {
    // ASCII byte
    if (((c & (1u << 7)) == 0)) {
        io->raw_io.out_handler(io->raw_io.ctx, c);
        return;
    }

    if (c == 0xFF) {
        // Reset signal
        process_out_reset(io);
        return;
    } 

    // UTF8 2-Bytes header
    if ((c & 0b1110'0000) == (0b1100'0000)) {
        io->raw_io.out_handler(io->raw_io.ctx, c);
        io->bus_state = BUS_UTF8_PAYLOAD;
        io->buf_idx = 0; 
        io->total_len = 1;
        return;
    }

    // UTF8 3-Bytes header
    if ((c & 0b1111'0000) == (0b1110'0000)) {
        io->raw_io.out_handler(io->raw_io.ctx, c);
        io->bus_state = BUS_UTF8_PAYLOAD;
        io->buf_idx = 0; 
        io->total_len = 2;
        return;
    }

    // UTF8 4-Bytes header
    if ((c & 0b1111'1000) == (0b1111'0000)) {
        io->raw_io.out_handler(io->raw_io.ctx, c);
        io->bus_state = BUS_UTF8_PAYLOAD;
        io->buf_idx = 0; 
        io->total_len = 3;
        return;
    }

    if ((c & 0b1110'0000) == 0b1000'0000) {
        // Immediate signal
        uint8_t dev_id = (c & 0b0001'1100) >> 2;
        uint8_t cmd = (c & 0b0000'0011);

        io->cur_type = CMD_IMMEDIATE;
        io->cur_dev = dev_id;
        io->cur_cmd = cmd;

        process_cmd(io);
    } else if ((c & 0b1111'0000) == 0b1010'0000) {
        // Byte signal
        uint8_t dev_id = (c & 0b0000'1110) >> 1;
        uint8_t cmd = (c & 0b0000'0001);

        io->cur_type = CMD_BYTE;
        io->cur_dev = dev_id;
        io->cur_cmd = cmd;
        io->total_len = 1;
        io->bus_state = BUS_PAYLOAD;
    } else if ((c & 0b1111'1000) == 0b1011'0000) {
        // Word signal
        uint8_t dev_id = (c & 0b0000'0111);

        io->cur_type = CMD_WORD;
        io->cur_dev = dev_id;
        io->cur_cmd = 0;
        io->total_len = 2;
        io->bus_state = BUS_PAYLOAD;
    } else if ((c & 0b1111'1000) == 0b1011'1000) {
        // Burst signal
        uint8_t dev_id = (c & 0b0000'0111);

        io->cur_type = CMD_BURST;
        io->cur_dev = dev_id;
        io->cur_cmd = 0;
        io->bus_state = BUS_READ_LEN;
    }
}

static void process_out_payload_utf8(IoCtrl *io, uint8_t c) {
    // UTF8 continuation byte
    bool is_continutation = (c & 0b1100'0000) == (0b1000'0000);

    if (is_continutation && io->buf_idx < io->total_len) {
        io->raw_io.out_handler(io->raw_io.ctx, c);
        io->buf_idx++;
    } 
    
    // Reset bus if all bytes recieved or malformed utf8
    if (!is_continutation || io->buf_idx == io->total_len) {
        io->bus_state = BUS_IDLE;
        io->buf_idx = 0;
        io->total_len = 0;
    }

    if (!is_continutation) {
        process_out_idle(io, c);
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