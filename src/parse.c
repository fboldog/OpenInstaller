/* Script lexer and parser.  SPDX-License-Identifier: MIT */
#include "installer.h"

#define HASH 127
static Symbol *table[HASH];
static UBYTE *src;
static LONG line;

/* Installer symbols are case-insensitive over ISO-8859-1. */
static UBYTE up(UBYTE c)
{
    if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)) c -= 32;
    return c;
}

int stricmpLatin(const char *a, const char *b)
{
    const UBYTE *x = (const UBYTE *)a, *y = (const UBYTE *)b;
    while (*x && up(*x) == up(*y)) { x++; y++; }
    return (int)up(*x) - (int)up(*y);
}

Symbol *intern(const char *name)
{
    ULONG h = 0;
    const UBYTE *p;
    Symbol *s;
    for (p = (const UBYTE *)name; *p; p++) h = h * 31 + up(*p);
    h %= HASH;
    for (s = table[h]; s; s = s->next) if (!stricmpLatin(s->name, name)) return s;
    s = xmalloc(sizeof(*s));
    s->name = xstrdup(name);
    s->next = table[h];
    table[h] = s;
    return s;
}

static void syntax(LONG at, const char *msg) NORETURN;
static void syntax(LONG at, const char *msg)
{
    G.line = at;
    fail(E_SCRIPT, "%s", msg);
}

static PNode *newNode(int type, LONG at)
{
    PNode *n = xmalloc(sizeof(*n));
    n->type = type;
    n->line = at;
    return n;
}

static void skip(void)
{
    for (;;) {
        if (*src == '\n') { line++; src++; }
        else if (*src == ';') while (*src && *src != '\n') src++;
        else if (*src && *src <= ' ') src++;
        else if (*src == 0xa0) src++;
        else return;
    }
}

static int hexval(UBYTE c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 32;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Unescape in place; the result is never longer than the source. */
static char *lexString(void)
{
    UBYTE q = *src++, *d = src, *start = src;
    LONG at = line;
    for (;;) {
        UBYTE c = *src++;
        if (!c) syntax(at, S(MSG_ERR_UNTERMSTR));
        if (c == q) break;
        if (c == '\n') line++;
        if (c == '\\') {
            c = *src++;
            switch (c) {
            case 0: syntax(at, S(MSG_ERR_UNTERMSTR));
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'v': c = '\v'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case '\r': if (*src == '\n') src++;  /* fall through */
            case '\n': line++; continue;                 /* line continuation */
            case 'x':
                if (hexval(*src) >= 0) {
                    c = hexval(*src++);
                    if (hexval(*src) >= 0) c = c * 16 + hexval(*src++);
                }
                break;
            default:
                if (c >= '0' && c <= '7') {
                    int i;
                    c -= '0';
                    for (i = 0; i < 2 && *src >= '0' && *src <= '7'; i++) c = c * 8 + *src++ - '0';
                }
            }
        }
        *d++ = c;
    }
    {
        /* d may equal src-1 (closing quote), so terminate in a private copy */
        char *s = xmalloc(d - start + 1);
        memcpy(s, start, d - start);
        return s;
    }
}

static BOOL lexNumber(const char *t, LONG *out)
{
    ULONG v = 0;
    BOOL neg = FALSE;
    if (*t == '$') {
        if (!*++t) return FALSE;
        for (; *t; t++) { int h = hexval(*t); if (h < 0) return FALSE; v = v * 16 + h; }
    } else if (*t == '%') {
        if (!*++t) return FALSE;
        for (; *t; t++) { if (*t != '0' && *t != '1') return FALSE; v = v * 2 + *t - '0'; }
    } else {
        if (*t == '-' || *t == '+') { neg = *t == '-'; t++; }
        if (!*t) return FALSE;
        for (; *t; t++) { if (*t < '0' || *t > '9') return FALSE; v = v * 10 + *t - '0'; }
    }
    *out = neg ? -v : v;
    return TRUE;
}

/* Append k to the list starting at *first; *tail is its end. */
static PNode **append(PNode **first, PNode **tail, PNode *k)
{
    PNode *n;
    *tail = k;
    if (k->type == N_LIST && k->u.kids->type == N_SYM && !stricmpLatin(k->u.kids->u.sym->name, "trace"))
        for (n = *first; n; n = n->next) n->hasTrace = TRUE;
    return &k->next;
}

static PNode *parseItem(int depth)
{
    PNode *n;
    if (*src == '(') {
        PNode **tail;
        LONG at = line;
        if (depth > 200) syntax(at, S(MSG_ERR_DEEP));
        n = newNode(N_LIST, at);
        tail = &n->u.kids;
        src++;
        for (;;) {
            PNode *k;
            skip();
            if (!*src) syntax(at, S(MSG_ERR_PAREN));
            if (*src == ')') { src++; break; }
            k = parseItem(depth + 1);
            tail = append(&n->u.kids, tail, k);
        }
        if (!n->u.kids) syntax(at, S(MSG_ERR_EMPTY));
        if (n->u.kids->type == N_NUM) syntax(at, S(MSG_ERR_INTFIRST));
        if (n->u.kids->type == N_SYM) {
            Symbol *s = n->u.kids->u.sym;
            PNode *name = n->u.kids->next;
            if (!stricmpLatin(s->name, "welcome")) G.hasWelcome = TRUE;
            /* make procedures callable before their definition is executed */
            if (!stricmpLatin(s->name, "procedure") && name && name->type == N_SYM && !name->u.sym->proc)
                name->u.sym->proc = name;
        }
        return n;
    }
    if (*src == '"' || *src == '\'') {
        LONG at = line;
        char *s = lexString();
        n = newNode(N_STR, at);
        n->u.str = s;
        return n;
    }
    {
        UBYTE *start = src, save;
        LONG v;
        while (*src > ' ' && *src != 0xa0 && *src != '(' && *src != ')' &&
               *src != ';' && *src != '"' && *src != '\'') src++;
        save = *src;
        *src = 0;
        if (lexNumber((char *)start, &v)) {
            n = newNode(N_NUM, line);
            n->u.num = v;
        } else {
            n = newNode(N_SYM, line);
            n->u.sym = intern((char *)start);
        }
        *src = save;
        return n;
    }
}

PNode *parseScript(char *text, LONG len)
{
    PNode *root = newNode(N_LIST, 1), **tail = &root->u.kids;
    src = (UBYTE *)text;
    line = 1;
    for (;;) {
        PNode *n;
        skip();
        if (!*src) {
            if ((char *)src == text + len) break;
            syntax(line, S(MSG_ERR_CLAUSE));    /* a NUL: not a text file */
        }
        if (*src == ')') syntax(line, S(MSG_ERR_PAREN));
        if (*src != '(') syntax(line, S(MSG_ERR_CLAUSE));
        n = parseItem(0);
        tail = append(&root->u.kids, tail, n);
    }
    return root;
}
