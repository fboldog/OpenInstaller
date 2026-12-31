/* Script evaluator.  SPDX-License-Identifier: MIT */
#include "installer.h"

#define MAXDEPTH 400

Value num(LONG n) { Value v; v.t = V_NUM; v.n = n; return v; }
Value str(const char *s) { Value v; v.t = V_STR; v.s = s; return v; }
Value nil(void) { Value v; v.t = V_NIL; v.n = 0; return v; }

LONG toNum(Value v)
{
    const char *p;
    ULONG n = 0;
    BOOL neg = FALSE;
    if (v.t != V_STR) return v.n;
    for (p = v.s; *p == ' ' || *p == '\t'; p++);
    if (*p == '-' || *p == '+') neg = *p++ == '-';
    if (*p == '$') {
        for (p++;; p++) {
            char c = *p | 32;
            if (*p >= '0' && *p <= '9') n = n * 16 + *p - '0';
            else if (c >= 'a' && c <= 'f') n = n * 16 + c - 'a' + 10;
            else break;
        }
    } else if (*p == '%') for (p++; *p == '0' || *p == '1'; p++) n = n * 2 + *p - '0';
    else for (; *p >= '0' && *p <= '9'; p++) n = n * 10 + *p - '0';
    return neg ? -n : n;
}

const char *toStr(Value v)
{
    if (v.t == V_STR) return v.s;
    if (v.t == V_NIL) return "";
    return tfmt("%ld", v.n);
}

BOOL isTrue(Value v) { return v.t == V_STR ? *v.s != 0 : v.n != 0; }

void setSym(Symbol *s, Value v)
{
    char *old = (char *)(s->v.t == V_STR ? s->v.s : NULL);
    if (v.t == V_STR) v.s = xstrdup(v.s);
    s->v = v;
    free(old);
}
void setSymStr(Symbol *s, const char *t) { setSym(s, str(t)); }
void setSymNum(Symbol *s, LONG n) { setSym(s, num(n)); }

/* ---- argument access --------------------------------------------------- */

Param *param(Args *a, int id)
{
    Param *p, *hit = NULL;
    for (p = a->params; p; p = p->next) if (p->id == id) hit = p;   /* last one wins */
    return hit;
}

const char *joinArgs(Value *v, int n, const char *sep)
{
    ULONG len = 1, sl = strlen(sep);
    int i;
    const char **s = tmpAlloc((n + 1) * sizeof(char *));
    char *out, *o;
    for (i = 0; i < n; i++) { s[i] = toStr(v[i]); len += strlen(s[i]) + sl; }
    out = o = tmpAlloc(len);
    for (i = 0; i < n; i++) {
        if (i) { strcpy(o, sep); o += sl; }
        strcpy(o, s[i]);
        o += strlen(o);
    }
    *o = 0;
    return out;
}

const char *paramStr(Args *a, int id)
{
    Param *p = param(a, id);
    return p ? joinArgs(p->v, p->n, "") : NULL;
}

LONG argNum(Args *a, int i) { return i < a->n ? toNum(a->v[i]) : 0; }
const char *argStr(Args *a, int i) { return i < a->n ? toStr(a->v[i]) : ""; }

int userLevel(void) { return toNum(G.sLevel->v); }
BOOL pretending(Args *a) { return toNum(G.sPretend->v) && !param(a, P_SAFE); }

/* Novices are never asked, whatever level the script names. */
BOOL needConfirm(Args *a)
{
    Param *p = param(a, P_CONFIRM);
    int level = EXPERT;
    if (!p || userLevel() == NOVICE) return FALSE;
    if (p->n) {
        Value v = p->v[0];
        if (v.t == V_STR && !stricmpLatin(v.s, "average")) level = AVERAGE;
        else if (v.t != V_STR || stricmpLatin(v.s, "expert")) level = toNum(v);
    }
    return userLevel() >= level;
}

/* ---- evaluation -------------------------------------------------------- */

static void collect(PNode *kids, Args *a);
static inline BOOL collectArg(PNode *k, Args *a, Value *v);
static BOOL isTrace(PNode *n);
static Value fnIf(PNode *k, int id);
static Value fnSelect(PNode *k, int id);
static Value fnLoop(PNode *k, int until);

/* The value of a constant or variable. */
static inline void atom(PNode *n, Value *v)
{
    if (n->type == N_SYM) {
        *v = n->u.sym->v;
        if (v->t == V_STR) v->s = tmpStr(v->s); /* the symbol may change meanwhile */
    } else if (n->type == N_NUM) { v->t = V_NUM; v->n = n->u.num; }
    else { v->t = V_STR; v->s = n->u.str; }
}

static inline void checkStack(void)
{
    volatile UBYTE here;
    if (&here < G.stackLow) fail(E_SCRIPT, "%s", S(MSG_ERR_DEEP));
}

static void addParam(Args *a, PNode *h)
{
    Param *p = tmpAlloc(sizeof(*p)), **tail = &a->params;
    Args sub;
    p->id = h->u.sym->fn->id;
    p->kids = h->next;
    p->next = NULL;
    p->n = 0;
    p->v = NULL;
    if (p->id != P_BACK) {                      /* (back) is code to run later */
        collect(h->next, &sub);
        p->v = sub.v;
        p->n = sub.n;
    }
    while (*tail) tail = &(*tail)->next;
    *tail = p;
}

/* Evaluate one argument of a statement, a list.  TRUE if it has a value, FALSE if it
 * was a parameter.  Parameters may also be chosen by code, as in
 *   (askbool (if expert (prompt "...") (prompt "...")) (help "..."))      */
static BOOL collectList(PNode *k, Args *a, Value *v)
{
    PNode *h, *t;
    const Builtin *b;

    checkStack();
    *v = nil();
    h = k->u.kids;
    if (h->type == N_LIST) {                    /* a block of statements */
        BOOL value = TRUE;
        if (h->hasTrace) { *v = eval(k); return TRUE; }
        for (t = h; t; t = t->next) value = collectArg(t, a, v);
        return value;
    }
    b = h->type == N_SYM && !h->u.sym->proc ? h->u.sym->fn : NULL;
    if (b && b->special == fnIf && h->next) {
        G.line = k->line;
        t = h->next->next;
        if (!isTrue(eval(h->next)) && t) t = t->next;
        return t ? collectArg(t, a, v) : TRUE;
    }
    if (b && b->special == fnSelect && h->next) {
        LONG n;
        G.line = k->line;
        n = toNum(eval(h->next));
        for (t = h->next->next; t && n > 0; t = t->next) n--;
        if (t && n == 0) return collectArg(t, a, v);
        fail(E_ARGS, "%s", S(MSG_ERR_SELECT));
    }
    if (b && b->special == fnLoop && h->next) {
        for (;;) {
            Value x;
            if (!b->id && !isTrue(eval(h->next))) return TRUE;
            for (t = h->next->next; t; t = t->next) collectArg(t, a, &x);
            if (b->id && isTrue(eval(h->next))) return TRUE;
            guiPoll();
        }
    }
    if (b && !b->fn && !b->special) { addParam(a, h); return FALSE; }
    *v = eval(k);
    return TRUE;
}

/* The same for anything.  Most arguments are constants and variables, and
 * this is where scripts spend their time. */
static inline BOOL collectArg(PNode *k, Args *a, Value *v)
{
    if (k->type == N_LIST) return collectList(k, a, v);
    atom(k, v);
    return TRUE;
}

static void collect(PNode *kids, Args *a)
{
    PNode *k;
    Value *v;
    ULONG size = sizeof(Value);
    a->params = NULL;
    for (k = kids; k; k = k->next) size += sizeof(Value);
    a->v = v = tmpAlloc(size);
    for (k = kids; k; k = k->next)
        if (collectArg(k, a, v)) v++;
    a->n = v - a->v;
}

static Value callProc(PNode *def, PNode *kids)
{
    PNode *formal = def->next, *n;
    Args a;
    int i = 0;
    collect(kids, &a);
    for (n = formal; n && n->type == N_SYM; n = n->next, i++)
        if (i < a.n) setSym(n->u.sym, a.v[i]);
    return evalSeq(n);
}

static Value format(const char *fmt, PNode *kids)
{
    Args a;
    LONG *l;
    const char *p;
    int i = 0;
    collect(kids, &a);
    l = tmpAlloc((a.n + 1) * sizeof(LONG));
    for (i = 0; i < a.n; i++) l[i] = 0;
    /* convert each argument to what its conversion expects */
    for (i = 0, p = fmt; *p && i < a.n; p++) {
        if (*p != '%') continue;
        p++;
        if (*p == '%') continue;
        while (*p && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '.' || *p == 'l')) p++;
        if (!*p) break;
        l[i] = *p == 's' ? (LONG)toStr(a.v[i]) : toNum(a.v[i]);
        i++;
    }
    return str(formatLongs(fmt, l, a.n));
}

static Value call(PNode *n)
{
    PNode *h = n->u.kids;
    Symbol *s;
    const Builtin *b;

    if (h->type == N_STR) return format(h->u.str, h->next);
    if (h->type == N_LIST) return evalSeq(h);
    s = h->u.sym;
    if (s->proc) return callProc(s->proc, h->next);
    b = s->fn;
    if (b && b->special) return b->special(h->next, b->id);
    if (b && b->fn) {
        Args a;
        collect(h->next, &a);
        a.name = s->name;
        G.line = n->line;
        if (a.n < b->min) fail(E_ARGS, S(MSG_ERR_TOOFEW), s->name);
        return b->fn(&a, b->id);
    }
    if (b) fail(E_SCRIPT, S(MSG_ERR_PARAMOUT), s->name);
    if (s->v.t == V_STR) return format(tmpStr(s->v.s), h->next);
    fail(E_ARGS, S(MSG_ERR_NOFUNC), s->name);
}

Value eval(PNode *n)
{
    Value v;
    void *mark;
    if (n->type != N_LIST) { atom(n, &v); return v; }
    if (++G.depth > MAXDEPTH) fail(E_SCRIPT, "%s", S(MSG_ERR_DEEP));
    checkStack();
    G.line = n->line;
    mark = tmpMark();
    v = call(n);
    if (v.t == V_STR) v.s = tmpFree(mark, v.s);
    else tmpFree(mark, NULL);
    G.depth--;
    return v;
}

/* ---- sequences and backtracing ------------------------------------------
 * (trace) records a position in the enclosing statement sequence;
 * (retrace) unwinds to the last-but-one recorded position. */

typedef struct Trace { Frame *owner; PNode *at; } Trace;
#define MAXTRACE 256
static Trace traces[MAXTRACE];
static int ntrace;

static BOOL isTrace(PNode *n)
{
    return n->type == N_LIST && n->u.kids->type == N_SYM &&
           n->u.kids->u.sym->fn && n->u.kids->u.sym->fn->special &&
           n->u.kids->u.sym->fn->id == -1;
}

static Value evalTraced(PNode *first)
{
    Frame f;
    PNode *volatile n = first;
    Value v = nil();
    const int base = ntrace;

    f.prev = G.frame;
    f.tmpMark = tmpMark();
    f.depth = G.depth;
    if (setjmp(f.jb)) {
        G.depth = f.depth;
        if (G.err == E_RETRACE && ntrace > 0 && traces[ntrace - 1].owner == &f) {
            n = traces[ntrace - 1].at->next;    /* target stays on the stack */
            tmpFree(f.tmpMark, NULL);
        } else {
            G.frame = f.prev;
            if (G.err != E_RETRACE) ntrace = base;
            rethrow();
        }
    }
    G.frame = &f;
    v = nil();
    while (n) {
        PNode *cur = n;
        if (isTrace(cur)) {
            if (ntrace == MAXTRACE) {           /* forget the oldest position */
                memmove(traces, traces + 1, (MAXTRACE - 1) * sizeof(Trace));
                ntrace--;
            }
            traces[ntrace].owner = &f;
            traces[ntrace++].at = cur;
        } else v = eval(cur);
        n = cur->next;
    }
    /* positions inside this sequence cannot be resumed once it is left */
    while (ntrace > 0 && traces[ntrace - 1].owner == &f) ntrace--;
    G.frame = f.prev;
    return v;
}

static Value evalSeqTrace(PNode *n, BOOL hasTrace)
{
    Value v = nil();
    if (hasTrace) return evalTraced(n);
    for (; n; n = n->next) {
        if (v.t == V_STR && n->next) v = nil();
        v = eval(n);
    }
    return v;
}

Value evalSeq(PNode *n)
{
    return evalSeqTrace(n, n && n->hasTrace);
}

static Value fnTrace(PNode *kids, int id) { return nil(); }

static Value fnRetrace(PNode *kids, int id)
{
    if (ntrace < 2) return nil();               /* nowhere to go back to */
    guiPoll();                                  /* it may be an endless loop */
    ntrace--;
    G.err = E_RETRACE;
    rethrow();
}

/* ---- control flow -------------------------------------------------------- */

static void need(PNode *k, const char *name) { if (!k) fail(E_ARGS, S(MSG_ERR_TOOFEW), name); }

static Value fnIf(PNode *k, int id)
{
    need(k, "if");
    if (isTrue(eval(k))) return k->next ? eval(k->next) : nil();
    return k->next && k->next->next ? eval(k->next->next) : nil();
}

static Value fnLoop(PNode *k, int until)
{
    void *mark = tmpMark();
    need(k, until ? "until" : "while");
    for (;;) {
        if (!until && !isTrue(eval(k))) break;
        evalSeq(k->next);
        if (until && isTrue(eval(k))) break;
        tmpFree(mark, NULL);
        guiPoll();
    }
    return nil();
}

static Value fnSelect(PNode *k, int id)
{
    LONG n;
    need(k, "select");
    n = toNum(eval(k));
    for (k = k->next; k && n > 0; k = k->next) n--;
    if (!k || n < 0) fail(E_ARGS, "%s", S(MSG_ERR_SELECT));
    return eval(k);
}

static Value fnSet(PNode *k, int id)
{
    Value v = nil();
    need(k, "set");
    while (k) {
        Symbol *s;
        if (id) s = intern(toStr(eval(k)));     /* symbolset */
        else {
            if (k->type != N_SYM) fail(E_ARGS, "%s", S(MSG_ERR_SYMBOL));
            s = k->u.sym;
        }
        k = k->next;
        v = k ? eval(k) : nil();
        setSym(s, v);
        if (k) k = k->next;
    }
    return v;
}

static Value fnProcedure(PNode *k, int id)
{
    if (!k || k->type != N_SYM) fail(E_ARGS, "%s", S(MSG_ERR_SYMBOL));
    k->u.sym->proc = k;
    return nil();
}

static Value fnOnerror(PNode *k, int id) { G.onerror = k; return nil(); }

/* As in the original, every error is caught whatever the flags say; only
 * (exit), (abort) and backtracing pass through. */
static Value fnTrap(PNode *k, int id)
{
    Frame f;
    int e;
    need(k, "trap");
    eval(k);
    f.prev = G.frame;
    f.tmpMark = tmpMark();
    f.depth = G.depth;
    e = setjmp(f.jb);
    if (!e) {
        G.frame = &f;
        evalSeq(k->next);
        G.frame = f.prev;
        return num(E_NONE);
    }
    G.frame = f.prev;
    if (G.err >= E_EXIT) rethrow();
    G.depth = f.depth;
    tmpFree(f.tmpMark, NULL);
    setSymStr(G.sErrMsg, G.errMsg);
    logf_(S(MSG_LOG_TRAPPED), G.errMsg);
    return num(G.err);
}

typedef struct Each { struct Each *next; LONG type; char name[1]; } Each;

static Value fnForeach(PNode *k, int id)
{
    const char *dir, *pat;
    char *tok;
    Each *first = NULL, *e, **pp;
    BPTR lock;
    struct FileInfoBlock *fib;
    LONG io = 0;

    need(k, "foreach");
    need(k->next, "foreach");
    dir = toStr(eval(k));
    pat = toStr(eval(k->next));
    tok = tmpPattern(pat, NULL);
    fib = tmpAlloc(sizeof(*fib) + 4);
    fib = (struct FileInfoBlock *)(((ULONG)fib + 3) & ~3);
    if (!(lock = Lock((STRPTR)dir, SHARED_LOCK))) failDos(S(MSG_ERR_READDIR), dir);
    if (Examine(lock, fib) && fib->fib_DirEntryType > 0) {
        while (ExNext(lock, fib)) {
            if (!MatchPatternNoCase(tok, fib->fib_FileName)) continue;
            /* malloc: tmpAlloc could throw while the lock is held */
            if (!(e = malloc(sizeof(*e) + strlen(fib->fib_FileName)))) { io = ERROR_NO_FREE_STORE; break; }
            strcpy(e->name, fib->fib_FileName);
            e->type = fib->fib_DirEntryType;
            for (pp = &first; *pp && stricmpLatin((*pp)->name, e->name) < 0; pp = &(*pp)->next);
            e->next = *pp;
            *pp = e;
        }
        if (!io && (io = IoErr()) == ERROR_NO_MORE_ENTRIES) io = 0;
    } else io = IoErr() ? IoErr() : ERROR_OBJECT_WRONG_TYPE;
    UnLock(lock);
    if (!io) {
        /* the list is complete before any statement runs, so scripts may
         * delete or rename what they iterate over */
        Each *copy = NULL, **tail = &copy;
        for (e = first; e; e = e->next) {
            Each *c = tmpAlloc(sizeof(*c) + strlen(e->name));
            strcpy(c->name, e->name);
            c->type = e->type;
            c->next = NULL;
            *tail = c;
            tail = &c->next;
        }
        while ((e = first)) { first = e->next; free(e); }
        for (e = copy; e; e = e->next) {
            void *mark = tmpMark();
            setSymStr(G.sEachName, e->name);
            setSymNum(G.sEachType, e->type);
            evalSeq(k->next->next);
            tmpFree(mark, NULL);
            guiPoll();
        }
        return nil();
    }
    while ((e = first)) { first = e->next; free(e); }
    SetIoErr(io);
    failDos(S(MSG_ERR_READDIR), dir);
}

static const Builtin control[] = {
    { "if", 0, fnIf }, { "while", 0, fnLoop, 0 }, { "until", 0, fnLoop, 1 },
    { "select", 0, fnSelect }, { "set", 0, fnSet, 0 }, { "symbolset", 0, fnSet, 1 },
    { "procedure", 0, fnProcedure }, { "onerror", 0, fnOnerror }, { "trap", 0, fnTrap },
    { "foreach", 0, fnForeach }, { "trace", 0, fnTrace, -1 }, { "retrace", 0, fnRetrace },
    /* parameters */
    { "help", 0, 0, P_HELP }, { "prompt", 0, 0, P_PROMPT }, { "choices", 0, 0, P_CHOICES },
    { "pattern", 0, 0, P_PATTERN }, { "all", 0, 0, P_ALL }, { "source", 0, 0, P_SOURCE },
    { "dest", 0, 0, P_DEST }, { "newname", 0, 0, P_NEWNAME }, { "confirm", 0, 0, P_CONFIRM },
    { "safe", 0, 0, P_SAFE }, { "infos", 0, 0, P_INFOS }, { "settooltype", 0, 0, P_SETTOOLTYPE },
    { "setdefaulttool", 0, 0, P_SETDEFAULTTOOL }, { "setstack", 0, 0, P_SETSTACK },
    { "noposition", 0, 0, P_NOPOSITION }, { "default", 0, 0, P_DEFAULT }, { "range", 0, 0, P_RANGE },
    { "command", 0, 0, P_COMMAND }, { "append", 0, 0, P_APPEND }, { "files", 0, 0, P_FILES },
    { "include", 0, 0, P_INCLUDE }, { "optional", 0, 0, P_OPTIONAL }, { "fonts", 0, 0, P_FONTS },
    { "disk", 0, 0, P_DISK }, { "resident", 0, 0, P_RESIDENT }, { "swapcolors", 0, 0, P_SWAPCOLORS },
    { "newpath", 0, 0, P_NEWPATH }, { "noreq", 0, 0, P_NOREQ }, { "assigns", 0, 0, P_ASSIGNS },
    { "nogauge", 0, 0, P_NOGAUGE }, { "compression", 0, 0, P_COMPRESSION }, { "quiet", 0, 0, P_QUIET },
    { "gettooltype", 0, 0, P_GETTOOLTYPE }, { "getdefaulttool", 0, 0, P_GETDEFAULTTOOL },
    { "getstack", 0, 0, P_GETSTACK }, { "setposition", 0, 0, P_SETPOSITION },
    { "getposition", 0, 0, P_GETPOSITION }, { "delopts", 0, 0, P_DELOPTS }, { "back", 0, 0, P_BACK },
    { 0 }
};

static void addTable(const Builtin *b) { for (; b->name; b++) intern(b->name)->fn = b; }

void initSymbols(void)
{
    static const struct { const char *name; int msg; } helps[] = {
        { "@askoptions-help", MSG_HELP_ASKOPTIONS }, { "@askchoice-help", MSG_HELP_ASKCHOICE },
        { "@asknumber-help", MSG_HELP_ASKNUMBER }, { "@askstring-help", MSG_HELP_ASKSTRING },
        { "@askdisk-help", MSG_HELP_ASKDISK }, { "@askfile-help", MSG_HELP_ASKFILE },
        { "@askdir-help", MSG_HELP_ASKDIR }, { "@copylib-help", MSG_HELP_COPYLIB },
        { "@copyfiles-help", MSG_HELP_COPYFILES }, { "@makedir-help", MSG_HELP_MAKEDIR },
        { "@startup-help", MSG_HELP_STARTUP }, { 0 }
    };
    int i;
    addTable(control);
    addTable(coreFuncs);
    addTable(dosFuncs);
    addTable(fileFuncs);
    addTable(askFuncs);
    addTable(sysFuncs);
    for (i = 0; helps[i].name; i++) setSymStr(intern(helps[i].name), S(helps[i].msg));
    setSymNum(intern("TRUE"), 1);
    setSymNum(intern("FALSE"), 0);
    setSymNum(intern("@installer-version"), ((LONG)VERSION << 16) | REVISION);
    G.sPretend = intern("@pretend");
    G.sLevel = intern("@user-level");
    G.sErrMsg = intern("@error-msg");
    G.sSpecial = intern("@special-msg");
    G.sIoErr = intern("@ioerr");
    G.sEachName = intern("@each-name");
    G.sEachType = intern("@each-type");
    G.sDest = intern("@default-dest");
    G.sApp = intern("@app-name");
    G.sIcon = intern("@icon");
    G.sLang = intern("@language");
    G.sExecDir = intern("@execute-dir");
    G.sAbort = intern("@abort-button");
    setSymNum(G.sPretend, 0);
    setSymNum(G.sIoErr, 0);
    setSymStr(G.sErrMsg, "");
    setSymStr(G.sSpecial, "");
    setSymStr(G.sExecDir, "");
    setSymStr(G.sAbort, "");
    setSymStr(G.sApp, "");
    setSymStr(G.sIcon, "");
}
