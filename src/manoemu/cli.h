#pragma once


#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool had_error;
    
    bool print_help;
    bool print_version;
    char *input_file_path;
    uint64_t freq;
} CliOptions;

CliOptions parse_cli_arguments(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
}
#endif
