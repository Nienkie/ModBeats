#pragma once
#include <stddef.h>
#include <stdint.h>
typedef enum { J_NULL, J_BOOL, J_INT, J_FLOAT, J_STR, J_ARR, J_OBJ } JType;
typedef struct JV JV;
struct JV {
    JType t;
    int64_t i;      /* bool / int */
    double f;
    char *s; size_t slen;           /* string (UTF-8, may contain any bytes except NUL handled by slen) */
    JV **v; size_t n, cap;          /* array items, or object values */
    char **k;                       /* object keys (NUL-terminated) */
};
JV *jparse(const char *text, size_t len, char *err, size_t errsz); /* NULL on error; skips UTF-8 BOM */
JV *jparse_chart(const char *text, size_t len, char *err, size_t errsz); /* same, but bulky mod data becomes null */
void jfree(JV *v);
void jrelease(void *p);   /* frees one key or string of a JV */
JV *jnew(JType t);
JV *jint(int64_t i);
JV *jfloat(double f);
JV *jbool(int b);
JV *jstr(const char *s);
JV *jarr(void);
JV *jobj(void);
void jpush(JV *a, JV *item);
void jset(JV *o, const char *key, JV *val);  /* replaces existing */
JV *jget(const JV *o, const char *key);       /* NULL if missing */
JV *jdup(const JV *v);
int jis_num(const JV *v);                     /* int or float (not bool) */
double jnum(const JV *v);
/* Canonical form identical to Python json.dumps(sort_keys=True, separators=(',',':')). Caller frees. */
char *jdump(const JV *v, size_t *len);
int jequal(const JV *a, const JV *b);
