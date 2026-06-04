#include "rule_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef enum {
    T_EOF, T_WHEN, T_THEN, T_IF, T_ELSEIF, T_ELSE, T_IS, T_NOT, T_DEVICE,
    T_EXPIRES, T_TIMER1, T_TIMER2, T_TIMER3, T_ACTIVE, T_INACTIVE,
    T_TIME, T_DATE, T_DAY, T_MONTH, T_SUNRISE, T_SUNSET, T_ON, T_OFF, T_TOGGLE,
    T_DELAY, T_SET, T_CLEAR, T_IDENT, T_NUM, T_TIME_LIT, T_DATE_LIT,
    T_DOT, T_SEMI, T_LBRACE, T_RBRACE, T_EQ, T_NEQ, T_GT, T_LT, T_GTE, T_LTE, T_ASSIGN
} TokenKind;

typedef struct {
    TokenKind kind;
    char text[32];
} Token;

typedef struct {
    const char *src;
    size_t pos;
    Token cur;
    bool error;
    char *err_msg;
    size_t err_sz;
} Parser;

static void advance(Parser *p) {
    while (p->src[p->pos] && isspace((unsigned char)p->src[p->pos])) p->pos++;
    if (!p->src[p->pos]) { p->cur.kind = T_EOF; p->cur.text[0] = '\0'; return; }
    
    char c = p->src[p->pos];
    
    // Multi-char operators
    if (c == '=' && p->src[p->pos+1] == '=') { p->cur.kind = T_EQ; strcpy(p->cur.text, "=="); p->pos += 2; return; }
    if (c == '!' && p->src[p->pos+1] == '=') { p->cur.kind = T_NEQ; strcpy(p->cur.text, "!="); p->pos += 2; return; }
    if (c == '>' && p->src[p->pos+1] == '=') { p->cur.kind = T_GTE; strcpy(p->cur.text, ">="); p->pos += 2; return; }
    if (c == '<' && p->src[p->pos+1] == '=') { p->cur.kind = T_LTE; strcpy(p->cur.text, "<="); p->pos += 2; return; }

    if (isdigit((unsigned char)c)) {
        size_t start = p->pos;
        int dots = 0;
        int colons = 0;
        int dashes = 0;
        while (isdigit((unsigned char)p->src[p->pos]) || p->src[p->pos] == '.' || p->src[p->pos] == ':' || p->src[p->pos] == '-') {
            if (p->src[p->pos] == '.') dots++;
            if (p->src[p->pos] == ':') colons++;
            if (p->src[p->pos] == '-') dashes++;
            p->pos++;
        }
        size_t len = p->pos - start;
        if (len > 31) len = 31;
        memcpy(p->cur.text, p->src + start, len);
        p->cur.text[len] = '\0';
        
        if (colons == 1) p->cur.kind = T_TIME_LIT;
        else if (dashes == 2) p->cur.kind = T_DATE_LIT;
        else p->cur.kind = T_NUM;
        return;
    }

    if (isalpha((unsigned char)c) || c == '_') {
        size_t start = p->pos;
        while (isalnum((unsigned char)p->src[p->pos]) || p->src[p->pos] == '_') p->pos++;
        size_t len = p->pos - start;
        if (len > 31) len = 31;
        memcpy(p->cur.text, p->src + start, len);
        p->cur.text[len] = '\0';
        
        // Keywords
        if (!strcmp(p->cur.text, "WHEN")) p->cur.kind = T_WHEN;
        else if (!strcmp(p->cur.text, "THEN")) p->cur.kind = T_THEN;
        else if (!strcmp(p->cur.text, "IF")) p->cur.kind = T_IF;
        else if (!strcmp(p->cur.text, "ELSEIF")) p->cur.kind = T_ELSEIF;
        else if (!strcmp(p->cur.text, "ELSE")) p->cur.kind = T_ELSE;
        else if (!strcmp(p->cur.text, "IS")) p->cur.kind = T_IS;
        else if (!strcmp(p->cur.text, "NOT")) p->cur.kind = T_NOT;
        else if (!strcmp(p->cur.text, "DEVICE")) p->cur.kind = T_DEVICE;
        else if (!strcmp(p->cur.text, "EXPIRES")) p->cur.kind = T_EXPIRES;
        else if (!strcmp(p->cur.text, "TIMER1")) p->cur.kind = T_TIMER1;
        else if (!strcmp(p->cur.text, "TIMER2")) p->cur.kind = T_TIMER2;
        else if (!strcmp(p->cur.text, "TIMER3")) p->cur.kind = T_TIMER3;
        else if (!strcmp(p->cur.text, "ACTIVE")) p->cur.kind = T_ACTIVE;
        else if (!strcmp(p->cur.text, "INACTIVE")) p->cur.kind = T_INACTIVE;
        else if (!strcmp(p->cur.text, "TIME")) p->cur.kind = T_TIME;
        else if (!strcmp(p->cur.text, "DATE")) p->cur.kind = T_DATE;
        else if (!strcmp(p->cur.text, "DAY")) p->cur.kind = T_DAY;
        else if (!strcmp(p->cur.text, "MONTH")) p->cur.kind = T_MONTH;
        else if (!strcmp(p->cur.text, "SUNRISE")) p->cur.kind = T_SUNRISE;
        else if (!strcmp(p->cur.text, "SUNSET")) p->cur.kind = T_SUNSET;
        else if (!strcmp(p->cur.text, "ON")) p->cur.kind = T_ON;
        else if (!strcmp(p->cur.text, "OFF")) p->cur.kind = T_OFF;
        else if (!strcmp(p->cur.text, "TOGGLE")) p->cur.kind = T_TOGGLE;
        else if (!strcmp(p->cur.text, "DELAY")) p->cur.kind = T_DELAY;
        else if (!strcmp(p->cur.text, "SET")) p->cur.kind = T_SET;
        else if (!strcmp(p->cur.text, "CLEAR")) p->cur.kind = T_CLEAR;
        else p->cur.kind = T_IDENT;
        return;
    }

    p->pos++;
    p->cur.text[0] = c; p->cur.text[1] = '\0';
    switch (c) {
        case '.': p->cur.kind = T_DOT; break;
        case ';': p->cur.kind = T_SEMI; break;
        case '{': p->cur.kind = T_LBRACE; break;
        case '}': p->cur.kind = T_RBRACE; break;
        case '=': p->cur.kind = T_ASSIGN; break;
        case '>': p->cur.kind = T_GT; break;
        case '<': p->cur.kind = T_LT; break;
        default: p->cur.kind = T_EOF; break;
    }
}

static bool match(Parser *p, TokenKind k) {
    if (p->cur.kind == k) { advance(p); return true; }
    return false;
}

static void error(Parser *p, const char *msg) {
    if (p->error) return;
    p->error = true;
    if (p->err_msg) snprintf(p->err_msg, p->err_sz, "Parse Error: %s at %s", msg, p->cur.text);
}

static void parse_subject(Parser *p, Subject *s) {
    memset(s, 0, sizeof(*s));
    if (match(p, T_TIMER1)) { s->type = SUBJECT_TIMER; s->timer_num = 1; return; }
    if (match(p, T_TIMER2)) { s->type = SUBJECT_TIMER; s->timer_num = 2; return; }
    if (match(p, T_TIMER3)) { s->type = SUBJECT_TIMER; s->timer_num = 3; return; }
    
    match(p, T_DEVICE); // Optional DEVICE keyword
    s->type = SUBJECT_DEVICE;
    if (p->cur.kind != T_IDENT) { error(p, "Expected identifier"); return; }
    strncpy(s->levels[0], p->cur.text, 31);
    s->num_levels = 1;
    advance(p);
    while (match(p, T_DOT) && s->num_levels < 4) {
        if (p->cur.kind != T_IDENT) { error(p, "Expected identifier after '.'"); return; }
        strncpy(s->levels[s->num_levels++], p->cur.text, 31);
        advance(p);
    }
}

static void parse_value(Parser *p, Value *v) {
    if (match(p, T_ON)) { v->type = VAL_ON; strcpy(v->text, "ON"); }
    else if (match(p, T_OFF)) { v->type = VAL_OFF; strcpy(v->text, "OFF"); }
    else {
        v->type = VAL_SCALAR;
        strncpy(v->text, p->cur.text, 31);
        advance(p);
    }
}

static CompareOp get_compare_op(TokenKind k) {
    switch (k) {
        case T_EQ: return OP_EQ;
        case T_NEQ: return OP_NEQ;
        case T_GT: return OP_GT;
        case T_LT: return OP_LT;
        case T_GTE: return OP_GTE;
        case T_LTE: return OP_LTE;
        case T_IS: return OP_EQ;
        default: return OP_EQ;
    }
}

static void parse_bool_expr(Parser *p, BoolExpr *e) {
    memset(e, 0, sizeof(*e));
    if (match(p, T_TIME)) { e->type = EXPR_TIME_COMPARE; }
    else if (match(p, T_DATE)) { e->type = EXPR_DATE_COMPARE; }
    else if (match(p, T_DAY)) { e->type = EXPR_DAY_COMPARE; }
    else if (match(p, T_MONTH)) { e->type = EXPR_MONTH_COMPARE; }
    
    if (e->type != 0) {
        if (p->cur.kind == T_EQ || p->cur.kind == T_NEQ || p->cur.kind == T_GT || p->cur.kind == T_LT || p->cur.kind == T_GTE || p->cur.kind == T_LTE || p->cur.kind == T_IS) {
            e->op = get_compare_op(p->cur.kind);
            advance(p);
        } else { error(p, "Expected comparison operator"); return; }
        strncpy(e->literal, p->cur.text, 31);
        advance(p);
        return;
    }

    parse_subject(p, &e->subject);
    if (e->subject.type == SUBJECT_TIMER) {
        if (match(p, T_IS)) {
            if (match(p, T_NOT)) { e->type = EXPR_TIMER_IS_NOT; }
            else { e->type = EXPR_TIMER_IS; }
        } else if (match(p, T_EQ)) { e->type = EXPR_TIMER_IS; }
        else if (match(p, T_NEQ)) { e->type = EXPR_TIMER_IS_NOT; }
        else { error(p, "Expected IS or comparison"); return; }
        
        if (match(p, T_ACTIVE)) strcpy(e->val.text, "ACTIVE");
        else if (match(p, T_INACTIVE)) strcpy(e->val.text, "INACTIVE");
        else { error(p, "Expected ACTIVE or INACTIVE"); }
    } else {
        if (match(p, T_IS)) {
            if (match(p, T_NOT)) { e->type = EXPR_SUBJECT_IS_NOT; }
            else { e->type = EXPR_SUBJECT_IS; }
            parse_value(p, &e->val);
        } else if (p->cur.kind == T_EQ || p->cur.kind == T_NEQ || p->cur.kind == T_GT || p->cur.kind == T_LT || p->cur.kind == T_GTE || p->cur.kind == T_LTE) {
            e->type = EXPR_SUBJECT_COMPARE;
            e->op = get_compare_op(p->cur.kind);
            if (e->op == OP_EQ) e->type = EXPR_SUBJECT_IS;
            if (e->op == OP_NEQ) e->type = EXPR_SUBJECT_IS_NOT;
            advance(p);
            parse_value(p, &e->val);
        } else { error(p, "Expected comparison operator or IS"); }
    }
}

static RuleNode* parse_body_item(Parser *p);

static RuleNode* parse_logic_body(Parser *p) {
    bool braced = match(p, T_LBRACE);
    RuleNode *head = NULL, *tail = NULL;
    
    while (true) {
        if (braced && p->cur.kind == T_RBRACE) break;
        if (p->cur.kind == T_EOF) break;
        if (!braced && (p->cur.kind == T_WHEN || p->cur.kind == T_ELSE || p->cur.kind == T_ELSEIF)) break;

        RuleNode *n = parse_body_item(p);
        if (!n) break;
        if (!head) head = n; else tail->next = n;
        tail = n;

        if (!match(p, T_SEMI)) {
            // If no semicolon, it must be the end of the block or a brace
            if (braced && p->cur.kind != T_RBRACE) { error(p, "Expected ';' or '}'"); break; }
            if (!braced) break;
        }
        // Optional trailing semicolon handled by the loop condition
    }

    if (braced && !match(p, T_RBRACE)) error(p, "Missing }");
    return head;
}

static RuleNode* parse_body_item(Parser *p) {
    if (p->cur.kind == T_EOF || p->cur.kind == T_RBRACE) return NULL;

    RuleNode *n = calloc(1, sizeof(RuleNode));
    if (match(p, T_IF)) {
        n->type = NODE_IF;
        parse_bool_expr(p, &n->data.logic.condition);
        if (!match(p, T_THEN)) { error(p, "Expected THEN"); return n; }
        n->data.logic.then_body = parse_logic_body(p);
        
        RuleNode *curr = n;
        while (match(p, T_ELSEIF)) {
            RuleNode *elseif_node = calloc(1, sizeof(RuleNode));
            elseif_node->type = NODE_IF;
            parse_bool_expr(p, &elseif_node->data.logic.condition);
            match(p, T_THEN);
            elseif_node->data.logic.then_body = parse_logic_body(p);
            curr->data.logic.else_body = elseif_node;
            curr = elseif_node;
        }
        if (match(p, T_ELSE)) {
            curr->data.logic.else_body = parse_logic_body(p);
        }
    } else {
        n->type = NODE_STMT;
        if (match(p, T_DELAY)) {
            n->data.stmt.type = STMT_DELAY;
            n->data.stmt.number = atoi(p->cur.text);
            advance(p);
        } else if (match(p, T_SET)) {
            n->data.stmt.type = STMT_SET_TIMER;
            parse_subject(p, &n->data.stmt.subject);
            n->data.stmt.number = atoi(p->cur.text);
            advance(p);
        } else if (match(p, T_CLEAR)) {
            n->data.stmt.type = STMT_CLEAR_TIMER;
            parse_subject(p, &n->data.stmt.subject);
        } else {
            parse_subject(p, &n->data.stmt.subject);
            if (match(p, T_TOGGLE)) n->data.stmt.type = STMT_TOGGLE;
            else if (match(p, T_ON)) { n->data.stmt.type = STMT_ON; }
            else if (match(p, T_OFF)) { n->data.stmt.type = STMT_OFF; }
            else if (match(p, T_ASSIGN)) { n->data.stmt.type = STMT_ASSIGN; parse_value(p, &n->data.stmt.val); }
            else { error(p, "Expected action (ON, OFF, TOGGLE, =)"); }
        }
    }
    return n;
}

RuleAST* rule_parse(const char *input, char *out_error, size_t err_size) {
    Parser p = { .src = input, .err_msg = out_error, .err_sz = err_size };
    advance(&p);
    if (!match(&p, T_WHEN)) { error(&p, "Missing WHEN"); return NULL; }
    
    RuleAST *ast = calloc(1, sizeof(RuleAST));
    if (match(&p, T_SUNRISE)) ast->trigger.type = TRIG_SUNRISE;
    else if (match(&p, T_SUNSET)) ast->trigger.type = TRIG_SUNSET;
    else if (match(&p, T_TIME)) {
        ast->trigger.type = TRIG_TIME_IS;
        match(&p, T_IS);
        strncpy(ast->trigger.time_literal, p.cur.text, 15);
        advance(&p);
    } else {
        parse_subject(&p, &ast->trigger.subject);
        if (ast->trigger.subject.type == SUBJECT_TIMER && match(&p, T_EXPIRES)) {
            ast->trigger.type = TRIG_TIMER_EXPIRES;
        } else {
            ast->trigger.type = TRIG_DEVICE_EVENT;
            strncpy(ast->trigger.event_name, p.cur.text, 31);
            advance(&p);
        }
    }
    
    if (!match(&p, T_THEN)) { error(&p, "Expected THEN after trigger"); rule_free(ast); return NULL; }
    ast->root = parse_logic_body(&p);
    
    if (p.error) { rule_free(ast); return NULL; }
    return ast;
}

static bool eval_condition(const BoolExpr *e, const RuleProvider *prov) {
    if (e->type == EXPR_TIME_COMPARE || e->type == EXPR_DATE_COMPARE || e->type == EXPR_DAY_COMPARE || e->type == EXPR_MONTH_COMPARE) {
        return prov->check_time(e->op, e->literal, e->type);
    }
    
    Value current;
    if (!prov->get_value(&e->subject, &current)) return false;
    
    bool match = false;
    if (e->type == EXPR_SUBJECT_IS || e->type == EXPR_SUBJECT_IS_NOT || e->type == EXPR_TIMER_IS || e->type == EXPR_TIMER_IS_NOT) {
        match = (strcmp(current.text, e->val.text) == 0);
        if (e->type == EXPR_SUBJECT_IS_NOT || e->type == EXPR_TIMER_IS_NOT) match = !match;
    } else if (e->type == EXPR_SUBJECT_COMPARE) {
        double cur_val = atof(current.text);
        double target_val = atof(e->val.text);
        switch (e->op) {
            case OP_EQ: match = (cur_val == target_val); break;
            case OP_NEQ: match = (cur_val != target_val); break;
            case OP_GT: match = (cur_val > target_val); break;
            case OP_LT: match = (cur_val < target_val); break;
            case OP_GTE: match = (cur_val >= target_val); break;
            case OP_LTE: match = (cur_val <= target_val); break;
        }
    }
    return match;
}

static void execute_node_list(RuleNode *n, const RuleProvider *prov) {
    while (n) {
        if (n->type == NODE_STMT) prov->perform_action(&n->data.stmt);
        else if (n->type == NODE_IF) {
            if (eval_condition(&n->data.logic.condition, prov)) {
                execute_node_list(n->data.logic.then_body, prov);
            } else if (n->data.logic.else_body) {
                // else_body could be another IF node (ELSEIF) or a regular body (ELSE)
                if (n->data.logic.else_body->type == NODE_IF) {
                    execute_node_list(n->data.logic.else_body, prov);
                    // Important: we don't want to continue to the next of n->data.logic.else_body
                    // because execute_node_list will handle its siblings.
                    // But wait, ELSEIF is linked via else_body, which is a single Node.
                    // If it's an IF node, it represents the ELSEIF.
                } else {
                    execute_node_list(n->data.logic.else_body, prov);
                }
            }
        }
        n = n->next;
    }
}

bool rule_is_triggered(RuleAST *rule, const RuleProvider *prov) {
    return prov->check_event(&rule->trigger);
}

void rule_execute(RuleAST *rule, const RuleProvider *prov) {
    if (!rule) return;
    execute_node_list(rule->root, prov);
}

static void rule_node_free_recursive(RuleNode *n) {
    while (n) {
        RuleNode *tmp = n->next;
        if (n->type == NODE_IF) {
            rule_node_free_recursive(n->data.logic.then_body);
            rule_node_free_recursive(n->data.logic.else_body);
        }
        free(n);
        n = tmp;
    }
}

void rule_free(RuleAST *rule) {
    if (!rule) return;
    rule_node_free_recursive(rule->root);
    free(rule);
}
