#include <stdbool.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#include "lexer.h"
#include "defs.h"
#include "common/vector.h"

static void scan_token(LexerState *state);
static void scan_identifier(LexerState *state);
static void scan_asm(LexerState *state);
static void scan_number(LexerState *state, char first);
static void scan_character_literal(LexerState *state);
static void scan_string_literal(LexerState *state);
static char escape_character(LexerState *state);
static void skip_single_comment(LexerState *state);

static char advance(LexerState *state);
static char peek(LexerState *state);
static char previous(LexerState *state);
static bool check(LexerState *state, char c);
static bool match(LexerState *state, char c);
static void consume(LexerState *state, char c);

static void add_token(LexerState *state, TokenType type);
static void add_number_token(LexerState *state, int64_t number, bool is_signed);

static TokenType match_lexeme_type(const char *str, size_t len);
static void skip_whitespace(LexerState *state);

static bool is_alpha(char c);
static bool is_number(char c);
static bool is_alphanumeric(char c);
static int hex_value_digit(char c);
static bool is_at_end(LexerState *state);

static void error(LexerState *state, const char *msg, ...);

typedef struct {
    const char *str;
    TokenType type;
} Keyword;

static const Keyword KEYWORDS[] = {
    {"var", TOKEN_VAR},
    {"fun", TOKEN_FUN},
    {"struct", TOKEN_STRUCT},
    {"enum", TOKEN_ENUM},
    {"asm", TOKEN_ASM},
    {"if", TOKEN_IF},
    {"else", TOKEN_ELSE},
    {"while", TOKEN_WHILE},
    {"repeat", TOKEN_REPEAT},
    {"true", TOKEN_TRUE},
    {"false", TOKEN_FALSE},
    {"as", TOKEN_AS},
    {"break", TOKEN_BREAK},
    {"continue", TOKEN_CONTINUE},
    {"return", TOKEN_RETURN},
    {"static", TOKEN_STATIC},
};

LexerState lexer_new(const char *src) {
    return (LexerState) {
        .src = src,
        .begin = 0,
        .current = 0,
        .tokens = vector_new(sizeof(Token)),
        .had_error = false,
        .line = 1,
    };
}

void scan_tokens(LexerState *state) {
    while (!is_at_end(state)) {
        state->begin = state->current;
        scan_token(state);
    }
    add_token(state, TOKEN_EOF);
}

static void scan_token(LexerState *state) {
    char c = advance(state);

    if (is_alpha(c)) {
        scan_identifier(state);
        return;
    }

    if (is_number(c)) {
        scan_number(state, c);
        return;
    }

    switch (c) {
        case '+':
            add_token(state, TOKEN_PLUS);
            break;
        case '*':
            add_token(state, TOKEN_STAR);
            break;
        case '/':
            if (match(state, '/')) {
                skip_single_comment(state);
            } else {
                add_token(state, TOKEN_SLASH);
            }
            break;
        case '%':
            add_token(state, TOKEN_PERCENT);
            break;
        case '~':
            add_token(state, TOKEN_TILDE);
            break;
        case '-':
            if (match(state, '>')) {
                add_token(state, TOKEN_ARROW);
            } else {
                add_token(state, TOKEN_MINUS);
            }
            break;
        case '=':
            if (match(state, '=')) {
                add_token(state, TOKEN_EQUAL_EQUAL);
            } else {
                add_token(state, TOKEN_EQUAL);
            }
            break;
        case '!':
            if (match(state, '=')) {
                add_token(state, TOKEN_BANG_EQUAL);
            } else {
                add_token(state, TOKEN_BANG);
            }
            break;
        case '&':
            if (match(state, '&')) {
                add_token(state, TOKEN_AMP_AMP);
            } else {
                add_token(state, TOKEN_AMP);
            }
            break;
        case '|':
            if (match(state, '|')) {
                add_token(state, TOKEN_PIPE_PIPE);
            } else {
                add_token(state, TOKEN_PIPE);
            }
            break;
        case '^':
            add_token(state, TOKEN_CARET);
            break;
        case '<':
            if (match(state, '=')) {
                add_token(state, TOKEN_LESS_EQUAL);
            } else if (match(state, '<')) {
                add_token(state, TOKEN_LESS_LESS);
            } else {
                add_token(state, TOKEN_LESS);
            }
            break;
        case '>':
            if (match(state, '=')) {
                add_token(state, TOKEN_GREATER_EQUAL);
            } else if (match(state, '>')) {
                add_token(state, TOKEN_GREATER_GREATER);
            } else {
                add_token(state, TOKEN_GREATER);
            }
            break;
        case '@':
            add_token(state, TOKEN_AT);
            break;
        case ',':
            add_token(state, TOKEN_COMMA);
            break;
        case '.':
            if (match(state, '.')) {
                add_token(state, TOKEN_DOT_DOT);
            } else {
                add_token(state, TOKEN_DOT);
            }
            break;
        case ':':
            add_token(state, TOKEN_COLON);
            break;
        case ';':
            add_token(state, TOKEN_SEMICOLON);
            break;
        case '(':
            add_token(state, TOKEN_LEFT_PAREN);
            break;
        case ')':
            add_token(state, TOKEN_RIGHT_PAREN);
            break;
        case '{':
            add_token(state, TOKEN_LEFT_BRACE);
            break;
        case '}':
            add_token(state, TOKEN_RIGHT_BRACE);
            break;
        case '[':
            add_token(state, TOKEN_LEFT_BRACKET);
            break;
        case ']':
            add_token(state, TOKEN_RIGHT_BRACKET);
            break;
        case '\'':
            scan_character_literal(state);
            break;
        case '"':
            scan_string_literal(state);
            break;
        case ' ':
        case '\t':
        case '\r':
        case '\n':
            break;
        default:
            error(state, "Unexpected character: %c", c);
            break;
    }
}

static void scan_identifier(LexerState *state) {
    while (is_alphanumeric(peek(state))) {
        advance(state);
    }

    const char *start = state->src + state->begin;
    size_t len = state->current - state->begin;

    TokenType type = match_lexeme_type(start, len);

    add_token(state, type);
    
    if (type == TOKEN_ASM) {
        scan_asm(state);   
    }
}

static void scan_asm(LexerState *state) {
    skip_whitespace(state);
    
    state->begin = state->current;
    consume(state, '{');
    add_token(state, TOKEN_LEFT_BRACE);

    state->begin = state->current;

    while (!is_at_end(state) && !check(state, '}')) {
        advance(state);
    }

    add_token(state, TOKEN_ASM_BLOCK);
}

static void scan_number(LexerState *state, char first) {
    int64_t num = first - '0';

    while (is_number(peek(state))) {
        char c = advance(state);
        num = num * 10 + (c - '0');
    }
    bool is_signed = !match(state, 'u');

    add_number_token(state, num, is_signed);
}

static void scan_character_literal(LexerState *state) {
    if (is_at_end(state)) {
        error(state, "expected character, got EOF");
        return;
    }
    unsigned char c = (unsigned char) advance(state);

    if (c == '\\') {
        c = escape_character(state);
    }

    consume(state, '\'');

    add_number_token(state, c, false);
}

static void scan_string_literal(LexerState *state) {
    Vector sb = vector_new(sizeof(char));

    while (!is_at_end(state) && !match(state, '"')) {
        unsigned char c = (unsigned char) advance(state);

        if (c == '\\') {        
            c = escape_character(state);
        }

        vector_push(&sb, &c);
    }

    if (is_at_end(state) && previous(state) != '"') {
        error(state, "unterminated string");
        return;
    }

    Token token = {
        .lexeme = (StringSlice) {
            .start = state->src + state->begin,
            .len = state->current - state->begin,
            .line = state->line,
        },
        .type = TOKEN_STRING,
        .data = {
            .str = sb,
        }
    };

    vector_push(&state->tokens, &token);    
}

static char escape_character(LexerState *state) {
    if (is_at_end(state)) {
        error(state, "expected character, got EOF");
        return '\0';
    }

    char c;
    char c1 = advance(state);

    switch (c1) {
        case 'n':
            c = '\n';
            break;
        case 'r':
            c = '\r';
            break;
        case 't':
            c = '\t';
            break;
        case '0':
            c = '\0';
            break;
        case '\\':
            c = '\\';
            break;
        case '\'':
            c = '\'';
            break;
        case '\"':
            c = '\"';
            break;
        case 'e':
            c = '\x1b';
            break;
        case 'b':
            c = '\b';
            break;
        case 'x': {
            if (is_at_end(state)) {
                error(state, "unterminated hex escape sequence");
                return '\0';
            }
            int h1 = hex_value_digit(advance(state));
            
            if (is_at_end(state)) {
                error(state, "unterminated hex escape sequence");
                return '\0';
            }
            int h2 = hex_value_digit(advance(state));

            if (h1 < 0 || h2 < 0) {
                error(state, "invalid hex escape sequence; expected two hex digits");
                c = '\0';
            } else {
                c = (char) ((h1 << 4) | h2);
            }
            break;
        }
        default:
            error(state, "unsupported escape code \\%c", c1);
            c = '\0';
    }

    return c;
}

static void skip_single_comment(LexerState *state) {
    while (!is_at_end(state) && !check(state, '\n')) {
        advance(state);
    }
}

static char advance(LexerState *state) {
    char c = state->src[state->current++];
    if (c == '\n') state->line++;
    return c;
}

static char peek(LexerState *state) {
    if (is_at_end(state)) {
        return '\0';
    }
    return state->src[state->current];
}

static char previous(LexerState *state) {
    return state->src[state->current - 1];
}

static bool check(LexerState *state, char c) {
    return peek(state) == c;
}

static bool match(LexerState *state, char c) {
    if (check(state, c)) {
        advance(state);
        return true;
    }
    return false;
}

static void consume(LexerState *state, char c) {
    if (!match(state, c)) {
        char curr = peek(state);
        error(state, "Expected %c, got %s", c, curr == '\0' ? "EOF" : &curr);
    }
}

static void add_token(LexerState *state, TokenType type) {
    Token token = {
        .lexeme = (StringSlice) {
            .start = state->src + state->begin,
            .len = state->current - state->begin,
            .line = state->line,
        },
        .type = type,
    };

    vector_push(&state->tokens, &token);
}

static void add_number_token(LexerState *state, int64_t number, bool is_signed) {
    Token token = {
        .lexeme = (StringSlice) {
            .start = state->src + state->begin,
            .len = state->current - state->begin,
            .line = state->line,
        },
        .type = TOKEN_NUMBER,
        .data = {
            .number = {
                .value = number,
                .is_signed = is_signed,
            }
        },
    };

    vector_push(&state->tokens, &token);
}

static TokenType match_lexeme_type(const char *str, size_t len) {
    size_t length = sizeof(KEYWORDS) / sizeof(Keyword);

    for (size_t i = 0; i < length; i++) {
        const Keyword *keyword = &KEYWORDS[i];
        if (strlen(keyword->str) == len && strncmp(str, keyword->str, len) == 0) {
            return keyword->type;
        }
    }

    return TOKEN_IDENTIFIER;
}

static void skip_whitespace(LexerState *state) {
    while (peek(state) == ' ' || peek(state) == '\t' || peek(state) == '\n' || peek(state) == '\r') {
        advance(state);
    }
}

static bool is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_number(char c) {
    return c >= '0' && c <= '9';
}

static bool is_alphanumeric(char c) {
    return is_alpha(c) || is_number(c);
}

static int hex_value_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    } else if (c >= 'a' && c <= 'f') {
        return c - 'a';
    } else if (c >= 'A' && c <= 'F') {
        return c - 'A';
    }
    return -1;
}


static bool is_at_end(LexerState *state) {
    return state->src[state->current] == '\0';
}

static void error(LexerState *state, const char *msg, ...) {
    state->had_error = true;

    va_list args;
    va_start(args, msg);

    fprintf(stderr, "ERROR: ");
    vfprintf(stderr, msg, args);
    fprintf(stderr, "\n");

    va_end(args);
}