#if defined(_WIN32)

#include <stdio.h>
#include <signal.h>
#include <windows.h>

#include "io_utils.h"

static HANDLE hStdin;
static HANDLE hStdout;
static DWORD original_mode_stdin;
static DWORD original_mode_stdout;
static UINT original_in_cp;
static UINT original_out_cp;
static bool is_console_in = false;
static bool is_console_out = false;
static bool input_eof = false;
static bool skip_next_lf = false;

static void handle_sigint(int sig) {
    (void)sig;
    io_cleanup();
    _exit(130);
}

void io_init() {
    // Disable input buffering and enable ansi escape sequences
    hStdin = GetStdHandle(STD_INPUT_HANDLE);
    hStdout = GetStdHandle(STD_OUTPUT_HANDLE);
    
    if (GetConsoleMode(hStdin, &original_mode_stdin)) {
        is_console_in = true;

        DWORD raw_mode_in = original_mode_stdin;
    
        raw_mode_in &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
        raw_mode_in |= ENABLE_VIRTUAL_TERMINAL_INPUT;
        
        SetConsoleMode(hStdin, raw_mode_in);
        original_in_cp = GetConsoleCP();
        SetConsoleCP(CP_UTF8);
    }
    
    
    // enable output buffering and enable ansi escape sequences
    setvbuf(stdout, NULL, _IOFBF, BUFSIZ);
    
    if (GetConsoleMode(hStdout, &original_mode_stdout)) {
        is_console_out = true;

        DWORD raw_mode_out = original_mode_stdout;
        raw_mode_out |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        
        SetConsoleMode(hStdout, raw_mode_out);
        original_out_cp = GetConsoleOutputCP();
        SetConsoleOutputCP(CP_UTF8);
    }

    if (atexit(io_cleanup) != 0) {
        fprintf(stderr, "Failed to register terminal cleanup.\n");
        io_cleanup();
        exit(EXIT_FAILURE);
    }
    signal(SIGINT, handle_sigint);
}

void io_cleanup() {
    fflush(stdout);
    if (is_console_in) { 
        SetConsoleMode(hStdin, original_mode_stdin);
        SetConsoleCP(original_in_cp);
    }
    if (is_console_out) { 
        SetConsoleMode(hStdout, original_mode_stdout);
        SetConsoleCP(original_out_cp);
    }
}

void io_flush(void) {
    fflush(stdout);
}

bool is_input_available() {
    if (input_eof) return false;

    // in case input is not a terminal interface
    if (!is_console_in) {
        DWORD type = GetFileType(hStdin);
        if (type == FILE_TYPE_PIPE) {
            DWORD bytes_avail = 0;
            if (!PeekNamedPipe(hStdin, NULL, 0, NULL, &bytes_avail, NULL)) {
                input_eof = true;
                return false;
            }
            return bytes_avail > 0;
        }

        if (type == FILE_TYPE_DISK) {
            LARGE_INTEGER pos = {0}, size = {0};
            if (SetFilePointerEx(hStdin, (LARGE_INTEGER){0}, &pos, FILE_CURRENT) &&
                GetFileSizeEx(hStdin, &size)) {
                if (pos.QuadPart >= size.QuadPart) {
                    input_eof = true;
                    return false;
                }
                return true;
            }
        }

        return false;
    }

    if (WaitForSingleObject(hStdin, 0) != WAIT_OBJECT_0) {
        return false;
    }

    DWORD num_events;
    if (!GetNumberOfConsoleInputEvents(hStdin, &num_events) || num_events == 0) {
        return false;
    } 

    INPUT_RECORD records[16];
    DWORD events_read = 0;
    if (PeekConsoleInputA(hStdin, records, 16, &events_read)) {
        for (DWORD i = 0; i < events_read; i++) {
            if (records[i].EventType == KEY_EVENT && records[i].Event.KeyEvent.bKeyDown) {
                return true;
            }
        }

        FlushConsoleInputBuffer(hStdin);
    }

    return false;
}

char get_input_char() {
    if (input_eof) {
        return '\0';
    }

    char c;
    DWORD read;
    
    bool ok = is_console_in
                ? ReadConsoleA(hStdin, &c, 1, &read, NULL) && read > 0 
                : ReadFile(hStdin, &c, 1, &read, NULL) && read > 0;

    // If the last char was '\r' in a pipe/file and this one is '\n', read one more byte
    if (ok && skip_next_lf) {
        skip_next_lf = false;
        if (c == '\n') {
            ok = ReadFile(hStdin, &c, 1, &read, NULL) && read > 0;
        }
    }

    if (!ok) {
        input_eof = true;
        return '\0';
    }

    if (c == '\r') {
        if (!is_console_in) {
            skip_next_lf = true;
        }
        return '\n';
    }

    return c;
}

void put_output_char(char c) {
    if (c == '\0') return;
    putchar((unsigned char) c);
}

uint64_t now_us() {
    static LARGE_INTEGER freq = {0};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return (uint64_t)((counter.QuadPart * 1000000ULL) / freq.QuadPart);
}

void sleep_ms(int ms) { Sleep(ms); }

#endif