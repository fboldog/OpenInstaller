/* Temporary string pool, formatting and error unwinding.
 * SPDX-License-Identifier: MIT */
#include "installer.h"

typedef struct Tmp { struct Tmp *next; ULONG size; } Tmp;
static Tmp *pool;

void *tmpAlloc(ULONG size)
{
    Tmp *t = malloc(sizeof(Tmp) + size);
    if (!t) fail(E_MEM, "%s", S(MSG_NOMEM));
    t->size = size;
    t->next = pool;
    pool = t;
    return t + 1;
}

void *tmpMark(void) { return pool; }

/* Release everything allocated since mark, except the block holding keep. */
void tmpFree(void *mark, const char *keep)
{
    Tmp *t = pool, *n, *kept = NULL;
    while (t && t != mark) {
        n = t->next;
        if (keep && keep >= (char *)(t + 1) && keep < (char *)(t + 1) + t->size) kept = t;
        else free(t);
        t = n;
    }
    pool = mark;
    if (kept) { kept->next = pool; pool = kept; }
}

char *tmpStrN(const char *s, LONG n)
{
    char *d = tmpAlloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

char *tmpStr(const char *s) { return tmpStrN(s, strlen(s)); }

void *xmalloc(ULONG size)
{
    void *p = calloc(1, size);
    if (!p) fail(E_MEM, "%s", S(MSG_NOMEM));
    return p;
}

char *xstrdup(const char *s)
{
    char *d = xmalloc(strlen(s) + 1);
    strcpy(d, s);
    return d;
}

/* RawDoFmt compatible subset, but bounded and always taking longs. */
char *formatLongs(const char *fmt, const LONG *args, int n)
{
    char *out = NULL;
    ULONG len = 0;
    int pass;

    for (pass = 0; pass < 2; pass++) {
        const char *f = fmt;
        char *o = out;
        int a = 0;
        len = 0;
#define PUT(c) do { if (o) *o++ = (c); len++; } while (0)
        while (*f) {
            char tmp[36], pad = ' ';
            const char *s;
            BOOL left = FALSE;
            LONG width = 0, limit = -1, l, v;
            if (*f != '%') { PUT(*f); f++; continue; }
            f++;
            if (*f == '%') { PUT('%'); f++; continue; }
            if (!*f) break;
            if (*f == '-') { left = TRUE; f++; }
            if (*f == '0') { pad = '0'; f++; }
            while (*f >= '0' && *f <= '9') { width = width * 10 + *f++ - '0'; if (width > 512) width = 512; }
            if (*f == '.') {
                f++; limit = 0;
                while (*f >= '0' && *f <= '9') { limit = limit * 10 + *f++ - '0'; if (limit > 10000) limit = 10000; }
            }
            if (*f == 'l') f++;
            v = a < n ? args[a] : 0;
            a++;
            s = tmp;
            switch (*f) {
            case 's': s = v ? (const char *)v : ""; break;
            case 'c': tmp[0] = v; tmp[1] = 0; break;
            case 'd': case 'u': case 'x': case 'X': {
                char *p = tmp + sizeof(tmp);
                ULONG u = v, base = (*f == 'd' || *f == 'u') ? 10 : 16;
                BOOL neg = *f == 'd' && v < 0;
                if (neg) u = -u;
                *--p = 0;
                do { *--p = "0123456789ABCDEF"[u % base]; u /= base; } while (u);
                if (neg) *--p = '-';
                s = p;
                break;
            }
            case 0: s = ""; f--; break;
            default: tmp[0] = *f; tmp[1] = 0; break;
            }
            f++;
            l = strlen(s);
            if (limit >= 0 && l > limit) l = limit;
            if (!left) {
                if (pad == '0' && *s == '-') { PUT('-'); s++; l--; width--; }
                while (width > l) { PUT(pad); width--; }
            }
            width -= l;
            while (l-- > 0) { PUT(*s); s++; }
            while (left && width-- > 0) PUT(' ');
        }
#undef PUT
        if (!pass) out = tmpAlloc(len + 1);
        else *o = 0;
    }
    return out;
}

char *tfmt(const char *fmt, ...)
{
    LONG a[8];
    int i, n = 0;
    const char *p;
    va_list va;
    for (p = fmt; *p; p++)              /* one long per conversion */
        if (*p == '%') { if (p[1] == '%') p++; else if (n < 8) n++; }
    va_start(va, fmt);
    for (i = 0; i < n; i++) a[i] = va_arg(va, LONG);
    va_end(va);
    return formatLongs(fmt, a, n);
}

void rethrow(void)
{
    if (!G.frame) { fatalRequest(G.errMsg); exit(20); }     /* cannot happen */
    guiProgressDrop();
    longjmp(G.frame->jb, 1);
}

static void setMsg(const char *s)
{
    if (s != G.errMsg) {
        strncpy(G.errMsg, s, sizeof(G.errMsg) - 1);
        G.errMsg[sizeof(G.errMsg) - 1] = 0;
    }
}

static void vfail(int type, const char *fmt, va_list va)
{
    static BOOL nested;
    G.err = type;
    G.errLine = G.line;
    if (type == E_MEM || nested) setMsg(S(MSG_NOMEM));   /* formatting needs memory */
    else {
        LONG a[4];
        int i, n = 0;
        const char *p;
        for (p = fmt; *p; p++) if (*p == '%') { if (p[1] == '%') p++; else if (n < 4) n++; }
        for (i = 0; i < n; i++) a[i] = va_arg(va, LONG);
        nested = TRUE;
        setMsg(formatLongs(fmt, a, n));
        nested = FALSE;
    }
}

void fail(int type, const char *fmt, ...)
{
    va_list va;
    va_start(va, fmt);
    vfail(type, fmt, va);
    va_end(va);
    rethrow();
}

void failDos(const char *fmt, ...)
{
    LONG io = IoErr();
    va_list va;
    if (G.sIoErr) setSymNum(G.sIoErr, io);
    va_start(va, fmt);
    vfail(E_DOS, fmt, va);
    va_end(va);
    SetIoErr(io);
    rethrow();
}
