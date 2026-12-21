#pragma once

#include "common/vector.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Symbol Symbol;

typedef struct {
    const char *start;
    size_t len;
    size_t line;
} StringSlice;

typedef enum {
    // Operators
    // Single character
    TOKEN_PLUS, TOKEN_STAR, TOKEN_PERCENT,
    TOKEN_TILDE, TOKEN_CARET,
    // One or two characters
    TOKEN_MINUS, TOKEN_ARROW,
    TOKEN_SLASH, TOKEN_BANG,
    TOKEN_EQUAL, TOKEN_EQUAL_EQUAL, TOKEN_BANG_EQUAL,
    TOKEN_AMP, TOKEN_PIPE,
    TOKEN_AMP_AMP, TOKEN_PIPE_PIPE,
    TOKEN_LESS, TOKEN_GREATER,
    TOKEN_LESS_EQUAL, TOKEN_GREATER_EQUAL,
    TOKEN_LESS_LESS, TOKEN_GREATER_GREATER,
    
    // Special operators
    TOKEN_AT,
    
    // Literals and identifiers
    TOKEN_IDENTIFIER, TOKEN_NUMBER, TOKEN_STRING,
    
    // Keywords
    TOKEN_VAR, TOKEN_FUN, TOKEN_STRUCT, TOKEN_ENUM, TOKEN_ASM, TOKEN_IF, TOKEN_ELSE, TOKEN_WHILE, TOKEN_REPEAT,
    TOKEN_TRUE, TOKEN_FALSE, TOKEN_AS, TOKEN_BREAK, TOKEN_CONTINUE, TOKEN_RETURN, TOKEN_STATIC,
    
    // Punctuation
    TOKEN_COMMA, TOKEN_DOT, TOKEN_DOT_DOT,
    TOKEN_COLON, TOKEN_SEMICOLON,
    TOKEN_LEFT_PAREN, TOKEN_RIGHT_PAREN,
    TOKEN_LEFT_BRACE, TOKEN_RIGHT_BRACE,
    TOKEN_LEFT_BRACKET, TOKEN_RIGHT_BRACKET,

    // Special tokens
    TOKEN_ASM_BLOCK, TOKEN_EOF,
} TokenType;

typedef struct {
    TokenType type;
    StringSlice lexeme;
    union {
        struct {
            int64_t value;
            bool is_signed;
        } number;
        Vector str;
    } data;
} Token;

static inline const char *token_type_lexeme(TokenType type) {
    static const char *names[] = {
        [TOKEN_PLUS]          = "+",
        [TOKEN_MINUS]         = "-",
        [TOKEN_STAR]          = "*",
        [TOKEN_PERCENT]       = "%",
        [TOKEN_TILDE]         = "~",
        [TOKEN_SLASH]         = "/",
        [TOKEN_BANG]          = "!",
        [TOKEN_EQUAL]         = "=",
        [TOKEN_EQUAL_EQUAL]   = "==",
        [TOKEN_BANG_EQUAL]    = "!=",
        [TOKEN_AMP]           = "&",
        [TOKEN_PIPE]          = "|",
        [TOKEN_AMP_AMP]       = "&&",
        [TOKEN_PIPE_PIPE]     = "||",
        [TOKEN_CARET]         = "^",
        [TOKEN_LESS]          = "<",
        [TOKEN_GREATER]       = ">",
        [TOKEN_LESS_EQUAL]    = "<=",
        [TOKEN_GREATER_EQUAL] = ">=",
        [TOKEN_LESS_LESS]     = "<<",
        [TOKEN_GREATER_GREATER]= ">>",
        [TOKEN_COMMA]         = ",",
        [TOKEN_DOT]           = ".",
        [TOKEN_DOT_DOT]       = "..",
        [TOKEN_ARROW]         = "->",

        [TOKEN_AT]            = "@",

        [TOKEN_IDENTIFIER]    = "identifier",
        [TOKEN_NUMBER]        = "number",
        [TOKEN_STRING]        = "string",

        [TOKEN_VAR]           = "var",
        [TOKEN_FUN]           = "fun",
        [TOKEN_STRUCT]        = "struct",
        [TOKEN_ENUM]          = "enum",
        [TOKEN_ASM]           = "asm",
        [TOKEN_IF]            = "if",
        [TOKEN_ELSE]          = "else",
        [TOKEN_WHILE]         = "while",
        [TOKEN_REPEAT]        = "repeat",
        [TOKEN_TRUE]          = "true",
        [TOKEN_FALSE]         = "false",
        [TOKEN_AS]            = "as",
        [TOKEN_BREAK]         = "break",
        [TOKEN_CONTINUE]      = "continue",
        [TOKEN_RETURN]        = "return",
        [TOKEN_STATIC]        = "static",
        
        [TOKEN_COLON]         = ":",
        [TOKEN_SEMICOLON]     = ";",
        [TOKEN_LEFT_PAREN]    = "(",
        [TOKEN_RIGHT_PAREN]   = ")",
        [TOKEN_LEFT_BRACE]    = "{",
        [TOKEN_RIGHT_BRACE]   = "}",
        [TOKEN_LEFT_BRACKET]  = "[",
        [TOKEN_RIGHT_BRACKET] = "]",
        
        [TOKEN_ASM_BLOCK]     = "asm block",
        [TOKEN_EOF]           = "EOF",
    };

    if ((size_t)type >= sizeof(names) / sizeof(names[0]))
        return "unknown";

    return names[type] ? names[type] : "unknown";
}

typedef enum {
    INST_MEM_AND,
    INST_MEM_ADD,
    INST_MEM_LDA,
    INST_MEM_STA,
    INST_MEM_BUN,
    INST_MEM_BSA,
    INST_MEM_ISZ,

    INST_REG_CLA,
    INST_REG_CLE,
    INST_REG_CMA,
    INST_REG_CME,
    INST_REG_CIR,
    INST_REG_CIL,
    INST_REG_INC,
    INST_REG_SPA,
    INST_REG_SNA,
    INST_REG_SZA,
    INST_REG_SZE,
    INST_REG_HLT,

    INST_IO_INP,
    INST_IO_OUT,
    INST_IO_SKI,
    INST_IO_SKO,
    INST_IO_ION,
    INST_IO_IOF,

    INST_PSI_ORG,
    INST_PSI_DEC,
    INST_PSI_HEX,
    INST_PSI_END,

    INST_ASM,
} ManoInstType;

typedef struct {
    const char *label;
    ManoInstType type;
    bool indirect;
    const char *argument;
    const char *comment;
} ManoInst;

typedef struct ManoType ManoType;

typedef enum {
    TYPE_VOID,
    TYPE_PRIMITIVE,
    TYPE_ARRAY,
    TYPE_POINTER,
    TYPE_STRUCT,
    TYPE_ENUM,
    TYPE_FUN,
    TYPE_INVALID,
} ManoTypeKind;

typedef enum {
    PRIMITIVE_I16, PRIMITIVE_U16, PRIMITIVE_BOOL,
} PrimitiveType;

typedef struct {
    ManoType *type;
    size_t size;
    bool is_slice;
} ArrayType;

typedef struct {
    ManoType *type;
} PointerType;

typedef struct {
    Symbol *struct_sym;
} StructType;

typedef struct {
    Symbol *enum_sym;
} EnumType;

typedef struct {
    Vector parameter_types;
    ManoType *return_type;
} FunType;

struct ManoType {
    ManoTypeKind kind;
    union {
        PrimitiveType primitive;
        PointerType pointer;
        ArrayType array;
        StructType str;
        EnumType enum_type;
        FunType fun;
    };
};

static const ManoType VOID_TYPE = { .kind = TYPE_VOID };
static const ManoType INVALID_TYPE = { .kind = TYPE_INVALID };

static inline bool sl_equal(StringSlice s1, StringSlice s2) {
    return s1.len == s2.len && strncmp(s1.start, s2.start, s1.len) == 0;
}

typedef enum {
    VISIT_UNVISITED,
    VISIT_VISITING,
    VISIT_VISITED,
} VisitState;

#ifdef __cplusplus
}
#endif
