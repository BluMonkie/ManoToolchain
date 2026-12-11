#include <stddef.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>

#include "cli.h"

typedef enum {
    CLI_UNKNOWN,
    CLI_NOT_ARGUMENT,
    CLI_HELP,
    CLI_VERSION,
    CLI_FREQ,
} CliArgument;

CliArgument argument_from_string(const char *arg) {
    if (strcmp(arg, "--help") == 0) return CLI_HELP;
    else if (strcmp(arg, "--version") == 0) return CLI_VERSION;
    else if (strcmp(arg, "--freq") == 0) return CLI_FREQ;
    else if (strncmp(arg, "--", 2) == 0) return CLI_UNKNOWN;
    else return CLI_NOT_ARGUMENT;
}

CliOptions parse_cli_arguments(int argc, char **argv) {
    CliOptions options = {0};

    for (int i = 1; i < argc; i++) {
        CliArgument arg = argument_from_string(argv[i]);

        switch (arg) {
            case CLI_HELP:
                options.print_help = true;
                break;
            case CLI_VERSION:
                options.print_version = true;
                break;
            case CLI_FREQ: {
                if (i == argc - 1) {
                    options.had_error = true;
                    fprintf(stderr, "ERROR: Missing frequency (Hz) after --freq. See manoemu --help.\n");
                    break;
                }
                char *arg = argv[++i];

                // Skip leading whitespace to check for a negative sign
                while (*arg == ' ' || *arg == '\t') arg++;

                if (*arg == '-' || *arg == '\0') {
                    options.had_error = true;
                    fprintf(stderr, "ERROR: Frequency must be a positive integer.\n");
                    break;
                }

                errno = 0;
                char* endptr;
                uint64_t val = strtoull(arg, &endptr, 10);

                if (errno == ERANGE) {
                    options.had_error = true;
                    fprintf(stderr, "Number out of range.\n");
                } else if (endptr == arg) {
                    options.had_error = true;
                    fprintf(stderr, "No digits were found.\n");
                } else if (*endptr != '\0') {
                    options.had_error = true;
                    fprintf(stderr, "Stopped at non-numeric character: %s\n", endptr);
                } else {
                    options.freq = val;
                }
                break;
            }
            case CLI_UNKNOWN:
                options.had_error = true;
                fprintf(stderr, "ERROR: Unknown CLI option %s. See manoemu --help.\n", argv[i]);
                break;
            case CLI_NOT_ARGUMENT:
                if (options.input_file_path != NULL) {
                    fprintf(stderr, "ERROR: Multiple input files specified.\n");
                    options.had_error = true;
                    break;
                }
                options.input_file_path = argv[i];
                break;
        }
    }

    return options;
}