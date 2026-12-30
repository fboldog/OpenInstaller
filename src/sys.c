/* Statements acting on the system: startup files, icons, commands, assigns,
 * Workbench objects, messages and script termination.
 * SPDX-License-Identifier: MIT */
#include "installer.h"
#include <proto/wb.h>

int confirmed(Args *a, const char *defText);
struct Library *WorkbenchBase;

/* ---- whole-file helpers ---------------------------------------------------- */

char *readFile(const char *name, LONG *len)
{
    BPTR f = Open((STRPTR)name, MODE_OLDFILE);
    LONG n;
    char *b = NULL;
    if (!f) return NULL;
    Seek(f, 0, OFFSET_END);
    n = Seek(f, 0, OFFSET_BEGINNING);
    if (n >= 0 && (b = AllocVec(n + 1, MEMF_ANY))) {
        if (Read(f, b, n) != n) { FreeVec(b); b = NULL; }
        else { b[n] = 0; if (len) *len = n; }
    } else if (n >= 0) SetIoErr(ERROR_NO_FREE_STORE);
    Close(f);
    return b;
}

/* readFile() into the temporary pool */
static char *tmpRead(const char *name, LONG *len)
{
    LONG n;
    char *b = readFile(name, &n), *t;
    if (!b) return NULL;
    if (!(t = malloc(1))) { FreeVec(b); return NULL; }
    free(t);
    t = tmpStrN(b, n);
    FreeVec(b);
    if (len) *len = n;
    return t;
}

/* Replace a file without ever leaving a half written one behind. */
static BOOL replaceFile(const char *name, const char *a, LONG na, const char *b, const char *c)
{
    const char *tmp = tfmt("%s.new", name), *old = tfmt("%s.bak", name);
    LONG nb = strlen(b), nc = strlen(c), io;
    BPTR f = Open((STRPTR)tmp, MODE_NEWFILE);
    BOOL ok, had;
    if (!f) return FALSE;
    ok = Write(f, (APTR)a, na) == na && Write(f, (APTR)b, nb) == nb && Write(f, (APTR)c, nc) == nc;
    io = IoErr();
    if (!Close(f)) { ok = FALSE; io = IoErr(); }
    if (ok) {
        had = pathType(name) == 1;
        if (had) {
            SetProtection((STRPTR)old, 0);
            DeleteFile((STRPTR)old);
            ok = Rename((STRPTR)name, (STRPTR)old) != 0;
        }
        if (ok && !Rename((STRPTR)tmp, (STRPTR)name)) {
            io = IoErr();
            if (had) Rename((STRPTR)old, (STRPTR)name);
            ok = FALSE;
        } else if (!ok) io = IoErr();
        if (ok && had) DeleteFile((STRPTR)old);
    }
    if (!ok) { DeleteFile((STRPTR)tmp); SetIoErr(io); }
    return ok;
}

/* ---- startup ----------------------------------------------------------------- */

static const char *findNoCase(const char *hay, const char *needle)
{
    LONG n = strlen(needle);
    for (; *hay; hay++) if (!Strnicmp((STRPTR)hay, (STRPTR)needle, n)) return hay;
    return NULL;
}

/* Does this script, or one it executes, run User-Startup? */
static BOOL runsUserStartup(const char *file, int depth)
{
    char *t = tmpRead(file, NULL), *p, *e;
    if (!t) return FALSE;
    for (p = t; *p; p = e) {
        for (e = p; *e && *e != '\n'; e++);
        if (*e) *e++ = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == ';') continue;
        if (findNoCase(p, "user-startup")) return TRUE;
        if (depth < 10 && !Strnicmp(p, "execute ", 8)) {
            char *n = p + 8, *q;
            while (*n == ' ' || *n == '"') n++;
            for (q = n; *q && *q != ' ' && *q != '"'; q++);
            *q = 0;
            if (*n && runsUserStartup(n, depth + 1)) return TRUE;
        }
    }
    return FALSE;
}

static Value fnStartup(Args *a, int id)
{
    const char *app = argStr(a, 0), *dir = pathType("SYS:S") == 2 ? "SYS:S" : "S:";
    const char *us = tmpAddPart(dir, "User-Startup"), *ss = tmpAddPart(dir, "Startup-Sequence");
    const char *cmds = "", *begin = tfmt(";BEGIN %s\n", app), *end = tfmt(";END %s\n", app), *p, *q;
    const char *prompt = paramStr(a, P_PROMPT);
    Param *c;
    char *old;
    LONG n = 0;

    for (c = a->params; c; c = c->next) if (c->id == P_COMMAND) {
        const char *l = joinArgs(c->v, c->n, "");
        LONG k = strlen(l);
        cmds = tfmt("%s%s%s", cmds, l, k && l[k - 1] == '\n' ? "" : "\n");
    }
    if (userLevel() > NOVICE || param(a, P_CONFIRM)) {
        Page g;
        int r;
        memset(&g, 0, sizeof(g));
        g.kind = PG_TEXT;
        g.text = tfmt(S(MSG_STARTUP_CONFIRM), prompt ? prompt : "", us, cmds);
        g.help = paramStr(a, P_HELP);
        if (!g.help || !*g.help) g.help = S(MSG_HELP_STARTUP);
        g.ok = S(MSG_PROCEED);
        g.no = S(MSG_SKIP);
        g.canAbort = TRUE;
        g.back = param(a, P_BACK) != NULL;
        r = guiPage(&g);
        if (r == R_BACK) { evalSeq(param(a, P_BACK)->kids); return nil(); }
        if (r == R_NO) { logf_(S(MSG_LOG_SKIPPED), a->name, app); return nil(); }
    }
    logf_(S(MSG_LOG_STARTUP), us, app);
    if (pretending(a)) return nil();

    old = tmpRead(us, &n);
    if (!old) {
        if (pathType(us)) failDos(S(MSG_ERR_READ), us);
        old = "";
    }
    /* replace this application's block, or append a new one */
    for (p = old; (p = strstr(p, begin)) && p != old && p[-1] != '\n'; p++);
    if (p && (q = strstr(p, end))) q += strlen(end);
    else if (p && (q = strstr(p, tfmt("\n;END %s", app)))) q += strlen(q);      /* no final newline */
    else { p = old + n; q = p; }
    {
        const char *nl = p > old && p[-1] != '\n' ? "\n" : "";
        if (!replaceFile(us, old, p - old, tfmt("%s%s%s%s", nl, begin, cmds, end), q)) failDos(S(MSG_ERR_WRITE), us);
    }
    SetProtection((STRPTR)us, FIBF_SCRIPT | FIBF_EXECUTE);

    if (!runsUserStartup(ss, 0) && (old = tmpRead(ss, &n))) {
        static const char add[] = "\nIf Exists S:User-Startup\n  Execute S:User-Startup\nEndIf\n";
        /* before Workbench is loaded, if the script does that */
        const char *at = old + n, *l;
        for (l = old; *l; l++) {
            const char *e = l, *w;
            while (*e && *e != '\n') e++;
            for (w = l; *w == ' ' || *w == '\t'; w++);
            if (!Strnicmp((STRPTR)w, "C:", 2)) w += 2;
            if (!Strnicmp((STRPTR)w, "LoadWB", 6) || !Strnicmp((STRPTR)w, "EndCLI", 6)) { at = l; break; }
            if (!*(l = e)) break;
        }
        if (!replaceFile(ss, old, at - old, add, at)) failDos(S(MSG_ERR_WRITE), ss);
        SetProtection((STRPTR)ss, FIBF_SCRIPT | FIBF_EXECUTE);
        logf_(S(MSG_LOG_STARTUP), ss, "User-Startup");
    }
    return nil();
}

/* ---- icons --------------------------------------------------------------------- */

static char *iconName(Args *a)
{
    const char *d = paramStr(a, P_DEST);
    char *n;
    LONG l;
    if (!d) fail(E_ARGS, S(MSG_ERR_MISSING), a->name, "dest");
    n = tmpStr(d);
    l = strlen(n);
    if (l > 5 && !stricmpLatin(n + l - 5, ".info") && pathType(n) == 1) n[l - 5] = 0;
    return n;
}

static BOOL ttMatch(const char *entry, const char *name)
{
    LONG n = strlen(name);
    return !Strnicmp((STRPTR)entry, (STRPTR)name, n) && (!entry[n] || entry[n] == '=');
}

static Value fnTooltype(Args *a, int id)
{
    char *name = iconName(a);
    struct DiskObject *d;
    STRPTR *types = NULL, *oldTypes;
    char *oldTool;
    Param *p;
    int n = 0, extra = 1, i;
    LONG io = 0;
    BOOL ok;

    if (!confirmed(a, tfmt(S(MSG_ICON_CONFIRM), name))) return nil();
    logf_(S(MSG_LOG_ICON), name);
    if (pretending(a)) return nil();
    for (p = a->params; p; p = p->next) if (p->id == P_SETTOOLTYPE) extra++;

    /* like the original, quietly skip files without an icon */
    if (!(d = GetDiskObject(name))) { logf_(S(MSG_ERR_ICON), name); return nil(); }
    oldTypes = d->do_ToolTypes;
    oldTool = d->do_DefaultTool;
    if (oldTypes) while (oldTypes[n]) n++;
    if (!(types = malloc((n + extra) * sizeof(STRPTR)))) { FreeDiskObject(d); fail(E_MEM, "%s", S(MSG_NOMEM)); }
    for (i = 0; i < n; i++) types[i] = oldTypes[i];
    types[n] = NULL;
    for (p = a->params; p; p = p->next) switch (p->id) {
    case P_SETTOOLTYPE: {
        char *t, *c;
        const char *v;
        if (!p->n) break;
        t = tmpStr(toStr(p->v[0]));
        for (c = t; *c; c++) *c = ToUpper(*c);
        for (i = 0; i < n && !ttMatch(types[i], t); i++);
        if (p->n < 2) {                         /* remove */
            if (i < n) { for (; i < n; i++) types[i] = types[i + 1]; n--; }
            break;
        }
        v = toStr(p->v[1]);
        if (i == n) types[++n] = NULL;
        types[i] = *v ? tfmt("%s=%s", t, v) : t;
        break;
    }
    case P_SETDEFAULTTOOL: d->do_DefaultTool = (char *)joinArgs(p->v, p->n, ""); break;
    case P_SETSTACK: if (p->n) d->do_StackSize = toNum(p->v[0]); break;
    case P_NOPOSITION: d->do_CurrentX = d->do_CurrentY = NO_ICON_POSITION; break;
    case P_SETPOSITION:
        if (p->n > 1) {
            LONG x = toNum(p->v[0]), y = toNum(p->v[1]);
            d->do_CurrentX = x == -1 ? NO_ICON_POSITION : x;
            d->do_CurrentY = y == -1 ? NO_ICON_POSITION : y;
        }
        break;
    }
    d->do_ToolTypes = types;
    if (!(ok = PutDiskObject(name, d))) io = IoErr();
    d->do_ToolTypes = oldTypes;
    d->do_DefaultTool = oldTool;
    FreeDiskObject(d);
    free(types);
    if (!ok) { SetIoErr(io); failDos(S(MSG_ERR_WRITE), tfmt("%s.info", name)); }
    return nil();
}

static Value fnIconinfo(Args *a, int id)
{
    char *name = iconName(a);
    struct DiskObject *d = GetDiskObject(name);
    Param *p;
    if (!d) return num(0);                      /* variables stay as they were */
#define SETS(i, val) if (p->n > (i)) setSymStr(intern(toStr(p->v[i])), (val))
#define SETN(i, val) if (p->n > (i)) setSymNum(intern(toStr(p->v[i])), (val))
    for (p = a->params; p; p = p->next) switch (p->id) {
    case P_GETTOOLTYPE:
        if (p->n > 1) {
            const char *v = (char *)FindToolType((CONST_STRPTR *)d->do_ToolTypes, (STRPTR)toStr(p->v[0]));
            Symbol *s = intern(toStr(p->v[1]));
            if (v) setSymStr(s, v); else setSym(s, nil());
        }
        break;
    case P_GETDEFAULTTOOL: SETS(0, d->do_DefaultTool ? (char *)d->do_DefaultTool : ""); break;
    case P_GETSTACK: SETN(0, d->do_StackSize); break;
    case P_GETPOSITION:
        SETN(0, d->do_CurrentX == NO_ICON_POSITION ? -1 : d->do_CurrentX);
        SETN(1, d->do_CurrentY == NO_ICON_POSITION ? -1 : d->do_CurrentY);
        break;
    }
    FreeDiskObject(d);
    return num(1);
}

/* ---- textfile --------------------------------------------------------------------- */

static Value fnTextfile(Args *a, int id)
{
    const char *dest = paramStr(a, P_DEST);
    Param *p;
    BPTR f;
    LONG io = 0;
    if (!dest) fail(E_ARGS, S(MSG_ERR_MISSING), a->name, "dest");
    if (!confirmed(a, tfmt(S(MSG_TEXT_CONFIRM), dest))) return nil();
    logf_(S(MSG_LOG_TEXT), dest);
    if (pretending(a)) return nil();
    if (!(f = Open((STRPTR)dest, MODE_NEWFILE))) failDos(S(MSG_ERR_OPEN), dest);
    for (p = a->params; p && !io; p = p->next) {
        LONG n = 0, i;
        if (p->id == P_APPEND) {
            for (i = 0; i < p->n && !io; i++) {
                const char *t = toStr(p->v[i]);
                n = strlen(t);
                if (Write(f, (APTR)t, n) != n) io = IoErr();
            }
        } else if (p->id == P_INCLUDE) {
            for (i = 0; i < p->n && !io; i++) {
                char *t = readFile(toStr(p->v[i]), &n);
                if (!t) continue;               /* documented: missing files are ignored */
                if (Write(f, t, n) != n) io = IoErr();
                FreeVec(t);
            }
        }
    }
    if (!Close(f) && !io) io = IoErr();
    if (io) { SetIoErr(io); failDos(S(MSG_ERR_WRITE), dest); }
    return nil();
}

/* ---- running things ------------------------------------------------------------------ */

enum { RUN_PROGRAM, RUN_SCRIPT, RUN_REXX };

static Value fnRun(Args *a, int id)
{
    const char *cmd = joinArgs(a->v, a->n, " "), *dir = toStr(G.sExecDir->v);
    BPTR in, out, old = 0, l = 0;
    LONG rc, io;

    if (!confirmed(a, tfmt(S(MSG_RUN_CONFIRM), cmd))) return num(0);
    logf_(S(MSG_LOG_RUN), cmd);
    if (pretending(a)) return num(0);
    if (id == RUN_SCRIPT) cmd = tfmt("C:Execute %s", cmd);
    else if (id == RUN_REXX) {
        BOOL active;
        Forbid();
        active = FindPort("REXX") != NULL;
        Permit();
        if (!active) fail(E_ARGS, "%s", S(MSG_ERR_REXX));
        cmd = tfmt(pathType("SYS:Rexxc/RX") == 1 ? "SYS:Rexxc/RX %s" : "RX %s", cmd);
    }
    in = Open("NIL:", MODE_OLDFILE);
    out = Open("NIL:", MODE_NEWFILE);
    if (in && out) {
        if (*dir && (l = Lock((STRPTR)dir, SHARED_LOCK))) old = CurrentDir(l);
        SetIoErr(0);
        rc = SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, SYS_UserShell, TRUE, TAG_DONE);
        io = IoErr();
        if (l) UnLock(CurrentDir(old));
    } else { rc = -1; io = IoErr(); }
    if (in) Close(in);
    if (out) Close(out);
    setSymNum(G.sIoErr, rc ? io : 0);
    logf_(S(MSG_LOG_RESULT), rc);
    return num(rc);
}

static Value fnMakeassign(Args *a, int id)
{
    char *name = tmpStr(argStr(a, 0));
    LONG n = strlen(name);
    const char *path = argStr(a, 1);
    BPTR l = 0;
    if (n && name[n - 1] == ':') name[n - 1] = 0;
    logf_(S(MSG_LOG_ASSIGN), name, path);
    if (pretending(a)) return nil();
    if (a->n > 1 && !(l = Lock((STRPTR)path, SHARED_LOCK))) failDos(S(MSG_ERR_ASSIGN), name);
    if (!AssignLock(name, l)) {
        LONG io = IoErr();
        if (l) UnLock(l);
        else return nil();                      /* removing what was not there */
        SetIoErr(io);
        failDos(S(MSG_ERR_ASSIGN), name);
    }
    return nil();
}

/* ---- Workbench (V44 and up; ignored on older systems) ---------------------------------- */

enum { WB_OPEN, WB_SHOW, WB_CLOSE };

static Value fnWorkbench(Args *a, int id)
{
    STRPTR name = (STRPTR)argStr(a, 0);
    LONG r = 0;
    if (pretending(a)) return num(1);
    if (!WorkbenchBase && !(WorkbenchBase = OpenLibrary("workbench.library", 44))) return num(0);
    switch (id) {
    case WB_OPEN: {
        struct TagItem t[17];
        BPTR locks[8], l;
        int i, n = 0, k = 0;
        for (i = 1; i < a->n && k < 8; i++) {
            const char *f = argStr(a, i);
            const char *dir = tmpStrN(f, (char *)PathPart((STRPTR)f) - f);
            if (!(l = Lock((STRPTR)dir, SHARED_LOCK))) continue;
            locks[k++] = l;
            t[n].ti_Tag = WBOPENA_ArgLock; t[n++].ti_Data = l;
            t[n].ti_Tag = WBOPENA_ArgName; t[n++].ti_Data = (ULONG)FilePart((STRPTR)f);
        }
        t[n].ti_Tag = TAG_DONE;
        r = OpenWorkbenchObjectA(name, t);
        while (k) UnLock(locks[--k]);
        break;
    }
    case WB_SHOW: r = MakeWorkbenchObjectVisibleA(name, NULL); break;
    case WB_CLOSE: r = CloseWorkbenchObjectA(name, NULL); break;
    }
    return num(r != 0);
}

/* ---- messages and termination -------------------------------------------------------------- */

static Value fnMessage(Args *a, int id)
{
    Page p;
    const char *t = joinArgs(a->v, a->n, "");
    logf_(S(MSG_LOG_MESSAGE), t);
    if (userLevel() == NOVICE && !param(a, P_ALL)) return nil();
    memset(&p, 0, sizeof(p));
    p.kind = PG_TEXT;
    p.text = t;
    p.help = paramStr(a, P_HELP);
    p.canAbort = TRUE;
    p.back = param(a, P_BACK) != NULL;
    if (guiPage(&p) == R_BACK) evalSeq(param(a, P_BACK)->kids);
    return nil();
}

static Value fnWorking(Args *a, int id)
{
    guiWorking(joinArgs(a->v, a->n, ""));
    guiPoll();
    return nil();
}

static Value fnComplete(Args *a, int id)
{
    LONG n = argNum(a, 0);
    G.percent = n < 0 ? 0 : n > 100 ? 100 : n;
    guiTitle();
    return nil();
}

static Value fnTranscript(Args *a, int id)
{
    logf_("%s", joinArgs(a->v, a->n, ""));
    return nil();
}

static Value fnWelcome(Args *a, int id)
{
    if (!G.welcomed) doWelcome(joinArgs(a->v, a->n, ""));
    return nil();
}

static Value fnExit(Args *a, int reboot)
{
    if (reboot && pretending(a)) return nil();
    free(G.exitText);
    G.exitText = a->n && !reboot ? xstrdup(joinArgs(a->v, a->n, "")) : NULL;
    G.quiet = reboot || param(a, P_QUIET) != NULL;
    G.reboot = reboot;
    G.err = E_EXIT;
    rethrow();
}

static Value fnAbort(Args *a, int id) { fail(E_ABORTSTMT, "%s", joinArgs(a->v, a->n, "")); }

/* V44 multimedia statements: accepted and ignored, as OS 3.2 does. */
static Value fnIgnore(Args *a, int id) { return num(0); }

const Builtin sysFuncs[] = {
    { "startup", fnStartup, 0, 0, 1 }, { "tooltype", fnTooltype }, { "iconinfo", fnIconinfo },
    { "textfile", fnTextfile }, { "run", fnRun, 0, RUN_PROGRAM, 1 }, { "execute", fnRun, 0, RUN_SCRIPT, 1 },
    { "rexx", fnRun, 0, RUN_REXX, 1 }, { "makeassign", fnMakeassign, 0, 0, 1 },
    { "openwbobject", fnWorkbench, 0, WB_OPEN, 1 }, { "showwbobject", fnWorkbench, 0, WB_SHOW, 1 },
    { "closewbobject", fnWorkbench, 0, WB_CLOSE, 1 }, { "message", fnMessage }, { "working", fnWorking },
    { "complete", fnComplete, 0, 0, 1 }, { "transcript", fnTranscript }, { "welcome", fnWelcome },
    { "exit", fnExit, 0, 0 }, { "reboot", fnExit, 0, 1 }, { "abort", fnAbort },
    { "effect", fnIgnore }, { "showmedia", fnIgnore }, { "setmedia", fnIgnore }, { "closemedia", fnIgnore },
    { 0 }
};
