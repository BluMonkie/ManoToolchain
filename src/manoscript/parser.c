#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <vadefs.h>

#include "parser.h"
#include "ast.h"
#include "defs.h"
#include "common/arena.h"
#include "common/vector.h"

static Stmt parse_decl(ParserState *state);
static Stmt parse_vardecl(ParserState *state, bool is_static);
static Stmt parse_fundecl(ParserState *state);
static Stmt parse_structdecl(ParserState *state);
static Stmt parse_enumdecl(ParserState *state);
static Stmt parse_statement(ParserState *state);
static Stmt parse_asm(ParserState *state);
static Stmt parse_block(ParserState *state);
static Stmt parse_if_stmt(ParserState *state);
static Stmt parse_while_stmt(ParserState *state);
static Stmt parse_repeat_stmt(ParserState *state);
static Stmt parse_break_stmt(ParserState *state);
static Stmt parse_continue_stmt(ParserState *state);
static Stmt parse_return_stmt(ParserState *state);

static TypeAst parse_type(ParserState *state);
static TypeAst parse_postfix_type(ParserState *state);
static TypeAst parse_pointer_type(ParserState *state, TypeAst inner);
static TypeAst parse_array_type(ParserState *state, TypeAst inner);
static TypeAst parse_primary_type(ParserState *state);
static TypeAst parse_fun_type(ParserState *state);

static Expr parse_expr(ParserState *state);
static Expr parse_assignment(ParserState *state);
static Expr parse_logical_or(ParserState *state);
static Expr parse_logical_and(ParserState *state);
static Expr parse_comparison(ParserState *state);
static Expr parse_bitwise_expr(ParserState *state);
static Expr parse_shift_expr(ParserState *state);
static Expr parse_term(ParserState *state);
static Expr parse_factor(ParserState *state);
static Expr parse_cast(ParserState *state);
static Expr parse_unary(ParserState *state);
static Expr parse_postfix(ParserState *state);
static Expr parse_call(ParserState *state, Expr expr);
static Expr parse_index(ParserState *state, Expr expr);
static Expr parse_property(ParserState *state, Expr expr);
static Expr parse_primary(ParserState *state);

static Token *advance(ParserState *state);
static Token *peek(ParserState *state);
static bool check(ParserState *state, TokenType type);
static bool match(ParserState *state, TokenType type);
static bool is_at_end(ParserState *state);

static Token *previous(ParserState *state);
static Token *consume(ParserState *state, TokenType type);

static void error(ParserState *state, int line, const char *format, ...);

ParserState parser_new() {
    return (ParserState) {
        .current = 0,
        .had_error = false,
        .arena = arena_new(),
        .statements = vector_new(sizeof(Stmt))
    };
}

Program parse_program(ParserState *state, const char *src, Vector tokens) {
    state->src = src;
    state->tokens = tokens;
    state->current = 0;

    while (!is_at_end(state)) {
        Stmt stmt = parse_decl(state);

        vector_push(&state->statements, &stmt);
    }

    return (Program) {
        .statements = state->statements,
    };
}

Program parse_program_builtin(ParserState *state, const char *src, Vector tokens) {
    Stmt begin = (Stmt) { .type = STMT_PSEUDO_EN_BUILTIN };
    Stmt end = (Stmt) { .type = STMT_PSEUDO_DIS_BUILTIN };
    
    vector_push(&state->statements, &begin);
    parse_program(state, src, tokens);
    vector_push(&state->statements, &end);

    return (Program) {
        .statements = state->statements,
    };
}

static Stmt parse_decl(ParserState *state) {
    bool is_static = match(state, TOKEN_STATIC);
    if (is_static && !check(state, TOKEN_VAR)) {
        error(state, previous(state)->lexeme.line, "illegal modifier: 'static' is only allowed before 'var' declarations");
    }

    if (match(state, TOKEN_VAR)) {
        return parse_vardecl(state, is_static);
    } else if (match(state, TOKEN_FUN)) {
        return parse_fundecl(state);
    } else if (match(state, TOKEN_STRUCT)) {
        return parse_structdecl(state);
    } else if (match(state, TOKEN_ENUM)) {
        return parse_enumdecl(state);
    } else {
        return parse_statement(state);
    }
}

static Stmt parse_vardecl(ParserState *state, bool is_static) {
    Token *var_tok = previous(state);

    Token *id = consume(state, TOKEN_IDENTIFIER);
    TypeAst *type = nullptr;
    
    if (match(state, TOKEN_COLON)) {
        TypeAst t = parse_type(state);
        type = arena_alloc_type(&state->arena, sizeof(t), &t);
    }

    Expr *init = nullptr;
    if (match(state, TOKEN_EQUAL)) {
        Expr expr = parse_expr(state);
        init = arena_alloc_type(&state->arena, sizeof(expr), &expr);
    }
    consume(state, TOKEN_SEMICOLON);

    Stmt stmt = {
        .type = STMT_VARDECL,
        .lexeme = {
            .start = var_tok->lexeme.start,
            .len = previous(state)->lexeme.start - var_tok->lexeme.start + previous(state)->lexeme.len,
            .line = var_tok->lexeme.line,
        },
        .var_decl = {
            .identifier = id,
            .type = type,
            .initializer = init,
            .is_static = is_static,
        }
    };
    return stmt;
}

static Stmt parse_structdecl(ParserState *state) {
    Token *struct_tok = previous(state);
    Token *id = consume(state, TOKEN_IDENTIFIER);
    consume(state, TOKEN_LEFT_BRACE);

    Vector fields = vector_new(sizeof(StructField));

    while (!is_at_end(state) && !match(state, TOKEN_RIGHT_BRACE)) {
        Token *id = consume(state, TOKEN_IDENTIFIER);
        
        consume(state, TOKEN_COLON);
        TypeAst type = parse_type(state);
        TypeAst *type_ptr = arena_alloc_type(&state->arena, sizeof(type), &type);

        vector_push(&fields, &(StructField) {
            .identifier = id,
            .type_ast = type_ptr,
        });

        if (!match(state, TOKEN_COMMA) && !check(state, TOKEN_RIGHT_BRACE)) {
            error(state, peek(state)->lexeme.line, "unexpected token, expected ',' or '}', got %.*s", peek(state)->lexeme.len, peek(state)->lexeme.start);
        }
    }

    if (is_at_end(state) && previous(state)->type != TOKEN_RIGHT_BRACE) {
        error(state, struct_tok->lexeme.line, "no matching '}' to close struct %.*s, expected '}' got EOF", id->lexeme.len, id->lexeme.start);
    }

    return (Stmt) {
        .type = STMT_STRUCTDECL,
        .struct_decl = {
            .identifier = id,
            .fields = fields,
        }
    };
}

static Stmt parse_enumdecl(ParserState *state) {
    Token *enum_tok = previous(state);
    Token *id = consume(state, TOKEN_IDENTIFIER);
    consume(state, TOKEN_LEFT_BRACE);

    Vector variants = vector_new(sizeof(EnumVariant));

    uint16_t next_id = 0;
    while (!is_at_end(state) && !match(state, TOKEN_RIGHT_BRACE)) {
        Token *id = consume(state, TOKEN_IDENTIFIER);
        
        if (match(state, TOKEN_EQUAL)) {
            bool neg = match(state, TOKEN_MINUS);
            Token *num = consume(state, TOKEN_NUMBER);

            next_id = neg ? -num->data.number.value : num->data.number.value;
        }
        
        vector_push(&variants, &(EnumVariant) {
            .identifier = id,
            .index = next_id,
        });

        next_id++;
        if (!match(state, TOKEN_COMMA) && !check(state, TOKEN_RIGHT_BRACE)) {
            error(state, peek(state)->lexeme.line, "unexpected token, expected ',' or '}', got %.*s", peek(state)->lexeme.len, peek(state)->lexeme.start);
        }
    }

    if (is_at_end(state) && previous(state)->type != TOKEN_RIGHT_BRACE) {
        error(state, enum_tok->lexeme.line, "no matching '}' to close enum %.*s, expected '}' got EOF", id->lexeme.len, id->lexeme.start);
    }

    return (Stmt) {
        .type = STMT_ENUMDECL,
        .enum_decl = {
            .identifier = id,
            .variants = variants,
        }
    };
}

static Stmt parse_fundecl(ParserState *state) {
    Token *fun_tok = previous(state);

    FunDeclStmt stmt = {0};

    stmt.identifier = consume(state, TOKEN_IDENTIFIER);
    stmt.parameters = vector_new(sizeof(VarDeclStmt));

    consume(state, TOKEN_LEFT_PAREN);
    while (!is_at_end(state) && !match(state, TOKEN_RIGHT_PAREN)) {
        Token *id = consume(state, TOKEN_IDENTIFIER);

        consume(state, TOKEN_COLON);
        TypeAst type = parse_type(state);
        TypeAst *type_ptr = arena_alloc_type(&state->arena, sizeof(type), &type);

        if (peek(state)->type != TOKEN_RIGHT_PAREN) {
            consume(state, TOKEN_COMMA);
        }
        
        VarDeclStmt param = {
            .identifier = id,
            .type = type_ptr,
        };
        vector_push(&stmt.parameters, &param);
    }

    if (match(state, TOKEN_ARROW)) {
        Token *id = consume(state, TOKEN_IDENTIFIER);

        consume(state, TOKEN_COLON);
        TypeAst type = parse_type(state);
        TypeAst *type_ptr = arena_alloc_type(&state->arena, sizeof(type), &type);

        VarDeclStmt return_type = {
            .identifier = id,
            .type = type_ptr,
        };
        stmt.output = arena_alloc_type(&state->arena, sizeof(return_type), &return_type);
    }

    consume(state, TOKEN_LEFT_BRACE);

    StringSlice lexeme = {
        .start = fun_tok->lexeme.start,
        .len = previous(state)->lexeme.start - fun_tok->lexeme.start + previous(state)->lexeme.len,
        .line = fun_tok->lexeme.line,
    };

    Stmt body = parse_block(state);
    stmt.body = arena_alloc_type(&state->arena, sizeof(BlockStmt), &body.block);

    return (Stmt) {
        .type = STMT_FUNDECL,
        .fun_decl = stmt,
        .lexeme = lexeme,
    };
}

static Stmt parse_statement(ParserState *state) {
    switch (peek(state)->type) {
        case TOKEN_ASM:
            advance(state);
            return parse_asm(state);
        case TOKEN_LEFT_BRACE:
            advance(state);
            return parse_block(state);
        case TOKEN_IF:
            advance(state);
            return parse_if_stmt(state);
        case TOKEN_WHILE:
            advance(state);
            return parse_while_stmt(state);
        case TOKEN_REPEAT:
            advance(state);
            return parse_repeat_stmt(state);
        case TOKEN_BREAK:
            advance(state);
            return parse_break_stmt(state);
        case TOKEN_CONTINUE:
            advance(state);
            return parse_continue_stmt(state);
        case TOKEN_RETURN:
            advance(state);
            return parse_return_stmt(state);
        default:
            break;
    }

    Expr parsed = parse_expr(state);
    Expr *expr = arena_alloc_type(&state->arena, sizeof(parsed), &parsed);
    Stmt stmt = (Stmt) {
        .type = STMT_EXPRESSION,
        .lexeme = expr->lexeme,
        .expr = { expr },
    };

    consume(state, TOKEN_SEMICOLON);
    return stmt;
}

static Stmt parse_asm(ParserState *state) {
    Token *asm_tok = previous(state);

    consume(state, TOKEN_LEFT_BRACE);
    Token *asm_block = consume(state, TOKEN_ASM_BLOCK);
    consume(state, TOKEN_RIGHT_BRACE);

    return (Stmt) {
        .type = STMT_ASM,
        .lexeme = asm_tok->lexeme,
        .asm = {
            .asm = asm_block,
        }
    };
}

static Stmt parse_block(ParserState *state) {
    Token *prev = previous(state);
    Vector stmts = vector_new(sizeof(Stmt));

    while (!is_at_end(state) && !match(state, TOKEN_RIGHT_BRACE)) {
        Stmt stmt = parse_decl(state);
        vector_push(&stmts, &stmt);
    }

    return (Stmt) {
        .type = STMT_BLOCK,
        .lexeme = {
            .start = prev->lexeme.start,
            .len = previous(state)->lexeme.start - prev->lexeme.start + previous(state)->lexeme.len,
            .line = prev->lexeme.line,
        },
        .block = {
            .stmts = stmts,
        }
    };
}

static Stmt parse_if_stmt(ParserState *state) {
    Token *if_tok = previous(state);
    consume(state, TOKEN_LEFT_PAREN);
    Expr expr = parse_expr(state);
    consume(state, TOKEN_RIGHT_PAREN);

    StringSlice lexeme = {
        .start = if_tok->lexeme.start,
        .len = previous(state)->lexeme.start - if_tok->lexeme.start + previous(state)->lexeme.len,
        .line = if_tok->lexeme.line,
    };

    Stmt then_arm = parse_decl(state);

    Stmt *else_arm = nullptr;

    if (match(state, TOKEN_ELSE)) {
        if (match(state, TOKEN_IF)) {
            Stmt stmt = parse_if_stmt(state);
            else_arm = arena_alloc_type(&state->arena, sizeof(stmt), &stmt);
        } else {
            consume(state, TOKEN_LEFT_BRACE);
            Stmt stmt = parse_block(state);
            else_arm = arena_alloc_type(&state->arena, sizeof(stmt), &stmt);
        }
    }

    return (Stmt) {
        .type = STMT_IF,
        .lexeme = lexeme,
        .if_stmt = {
            .condition = arena_alloc_type(&state->arena, sizeof(expr), &expr),
            .then_arm = arena_alloc_type(&state->arena, sizeof(then_arm), &then_arm),
            .else_arm = else_arm,
        }
    };
}

static Stmt parse_while_stmt(ParserState *state) {
    Token *while_tok = previous(state);

    consume(state, TOKEN_LEFT_PAREN);
    Expr expr = parse_expr(state);
    consume(state, TOKEN_RIGHT_PAREN);

    StringSlice lexeme = {
        .start = while_tok->lexeme.start,
        .len = previous(state)->lexeme.start - while_tok->lexeme.start + previous(state)->lexeme.len,
        .line = while_tok->lexeme.line,
    };

    Stmt body = parse_decl(state);

    return (Stmt) {
        .type = STMT_WHILE,
        .lexeme = lexeme,
        .while_stmt = {
            .condition = arena_alloc_type(&state->arena, sizeof(expr), &expr),
            .body = arena_alloc_type(&state->arena, sizeof(body), &body),
        }
    };
}

static Stmt parse_repeat_stmt(ParserState *state) {
    Token *repeat_tok = previous(state);

    consume(state, TOKEN_LEFT_PAREN);
    Expr count = parse_expr(state);
    consume(state, TOKEN_RIGHT_PAREN);

    StringSlice lexeme = {
        .start = repeat_tok->lexeme.start,
        .len = previous(state)->lexeme.start - repeat_tok->lexeme.start + previous(state)->lexeme.len,
        .line = repeat_tok->lexeme.line,
    };

    Stmt body = parse_decl(state);

    return (Stmt) {
        .type = STMT_REPEAT,
        .lexeme = lexeme,
        .repeat = {
            .count = arena_alloc_type(&state->arena, sizeof(count), &count),
            .body = arena_alloc_type(&state->arena, sizeof(body), &body),
        }
    };
}

static Stmt parse_break_stmt(ParserState *state) {
    Token *tok = previous(state);
    consume(state, TOKEN_SEMICOLON);

    return (Stmt) {
        .type = STMT_BREAK,
        .lexeme = tok->lexeme,
    };
}

static Stmt parse_continue_stmt(ParserState *state) {
    Token *tok = previous(state);
    consume(state, TOKEN_SEMICOLON);

    return (Stmt) {
        .type = STMT_CONTINUE,
        .lexeme = tok->lexeme,
    };
}

static Stmt parse_return_stmt(ParserState *state) {
    Token *tok = previous(state);
    consume(state, TOKEN_SEMICOLON);

    return (Stmt) {
        .type = STMT_RETURN,
        .lexeme = tok->lexeme,
    };
}

static TypeAst parse_type(ParserState *state) {
    TypeAst type = parse_postfix_type(state);
    return type;
}

static TypeAst parse_postfix_type(ParserState *state) {
    TypeAst type = parse_primary_type(state);

    while (match(state, TOKEN_STAR) || match(state, TOKEN_LEFT_BRACKET)) {
        if (previous(state)->type == TOKEN_STAR) {
            type = parse_pointer_type(state, type);
        } else {
            type = parse_array_type(state, type);
        }
    }

    return type;
}

static TypeAst parse_pointer_type(ParserState *state, TypeAst inner) {
    return (TypeAst) {
        .kind = TYPEAST_POINTER,
        .pointer = {
            .inner = arena_alloc_type(&state->arena, sizeof(inner), &inner),
        },
        .lexeme = {
            .start = inner.lexeme.start,
            .len = inner.lexeme.len + 1,
        }
    };
}

static TypeAst parse_array_type(ParserState *state, TypeAst inner) {
    bool is_array = match(state, TOKEN_NUMBER);
    Token *size_tok = is_array ? previous(state) : nullptr;
    consume(state, TOKEN_RIGHT_BRACKET);

    if (is_array && (size_tok->data.number.value <= 0 || size_tok->data.number.value >= 4096)) {
        error(state, size_tok->lexeme.line, "invalid size %d, array size must be between 0 and 4096", size_tok->data.number);
    } 

    return (TypeAst) {
        .kind = TYPEAST_ARRAY,
        .array = {
            .inner = arena_alloc_type(&state->arena, sizeof(inner), &inner),
            .size = is_array ? size_tok->data.number.value : 0,
            .is_slice = !is_array,
        },
        .lexeme = {
            .start = inner.lexeme.start,
            .len = previous(state)->lexeme.start - inner.lexeme.start + 1,
        }
    };
}

static TypeAst parse_primary_type(ParserState *state) {
    if (match(state, TOKEN_LEFT_PAREN)) {
        TypeAst inner = parse_type(state);
        consume(state, TOKEN_RIGHT_PAREN);

        return inner;
    } else if (match(state, TOKEN_FUN)) {
        return parse_fun_type(state);
    }

    bool builtin = match(state, TOKEN_AT);
    Token *id = consume(state, TOKEN_IDENTIFIER);

    return (TypeAst) {
        .kind = TYPEAST_IDENTIFIER,
        .identifier = {
            .id = id,
            .builtin = builtin,
        },
        .lexeme = id->lexeme,
    };
}

static TypeAst parse_fun_type(ParserState *state) {
    Token *fun_tok = previous(state);

    TypeAstFun fun = {0};

    fun.parameter_types = vector_new(sizeof(TypeAst));

    consume(state, TOKEN_LEFT_PAREN);
    while (!is_at_end(state) && !match(state, TOKEN_RIGHT_PAREN)) {
        TypeAst type = parse_type(state);

        if (peek(state)->type != TOKEN_RIGHT_PAREN) {
            consume(state, TOKEN_COMMA);
        }
        
        vector_push(&fun.parameter_types, &type);
    }

    if (match(state, TOKEN_ARROW)) {
        TypeAst type = parse_type(state);
        fun.return_type = arena_alloc_type(&state->arena, sizeof(type), &type);
    }

    StringSlice lexeme = {
        .start = fun_tok->lexeme.start,
        .len = previous(state)->lexeme.start - fun_tok->lexeme.start + previous(state)->lexeme.len,
        .line = fun_tok->lexeme.line,
    };

    return (TypeAst) {
        .kind = TYPEAST_FUN,
        .fun = fun,
        .lexeme = lexeme,
    };
}

static Expr parse_expr(ParserState *state) {
    Expr expr = parse_assignment(state);
    return expr;
}

static Expr parse_assignment(ParserState *state) {
    Expr expr = parse_logical_or(state);

    if (match(state, TOKEN_EQUAL)) {
        Expr assgn = parse_assignment(state);

        expr = (Expr) {
            .type = EXPR_ASSIGNMENT,
            .assignment = {
                .lhs = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .value = arena_alloc_type(&state->arena, sizeof(expr), &assgn),
            },
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
        };
    }

    return expr;
}

static Expr parse_logical_or(ParserState *state) {
    Expr expr = parse_logical_and(state);

    while (match(state, TOKEN_PIPE_PIPE)) {
        Token *op = previous(state);
        Expr expr2 = parse_logical_and(state);

        expr = (Expr) {
            .type = EXPR_BINARY,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
            .binary = {
                .left = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .op = op,
                .right = arena_alloc_type(&state->arena, sizeof(expr2), &expr2),
            }
        };
    }

    return expr;
}

static Expr parse_logical_and(ParserState *state) {
    Expr expr = parse_comparison(state);

    while (match(state, TOKEN_AMP_AMP)) {
        Token *op = previous(state);
        Expr expr2 = parse_comparison(state);

        expr = (Expr) {
            .type = EXPR_BINARY,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
            .binary = {
                .left = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .op = op,
                .right = arena_alloc_type(&state->arena, sizeof(expr2), &expr2),
            }
        };
    }

    return expr;
}

static Expr parse_comparison(ParserState *state) {
    Expr expr = parse_bitwise_expr(state);

    if (match(state, TOKEN_LESS) || match(state, TOKEN_GREATER) || match(state, TOKEN_LESS_EQUAL) || match(state, TOKEN_GREATER_EQUAL) || match(state, TOKEN_EQUAL_EQUAL) || match(state, TOKEN_BANG_EQUAL)) {
        Token *tok = previous(state);
        
        Expr right = parse_bitwise_expr(state);

        expr = (Expr) {
            .type = EXPR_BINARY,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
            .binary = {
                .left = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .op = tok,
                .right = arena_alloc_type(&state->arena, sizeof(right), &right),
            }
        };
    }

    return expr;
}

static Expr parse_bitwise_expr(ParserState *state) {
    Expr expr = parse_shift_expr(state);

    while (match(state, TOKEN_AMP) || match(state, TOKEN_PIPE) || match(state, TOKEN_CARET)) {
        Token *tok = previous(state);
        
        Expr right = parse_shift_expr(state);

        expr = (Expr) {
            .type = EXPR_BINARY,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
            .binary = {
                .left = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .op = tok,
                .right = arena_alloc_type(&state->arena, sizeof(right), &right),
            }
        };
    }
    
    return expr;
}

static Expr parse_shift_expr(ParserState *state) {
    Expr expr = parse_term(state);

    while (match(state, TOKEN_LESS_LESS) || match(state, TOKEN_GREATER_GREATER)) {
        Token *tok = previous(state);
        
        Expr right = parse_term(state);

        expr = (Expr) {
            .type = EXPR_BINARY,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
            .binary = {
                .left = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .op = tok,
                .right = arena_alloc_type(&state->arena, sizeof(right), &right),
            }
        };
    }
    
    return expr;
}

static Expr parse_term(ParserState *state) {
    Expr expr = parse_factor(state);

    while (match(state, TOKEN_PLUS) || match(state, TOKEN_MINUS)) {
        Token *tok = previous(state);
        
        Expr right = parse_factor(state);

        expr = (Expr) {
            .type = EXPR_BINARY,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
            .binary = {
                .left = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .op = tok,
                .right = arena_alloc_type(&state->arena, sizeof(right), &right),
            }
        };
    }
    
    return expr;
}

static Expr parse_factor(ParserState *state) {
    Expr expr = parse_cast(state);

    while (match(state, TOKEN_STAR) || match(state, TOKEN_SLASH) || match(state, TOKEN_PERCENT)) {
        Token *tok = previous(state);
        
        Expr right = parse_cast(state);

        expr = (Expr) {
            .type = EXPR_BINARY,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = expr.lexeme.line,
            },
            .binary = {
                .left = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .op = tok,
                .right = arena_alloc_type(&state->arena, sizeof(right), &right),
            }
        };
    }
    
    return expr;
}

static Expr parse_cast(ParserState *state) {
    Expr expr = parse_unary(state);

    while (match(state, TOKEN_AS)) {
        TypeAst cast_to = parse_primary_type(state);
        
        expr = (Expr) {
            .type = EXPR_CAST,
            .lexeme = {
                .start = expr.lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
            },
            .cast = {
                .lhs = arena_alloc_type(&state->arena, sizeof(expr), &expr),
                .cast_to = arena_alloc_type(&state->arena, sizeof(cast_to), &cast_to),
            }
        };
    }

    return expr;
}

static Expr parse_unary(ParserState *state) {
    if (check(state, TOKEN_PLUS) || check(state, TOKEN_MINUS) || check(state, TOKEN_TILDE) || check(state, TOKEN_STAR) || check(state, TOKEN_AMP) || check(state, TOKEN_BANG)) {
        Token *tok = advance(state);

        Expr expr = parse_unary(state);

        return (Expr) {
            .type = EXPR_UNARY,
            .lexeme = {
                .start = tok->lexeme.start,
                .len = previous(state)->lexeme.start - tok->lexeme.start + previous(state)->lexeme.len,
                .line = tok->lexeme.line,
            },
            .unary = {
                .op = tok,
                .operand = arena_alloc_type(&state->arena, sizeof(expr), &expr),
            }
        };
    }

    return parse_postfix(state);
}

static Expr parse_postfix(ParserState *state) {
    Expr prim = parse_primary(state);

    while (match(state, TOKEN_LEFT_PAREN) || match(state, TOKEN_LEFT_BRACKET) || match(state, TOKEN_DOT)) {
        if (previous(state)->type == TOKEN_LEFT_PAREN) {
            prim = parse_call(state, prim);
        } else if (previous(state)->type == TOKEN_LEFT_BRACKET) {
            prim = parse_index(state, prim);
        } else {
            prim = parse_property(state, prim);
        }
    }

    return prim;
}

static Expr parse_call(ParserState *state, Expr expr) {
    Vector arguments = vector_new(sizeof(Expr));

    while (!is_at_end(state) && !match(state, TOKEN_RIGHT_PAREN)) {
        Expr expr = parse_expr(state);
        vector_push(&arguments, &expr);

        if (peek(state)->type != TOKEN_RIGHT_PAREN) {
            consume(state, TOKEN_COMMA);
        }
    }

    return (Expr) {
        .type = EXPR_CALL,
        .lexeme = {
            .start = expr.lexeme.start,
            .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
            .line = expr.lexeme.line,
        },
        .call = {
            .callee = arena_alloc_type(&state->arena, sizeof(expr), &expr),
            .arguments = arguments,
        }
    };
}

static Expr parse_index(ParserState *state, Expr expr) {
    Expr idx = parse_expr(state);

    Expr *idx_p = arena_alloc_type(&state->arena, sizeof(idx), &idx);
    Expr *range = nullptr;

    if (match(state, TOKEN_DOT_DOT)) {
        idx = parse_expr(state);

        range = arena_alloc_type(&state->arena, sizeof(Expr), &(Expr) {
            .type = EXPR_RANGE,
            .range = {
                .lhs = idx_p,
                .rhs = arena_alloc_type(&state->arena, sizeof(idx), &idx),
            },
            .lexeme = {
                .start = idx_p->lexeme.start,
                .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
                .line = idx_p->lexeme.line,
            }
        });
    }
    consume(state, TOKEN_RIGHT_BRACKET);

    return (Expr) {
        .type = EXPR_INDEX,
        .lexeme = {
            .start = expr.lexeme.start,
            .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
            .line = expr.lexeme.line,
        },
        .index = {
            .lhs = arena_alloc_type(&state->arena, sizeof(expr), &expr),
            .idx = range == nullptr ? idx_p : range,
        }
    };
}

static Expr parse_property(ParserState *state, Expr expr) {
    Token *id = consume(state, TOKEN_IDENTIFIER);

    return (Expr) {
        .type = EXPR_PROPERTY,
        .lexeme = {
            .start = expr.lexeme.start,
            .len = previous(state)->lexeme.start - expr.lexeme.start + previous(state)->lexeme.len,
            .line = expr.lexeme.line,
        },
        .property = {
            .lhs = arena_alloc_type(&state->arena, sizeof(expr), &expr),
            .identifier = id,
        }
    };
}

static Expr parse_primary(ParserState *state) {
    if (match(state, TOKEN_LEFT_PAREN)) {
        Token *tok = previous(state);

        Expr expr = parse_expr(state);
        Expr *ptr = arena_alloc_type(&state->arena, sizeof(expr), &expr);

        consume(state, TOKEN_RIGHT_PAREN);
        return (Expr) {
            .type = EXPR_GROUPING,
            .lexeme = {
                .start = tok->lexeme.start,
                .len = previous(state)->lexeme.start - tok->lexeme.start + previous(state)->lexeme.len,
                .line = tok->lexeme.line,
            },
            .grouping = {
                .expr = ptr,
            }
        };
    } else if (match(state, TOKEN_IDENTIFIER) || match(state, TOKEN_AT)) {
        bool builtin = false;
        if (previous(state)->type == TOKEN_AT) {
            builtin = true;
            consume(state, TOKEN_IDENTIFIER);
        }

        Token *id = previous(state);

        if (!match(state, TOKEN_LEFT_BRACE)) {
            // Identifier expression;
            return (Expr) {
                .type = EXPR_IDENTIFIER,
                .lexeme = id->lexeme,
                .identifier = {
                    .id = id,
                    .builtin = builtin,
                }
            };
        }

        // construct expression
        Vector params = vector_new(sizeof(ConstructParameter));

        while (!is_at_end(state) && !match(state, TOKEN_RIGHT_BRACE)) {
            Token *id = consume(state, TOKEN_IDENTIFIER);
            consume(state, TOKEN_EQUAL);
            Expr val = parse_expr(state);
            match(state, TOKEN_COMMA);

            vector_push(&params, &(ConstructParameter) {
                .id = id,
                .value = arena_alloc_type(&state->arena, sizeof(val), &val),
            });
        }

        if (is_at_end(state) && previous(state)->type != TOKEN_RIGHT_BRACE) {
            error(state, id->lexeme.line, "no matching '}' to close struct constructor %.*s, expected '}' got EOF", id->lexeme.len, id->lexeme.start);
        }

        return (Expr) {
            .type = EXPR_CONSTRUCT,
            .construct = {
                .id = id,
                .parameters = params,
                .builtin = builtin,
            },
        };
    } else if (match(state, TOKEN_NUMBER)) {
        Token *prev = previous(state);
        return (Expr) {
            .type = EXPR_LITERAL,
            .lexeme = prev->lexeme,
            .literal = {
                .type = prev->data.number.is_signed ? LIT_SIGNED_NUMBER : LIT_UNSIGNED_NUMBER,
                .num = prev->data.number.value,
            }
        };
    } else if (match(state, TOKEN_STRING)) {
        Token *prev = previous(state);
        return (Expr) {
            .type = EXPR_LITERAL,
            .lexeme = prev->lexeme,
            .literal = {
                .type = LIT_STRING,
                .string = prev->data.str,
            }
        };
    } else if (match(state, TOKEN_TRUE) || match(state, TOKEN_FALSE)) {
        bool val = previous(state)->type == TOKEN_TRUE;

        return (Expr) {
            .type = EXPR_LITERAL,
            .lexeme = previous(state)->lexeme,
            .literal = {
                .type = LIT_BOOL,
                .bool_val = val,
            }
        };
    } else {
        error(state, peek(state)->lexeme.line, "Unexpected token: %s", token_type_lexeme(peek(state)->type));
        advance(state);
        return (Expr){0};
    }
}

static Token *advance(ParserState *state) {
    return vector_at(&state->tokens, state->current++);
}

static Token* peek(ParserState *state) {
    return (Token *) vector_at(&state->tokens, state->current);
}

static bool check(ParserState *state, TokenType type) {
    return peek(state)->type == type;
}

static bool match(ParserState *state, TokenType type) {
    if (check(state, type)) {
        advance(state);
        return true;
    }
    return false;
}

Token *previous(ParserState *state) {
    return vector_at(&state->tokens, state->current - 1);
}

Token *consume(ParserState *state, TokenType type) {
    if (match(state, type)) {
        return previous(state);
    }
    Token *token = peek(state);
    error(state, token->lexeme.line, "ERROR while parsing: Expected %s, got %s.\n", token_type_lexeme(type), token_type_lexeme(peek(state)->type));
    return nullptr;
}

static bool is_at_end(ParserState *state) {
    return check(state, TOKEN_EOF);
}

static void error(ParserState *state, int line, const char *msg, ...) {
    state->had_error = true;

    va_list args;
    va_start(args, msg);

    fprintf(stderr, "ERROR while parsing at [line %d]: ", line);
    vfprintf(stderr, msg, args);
    fprintf(stderr, "\n");

    va_end(args);
}