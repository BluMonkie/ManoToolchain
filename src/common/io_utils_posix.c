#if defined(__unix__) || defined(__APPLE__)

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#include <signal.h>

#include "io_utils.h"

static struct termios original_termios;
static bool terminal_initialized = false;
static bool input_eof = false;

static void restore_terminal(void) {
    if (!terminal_initialized) {
        return;
    }

    if (tcsetattr(STDIN_FILENO, TCSANOW, &original_termios) == -1) {
        perror("Failed to restore terminal settings");
    }

    terminal_initialized = false;
}

static void handle_sigint(int sig) {
    (void)sig;
    restore_terminal();
    _exit(128 + sig);
}

void io_init(void) {
    // Disable output buffering
    setvbuf(stdout, NULL, _IOFBF, BUFSIZ);

    // Only configure raw mode if stdin is an interactive terminal (skip for pipes/files)
    if (isatty(STDIN_FILENO) && !terminal_initialized) {
        if (tcgetattr(STDIN_FILENO, &original_termios) == -1) {
            perror("tcgetattr");
            exit(EXIT_FAILURE);
        }

        struct termios terminal = original_termios;

        // Ensure Enter ('\r') maps to '\n' on input, and '\n' outputs as '\r\n'
        terminal.c_iflag |= ICRNL;
        terminal.c_oflag |= (OPOST | ONLCR);

        // Disable line buffering, automatic echo, and OS signal handling (Ctrl+C -> 0x03)
        terminal.c_lflag &= ~(ICANON | ECHO);

        // Return from read() as soon as 1 byte is available
        terminal.c_cc[VMIN] = 1;
        terminal.c_cc[VTIME] = 0;

        if (tcsetattr(STDIN_FILENO, TCSANOW, &terminal) == -1) {
            perror("tcsetattr");
            exit(EXIT_FAILURE);
        }

        terminal_initialized = true;

        if (atexit(restore_terminal) != 0) {
            restore_terminal();
            fprintf(stderr, "Failed to register terminal cleanup.\n");
            exit(EXIT_FAILURE);
        }
        signal(SIGINT, handle_sigint);
    }
}

void io_cleanup(void) {
    fflush(stdout);
    restore_terminal();
}

void io_flush(void) {
    fflush(stdout);
}

bool is_input_available(void) {
    if (input_eof) {
        return false;
    }

    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);

    struct timeval timeout = {
        .tv_sec = 0,
        .tv_usec = 0
    };

    int result;
    do {
        result = select(STDIN_FILENO + 1, &fds, NULL, NULL, &timeout);
    } while (result == -1 && errno == EINTR);

    if (result == -1) {
        perror("select");
        return false;
    }

    return result > 0 && FD_ISSET(STDIN_FILENO, &fds);
}

char get_input_char(void) {
    if (input_eof) {
        return '\0';
    }

    char c;
    ssize_t result;

    do {
        result = read(STDIN_FILENO, &c, 1);
    } while (result == -1 && errno == EINTR);

    if (result != 1) {
        input_eof = true;
        return '\0';
    }

    // Normalize POSIX DEL (0x7F) Backspace to '\b' (0x08) to match Windows
    if ((unsigned char)c == 0x7F) {
        return '\b';
    }

    return c;
}

void put_output_char(char c) {
    if (c == '\0') return;
    putchar((unsigned char)c);
}

uint64_t now_us() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000ULL);
}

void sleep_ms(int ms) { usleep(ms * 1000); }

#endif
