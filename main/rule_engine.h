#ifndef RULE_ENGINE_H
#define RULE_ENGINE_H

#include <stdbool.h>
#include <stddef.h>

typedef enum { VAL_SCALAR, VAL_ON, VAL_OFF } ValueType;

typedef struct {
    ValueType type;
    char text[32];
} Value;

typedef enum { SUBJECT_DEVICE, SUBJECT_TIMER } SubjectType;

typedef struct {
    SubjectType type;
    char levels[4][32]; // 0: Device/Appliance, 1: Appliance/Property, 2: Property/Attribute, 3: Attribute (optional)
    int num_levels;
    int timer_num;      // 1, 2, or 3
} Subject;

typedef enum { OP_EQ, OP_NEQ, OP_GT, OP_LT, OP_GTE, OP_LTE } CompareOp;

typedef enum {
    EXPR_SUBJECT_IS, 
    EXPR_SUBJECT_IS_NOT,
    EXPR_SUBJECT_COMPARE,
    EXPR_TIMER_IS,
    EXPR_TIMER_IS_NOT,
    EXPR_TIME_COMPARE, 
    EXPR_DATE_COMPARE,
    EXPR_DAY_COMPARE, 
    EXPR_MONTH_COMPARE
} ExprType;

typedef struct {
    ExprType type;
    Subject subject;
    CompareOp op;
    Value val;
    char literal[32]; // for TIME, DATE, DAY, MONTH
} BoolExpr;

typedef enum {
    TRIG_DEVICE_EVENT,
    TRIG_TIME_IS,
    TRIG_SUNRISE,
    TRIG_SUNSET,
    TRIG_TIMER_EXPIRES
} TriggerType;

typedef struct {
    TriggerType type;
    Subject subject;
    char event_name[32];
    char time_literal[16];
} Trigger;

typedef enum {
    STMT_ON,
    STMT_OFF,
    STMT_TOGGLE,
    STMT_ASSIGN,
    STMT_DELAY,
    STMT_SET_TIMER,
    STMT_CLEAR_TIMER
} StmtType;

typedef struct {
    StmtType type;
    Subject subject;
    Value val;
    int number;
} Statement;

typedef enum { NODE_STMT, NODE_IF } RuleNodeType;

typedef struct RuleNode {
    RuleNodeType type;
    union {
        Statement stmt;
        struct {
            BoolExpr condition;
            struct RuleNode *then_body;
            struct RuleNode *else_body; // Points to another IF node for ELSEIF, or regular body for ELSE
        } logic;
    } data;
    struct RuleNode *next;
} RuleNode;

typedef struct {
    Trigger trigger;
    RuleNode *root;
} RuleAST;

typedef struct {
    bool (*get_value)(const Subject *s, Value *out);
    bool (*check_event)(const Trigger *t);
    void (*perform_action)(const Statement *s);
    bool (*check_time)(CompareOp op, const char *literal, ExprType type);
} RuleProvider;

RuleAST* rule_parse(const char *input, char *out_error, size_t err_size);
bool rule_is_triggered(RuleAST *rule, const RuleProvider *prov);
void rule_execute(RuleAST *rule, const RuleProvider *prov);
void rule_free(RuleAST *rule);

#endif
