#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void io_init();
void io_cleanup();
void io_flush();

bool is_input_available();
char get_input_char();
void put_output_char(char c);

uint64_t now_us();
void sleep_ms(int ms);

#ifdef __cplusplus
}
#endif
