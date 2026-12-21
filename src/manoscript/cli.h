#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool had_error;
    bool debug;
    bool print_help;
    bool print_version;
    bool dump_tokens;
    bool dump_ast;
    bool optimize;
    char *input_file_path;
    char *output_file_path;
} CliOptions;

CliOptions parse_cli_arguments(int argc, char **argv);

#ifdef __cplusplus
}
#endif
