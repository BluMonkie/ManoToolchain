#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IN_BUS_SIZE 4096
#define OUT_BUS_SIZE 256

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

typedef struct {
    void *ctx;
    bool (*in_avbl_handler)(void *ctx);
    void (*out_handler)(void *ctx, char c);
    char (*in_handler)(void *ctx);
    void (*io_flush_handler)(void *ctx);
} RawIoHandler;

struct IoCtrl {
    struct System *sys;
    Peripheral *peripherals[8];
    RawIoHandler raw_io;

    BusState bus_state;
    CmdType cur_type;
    uint8_t cur_dev;
    uint8_t cur_cmd;
    uint16_t total_len;
    uint16_t buf_idx;
    uint8_t bus_buf[OUT_BUS_SIZE];

    uint8_t in_buf[IN_BUS_SIZE];
    uint16_t in_head;
    uint16_t in_tail;
};

IoCtrl io_new(struct System *sys, RawIoHandler io_handler);
void process_out(IoCtrl *io, uint8_t c);
bool is_in_avbl(IoCtrl *io);
uint8_t process_in(IoCtrl *io);
void io_ctrl_flush(IoCtrl *io);
bool send_data(IoCtrl *io, uint8_t data);

bool register_peripheral(IoCtrl *io, uint8_t dev_id, Peripheral *peripheral);
void remove_peripheral(IoCtrl *io, int dev_id);
Peripheral *get_peripheral(IoCtrl *io, int dev_id);

#ifdef __cplusplus
}
#endif
