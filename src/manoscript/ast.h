#pragma once

#include "defs.h"
#include "common/vector.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TypeAst TypeAst;

typedef enum {
    TYPEAST_IDENTIFIER,
    TYPEAST_POINTER,
    TYPEAST_ARRAY,
    TYPEAST_FUN,
} TypeAstKind;

typedef struct {
    Token *id;
    bool builtin;
} TypeAstIdentifier;

typedef struct {
    TypeAst *inner;
} TypeAstPointer;

typedef struct {
    TypeAst *inner;
    size_t size;
    bool is_slice;
} TypeAstArray;

typedef struct {
    Vector parameter_types;
    TypeAst *return_type;
} TypeAstFun;

struct TypeAst {
    TypeAstKind kind;
    StringSlice lexeme;
    union {
        TypeAstIdentifier identifier;
        TypeAstPointer pointer;
        TypeAstArray array;
        TypeAstFun fun;
    };
};

typedef enum {
    EXPR_BINARY,
    EXPR_UNARY,
    EXPR_GROUPING,
    EXPR_ASSIGNMENT,
    EXPR_IDENTIFIER,
    EXPR_LITERAL,
    EXPR_CALL,
    EXPR_INDEX,
    EXPR_PROPERTY,
    EXPR_CONSTRUCT,
    EXPR_CAST,
    EXPR_RANGE,
} ExprType;

typedef struct Scope {
    struct Scope *parent;
    Vector symbols;
} Scope;

typedef struct Expr Expr;

typedef struct {
    Expr *left;
    Token *op;
    Expr *right;
} BinaryExpr;

typedef struct {
    Token *op;
    Expr *operand;
} UnaryExpr;

typedef struct {
    Expr *expr;
} GroupingExpr;

typedef struct {
    Token *id;
    bool builtin;
    Symbol *sym;
} IdentifierExpr;

typedef struct {
    Expr *lhs;
    Expr *value;
} AssignmentExpr;

typedef enum {
    LIT_SIGNED_NUMBER,
    LIT_UNSIGNED_NUMBER,
    LIT_BOOL,
    LIT_STRING,
} LiteralType;

typedef struct {
    LiteralType type;
    union {
        int num;
        bool bool_val;
        Vector string;
    };
} LiteralExpr;

typedef struct {
    Expr *callee;
    Symbol *sym;
    Vector arguments;
    FunType funtype;
} CallExpr;

typedef struct StructField StructField;
typedef struct EnumVariant EnumVariant;

typedef struct {
    Expr *lhs;
    Token *identifier;
    StructField *field;
    EnumVariant *variant;
} PropertyExpr;

typedef struct {
    Token *id;
    Expr *value;
    StructField *field;
} ConstructParameter;

typedef struct {
    Token *id;
    Symbol *sym;
    Vector parameters;
    bool builtin;
} ConstructExpr;

typedef struct {
    Expr *idx;
    Expr *lhs;
} IndexExpr;

typedef struct {
    Expr *lhs;
    TypeAst *cast_to;
    ManoType resolved_cast_to;
} CastExpr;

typedef struct {
    Expr *lhs;
    Expr *rhs;
} RangeExpr;

struct Expr {
    ExprType type;
    StringSlice lexeme;
    ManoType type_info;
    union {
        UnaryExpr unary;
        BinaryExpr binary;
        GroupingExpr grouping;
        IdentifierExpr identifier;
        LiteralExpr literal;
        AssignmentExpr assignment;
        CallExpr call;
        IndexExpr index;
        PropertyExpr property;
        ConstructExpr construct;
        CastExpr cast;
        RangeExpr range;
    };
};

typedef struct Stmt Stmt;

typedef enum {
    STMT_VARDECL,
    STMT_FUNDECL,
    STMT_STRUCTDECL,
    STMT_ENUMDECL,
    STMT_EXPRESSION,
    STMT_BLOCK,
    STMT_IF,
    STMT_WHILE,
    STMT_REPEAT,
    STMT_ASM,
    STMT_BREAK,
    STMT_CONTINUE,
    STMT_RETURN,
    STMT_PSEUDO_EN_BUILTIN,
    STMT_PSEUDO_DIS_BUILTIN,
} StmtType;

typedef struct {
    Token *identifier;
    TypeAst *type;
    Expr *initializer;
    Symbol *sym;
    bool is_static;
} VarDeclStmt;

struct StructField {
    Token *identifier;
    TypeAst *type_ast;
    ManoType resolved_type;
    size_t offset;
};

typedef struct {
    Token *identifier;
    Vector fields;
} StructDeclStmt;

struct EnumVariant {
    Token *identifier;
    int index;
};

typedef struct {
    Token *identifier;
    Vector variants;
} EnumDeclStmt;

typedef struct {
    Expr *expr;
} ExprStmt;

typedef struct {
    Vector stmts;
} BlockStmt;

typedef struct {
    Expr *condition;
    Stmt *then_arm;
    Stmt *else_arm;
} IfStmt;

typedef struct {
    Expr *condition;
    Stmt *body;
} WhileStmt;

typedef struct {
    Expr *count;
    Stmt *body;
} RepeatStmt;

typedef struct {
    Token *asm;
    const char *substituted;
} AsmStmt;

typedef struct {
    Token *identifier;
    Vector parameters;
    VarDeclStmt *output;
    BlockStmt *body;
} FunDeclStmt;

struct Stmt {
    StmtType type;
    StringSlice lexeme;
    union {
        VarDeclStmt var_decl;
        FunDeclStmt fun_decl;
        StructDeclStmt struct_decl;
        EnumDeclStmt enum_decl;
        ExprStmt expr;
        BlockStmt block;
        IfStmt if_stmt;
        WhileStmt while_stmt;
        RepeatStmt repeat;
        AsmStmt asm;
    };
};

typedef struct {
    Vector statements;
} Program;

#ifdef __cplusplus
}
#endif
