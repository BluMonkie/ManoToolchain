#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/file.h"
#include "common/io_utils.h"
#include "executor.h"
#include "io_ctrl.h"
#include "cli.h"

static void print_help() {
    printf("ManoEMU - A mano basic assembly assembler\n");
    printf("Usage: manoemu [options] input_file.mano\n");
    printf("Valid options: --help, --version, --freq freq_in_hz\n");
}

static void print_version() {
    printf("ManoEMU - A mano basic instruction emulator\n");
    printf("Version v1.0.0\n");
}

static bool in_avbl_handler(void *) {
    return is_input_available();
}

static char input_handler(void *) {
    return get_input_char();
}

static void output_handler(void *, char c) {
    put_output_char(c);
}

static void io_flush_handler(void *) {
    io_flush();
}

int main(int argc, char **argv) {
    CliOptions options = parse_cli_arguments(argc, argv);

    if (options.had_error) {
        exit(EXIT_FAILURE);
    }

    if (options.print_help) {
        print_help();
        exit(EXIT_SUCCESS);
    }

    if (options.print_version) {
        print_version();
        exit(EXIT_SUCCESS);
    }

    if (options.input_file_path == NULL) {
        fprintf(stderr, "ERROR: Missing source file. See manoemu --help.\n");
        exit(EXIT_FAILURE);
    }

    io_init();
    System system = {
        .freq = options.freq,
    };
    system.io = io_new(&system, (RawIoHandler) {
        .in_avbl_handler = in_avbl_handler,
        .in_handler = input_handler,
        .out_handler = output_handler,
        .io_flush_handler = io_flush_handler,
    });

    uint16_t *prog;
    size_t prog_len;
    bool success = read_buffer16_be(options.input_file_path, &prog, &prog_len);

    if (!success || prog_len > MANO_MEMORY_SIZE) {
        abort();
    }

    memcpy(system.mem.data, prog, prog_len * sizeof(Word));
    free(prog);
    execute_instructions(&system);
}