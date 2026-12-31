/* Startup, tool types, script execution and the opening and closing pages.
 * SPDX-License-Identifier: MIT */
#include "installer.h"

struct Globals G;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase, *IconBase;
struct Library *UtilityBase;
struct LocaleBase *LocaleBase;
extern struct Library *WorkbenchBase;

const char versionTag[] = "$VER: Installer " VERSTR " (" VERDATE ") OpenInstaller";

#define STACKSIZE 65536
#define STACKSPARE 16384                /* left for the pages and the OS */
#define TEMPLATE "SCRIPT,APPNAME,MINUSER,DEFUSER,LOGFILE,LANGUAGE,NOPRETEND/S,NOLOG/S,NOPRINT/S"
enum { A_SCRIPT, A_APP, A_MIN, A_DEF, A_LOG, A_LANG, A_NOPRETEND, A_NOLOG, A_NOPRINT, A_COUNT };

static char language[64];
static char appName[128];
static char iconPath[PATHLEN];

static int levelOf(const char *s, int other)
{
    if (!s) return other;
    if (!stricmpLatin(s, "NOVICE")) return NOVICE;
    if (!stricmpLatin(s, "AVERAGE") || !stricmpLatin(s, "INTERMEDIATE")) return AVERAGE;
    if (!stricmpLatin(s, "EXPERT")) return EXPERT;
    return other;
}

static void copyTo(char *d, const char *s, LONG size)
{
    strncpy(d, s, size - 1);
    d[size - 1] = 0;
}

static void fullPath(BPTR dir, const char *name, char *out)
{
    if (!NameFromLock(dir, out, PATHLEN)) *out = 0;
    AddPart(out, (STRPTR)name, PATHLEN);
}

/* ---- opening pages ------------------------------------------------------------- */

void doWelcome(const char *text)
{
    static const char *const modeNames[] = { "novice", "average", "expert" };
    Page p;
    const char *l[3], *l2[3];
    int log = G.noLog ? LOG_NONE : LOG_FILE;

    G.welcomed = TRUE;
    memset(&p, 0, sizeof(p));
    p.kind = PG_CHOICE;
    p.title = S(MSG_MODE);
    p.text = tfmt(S(MSG_WELCOME), toStr(G.sApp->v));
    p.help = *text ? tfmt("%s\n\n%s", text, S(MSG_HELP_MODE)) : S(MSG_HELP_MODE);
    p.canAbort = p.about = TRUE;
    l[0] = S(MSG_NOVICE); l[1] = S(MSG_AVERAGE); l[2] = S(MSG_EXPERT);
    p.labels = l;
    p.nlabels = 3;
    p.disabled = (1UL << G.minUser) - 1;
    p.mask = G.defUser;
    guiPage(&p);
    setSymNum(G.sLevel, p.mask);

    if (p.mask != NOVICE) {
        memset(&p, 0, sizeof(p));
        p.kind = PG_CHOICE;
        p.title = S(MSG_OPTIONS);
        p.title2 = S(MSG_LOGTO);
        p.help = S(MSG_HELP_OPTIONS);
        p.canAbort = TRUE;
        l[0] = S(MSG_REAL); l[1] = S(MSG_PRETEND);
        p.labels = l;
        p.nlabels = 2;
        p.disabled = G.noPretend ? 2 : 0;
        p.mask = toNum(G.sPretend->v) != 0;
        l2[0] = S(MSG_LOG_NONE); l2[1] = S(MSG_LOG_FILE); l2[2] = S(MSG_LOG_PRINTER);
        p.labels2 = l2;
        p.nlabels2 = 3;
        p.disabled2 = G.noPrint ? 4 : 0;
        guiPage(&p);
        setSymNum(G.sPretend, p.mask);
        log = p.mask2;
    }
    logOpen(log);
    logf_(S(MSG_LOG_START), toStr(G.sApp->v), modeNames[userLevel()]);
}

/* ---- where to install ------------------------------------------------------------- */

static const char *defaultDest(void)
{
    static char best[64];
    struct { char name[40]; } v[32];
    int n = 0, i;
    ULONG most = 0;
    struct DosList *d;
    struct InfoData *in;

    if (volumeMounted("WORK", LDF_VOLUMES)) return "Work:";
    strcpy(best, "SYS:");
    d = LockDosList(LDF_VOLUMES | LDF_READ);
    while (n < 32 && (d = NextDosEntry(d, LDF_VOLUMES))) {
        UBYTE *b = BADDR(d->dol_Name);
        if (!d->dol_Task || b[0] > 36) continue;
        memcpy(v[n].name, b + 1, b[0]);
        strcpy(v[n].name + b[0], ":");
        if (stricmpLatin(v[n].name, "Ram Disk:")) n++;
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    if (!(in = AllocDosObject(DOS_FIB, NULL))) return best;
    for (i = 0; i < n; i++) {
        BPTR l = Lock(v[i].name, SHARED_LOCK);
        if (!l) continue;
        if (Info(l, in) && in->id_DiskState == ID_VALIDATED) {
            /* kilobytes, to stay clear of 32 bit overflow */
            ULONG kb = in->id_BytesPerBlock >= 1024 ? in->id_NumBlocks * (in->id_BytesPerBlock >> 10) : in->id_NumBlocks >> 1;
            if (kb > most) { most = kb; strcpy(best, v[i].name); }
        }
        UnLock(l);
    }
    FreeDosObject(DOS_FIB, in);
    return best;
}

/* ---- running the script -------------------------------------------------------------- */

static int lastErr;

static void showError(void)
{
    const char *msg = G.errMsg, *special = toStr(G.sSpecial->v);
    LONG io = toNum(G.sIoErr->v);
    char fault[100];
    if (lastErr == E_DOS && io && Fault(io, "", fault, sizeof(fault))) {
        char *f = fault;
        while (*f == ':' || *f == ' ') f++;
        msg = tfmt("%s:\n%s", msg, f);
    }
    if (*special) msg = tfmt("%s\n\n(%s)", special, msg);
    logf_(S(MSG_LOG_ERROR), msg, G.errLine);
    guiMessage(S(MSG_ERR_TITLE), tfmt(S(MSG_ERR_LINE), msg, G.errLine), S(MSG_PROCEED), NULL);
}

static void finalPage(const char *log)
{
    const char *t = "", *dest = toStr(G.sDest->v);
    if (G.exitText && *G.exitText) t = G.exitText;
    if (!G.quiet) {
        t = tfmt("%s%s%s", t, *t ? "\n\n" : "", S(toNum(G.sPretend->v) ? MSG_DONE_PRETEND : MSG_DONE));
        if (*dest && !toNum(G.sPretend->v))
            t = tfmt("%s\n\n%s", t, tfmt(S(MSG_DONE_DEST), toStr(G.sApp->v), dest));
        if (log) t = tfmt("%s\n\n%s", t, tfmt(S(MSG_DONE_LOG), log));
    }
    if (*t) guiMessage(NULL, t, S(MSG_PROCEED), NULL);
}

/* Run fn under an error handler; returns the error, 0 if none.  G.err alone
 * would not do: it keeps errors that the script has trapped. */
static int protect(void (*fn)(void))
{
    Frame f;
    int e;
    f.prev = G.frame;
    f.tmpMark = tmpMark();
    f.depth = G.depth;
    e = setjmp(f.jb);
    if (!e) {
        G.frame = &f;
        fn();
    } else e = G.err;
    G.frame = f.prev;
    G.depth = f.depth;
    tmpFree(f.tmpMark, NULL);
    return e;
}

/* Show an error page, or a plain requester if there is no memory for it. */
static void report(void (*page)(void))
{
    if (protect(page) == E_MEM) { guiClose(); fatalRequest(G.errMsg); }
}

static char *text;                      /* of the script, while it is parsed */

static void setup(void)
{
    LONG len;
    initSymbols();
    setSymStr(G.sApp, *appName ? appName : (char *)FilePart(G.scriptName));
    setSymStr(G.sIcon, iconPath);
    setSymStr(G.sLang, language);
    setSymNum(G.sLevel, G.defUser);
    setSymStr(G.sDest, defaultDest());
    if (!(text = readFile(G.scriptName, &len))) { G.line = 0; fail(E_DOS, S(MSG_ERR_NOSCRIPT), G.scriptName); }
    G.program = parseScript(text, len);
}

static void execute(void)
{
    if (!guiOpen()) fail(E_MEM, "%s", S(MSG_ERR_WINDOW));
    guiWorking(NULL);
    if (!G.hasWelcome) doWelcome("");
    evalSeq(G.program->u.kids);
}

static void cleanup(void) { evalSeq(G.onerror); }

static void startupError(void)
{
    const char *t = G.line ? tfmt(S(MSG_ERR_SYNTAX), G.errMsg, G.line) : G.errMsg;
    if (G.fromCLI) { PutStr((STRPTR)t); PutStr("\n"); }
    guiMessage(S(MSG_ERR_TITLE), t, S(MSG_PROCEED), NULL);
}

static void finish(void)
{
    const char *log;
    logf_(S(MSG_LOG_END));
    log = logClose();
    if (!G.reboot) finalPage(log);
}

static void abortPage(void)
{
    guiMessage(S(MSG_ABORTED_TITLE), G.errMsg, S(MSG_PROCEED), NULL);
}

static int rc;
static struct StackSwapStruct sss;
static UBYTE *stack;

static void realMain(void)
{
    int e;
    G.stackLow = stack + STACKSPARE;
    G.percent = -1;
    rc = 0;
    e = protect(setup);
    FreeVec(text);
    text = NULL;
    if (e) { report(startupError); rc = 20; }
    else {
        e = protect(execute);
        if (e == E_NONE || e == E_EXIT) protect(finish);
        else {
            rc = e == E_ABORT || e == E_ABORTSTMT ? 10 : 20;
            setSymStr(G.sErrMsg, G.errMsg);
            if (e == E_ABORTSTMT) { if (*G.errMsg) protect(abortPage); }
            else if (e != E_ABORT) { lastErr = e; report(showError); }
            if (G.onerror) protect(cleanup);
        }
    }
    logClose();
    guiClose();
    if (G.reboot) { Delay(150); ColdReboot(); }
}

/* ---- program entry ---------------------------------------------------------------------- */

/* void onStack(struct StackSwapStruct *sss, void (*fn)(void)) */
void onStack(struct StackSwapStruct *sss, void (*fn)(void));
__asm__(
"   .text\n   .even\n   .globl _onStack\n_onStack:\n"
"   movem.l d2/a2/a3/a6,-(sp)\n"
"   move.l  20(sp),a2\n"
"   move.l  24(sp),a3\n"
"   move.l  4.w,a6\n"
"   move.l  a2,a0\n"
"   jsr     -732(a6)\n"         /* StackSwap() */
"   jsr     (a3)\n"
"   move.l  4.w,a6\n"
"   move.l  a2,a0\n"
"   jsr     -732(a6)\n"
"   movem.l (sp)+,d2/a2/a3/a6\n"
"   rts\n");

static char *toolType(struct DiskObject *d, const char *name)
{
    return d ? (char *)FindToolType((CONST_STRPTR *)d->do_ToolTypes, (STRPTR)name) : NULL;
}

static BOOL isFalse(const char *s) { return s && (!stricmpLatin(s, "FALSE") || !stricmpLatin(s, "NO") || !stricmpLatin(s, "OFF")); }

static void fromWorkbench(struct WBStartup *wb)
{
    struct WBArg *w = &wb->sm_ArgList[wb->sm_NumArgs > 1 ? 1 : 0];
    struct DiskObject *d;
    char *s;
    if (w->wa_Lock) CurrentDir(w->wa_Lock);
    fullPath(w->wa_Lock, (char *)w->wa_Name, iconPath);
    d = GetDiskObject(w->wa_Name);
    if ((s = toolType(d, "SCRIPT"))) copyTo(G.scriptName, s, PATHLEN);
    else if (wb->sm_NumArgs > 1) copyTo(G.scriptName, (char *)w->wa_Name, PATHLEN);
    if ((s = toolType(d, "APPNAME"))) copyTo(appName, s, sizeof(appName));
    G.minUser = levelOf(toolType(d, "MINUSER"), NOVICE);
    G.defUser = levelOf(toolType(d, "DEFUSER"), G.minUser);
    if ((s = toolType(d, "LOGFILE")) && *s) copyTo(G.logName, s, PATHLEN);
    if ((s = toolType(d, "LANGUAGE")) && *s) copyTo(language, s, sizeof(language));
    G.noPretend = isFalse(toolType(d, "PRETEND"));
    G.noPrint = isFalse(toolType(d, "NOPRINT"));    /* sic: NOPRINT=FALSE disables it */
    G.noLog = isFalse(toolType(d, "LOG"));
    if (d) FreeDiskObject(d);
}

static BOOL fromShell(void)
{
    LONG a[A_COUNT] = { 0 };
    struct RDArgs *rd = ReadArgs(TEMPLATE, a, NULL);
    BPTR l;
    if (!rd) { PrintFault(IoErr(), "Installer"); return FALSE; }
    if (a[A_SCRIPT]) copyTo(G.scriptName, (char *)a[A_SCRIPT], PATHLEN);
    if (a[A_APP]) copyTo(appName, (char *)a[A_APP], sizeof(appName));
    G.minUser = levelOf((char *)a[A_MIN], NOVICE);
    G.defUser = levelOf((char *)a[A_DEF], G.minUser);
    if (a[A_LOG]) copyTo(G.logName, (char *)a[A_LOG], PATHLEN);
    if (a[A_LANG]) copyTo(language, (char *)a[A_LANG], sizeof(language));
    G.noPretend = a[A_NOPRETEND] != 0;
    G.noLog = a[A_NOLOG] != 0;
    G.noPrint = a[A_NOPRINT] != 0;
    FreeArgs(rd);
    if ((l = Lock(G.scriptName, SHARED_LOCK))) {
        if (!NameFromLock(l, iconPath, PATHLEN)) *iconPath = 0;
        UnLock(l);
    }
    return TRUE;
}

int main(int argc, char **argv)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldWindow = me->pr_WindowPtr;
    BPTR oldDir = CurrentDir(0);
    BOOL forced;
    int ret = 20;

    CurrentDir(oldDir);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    GadToolsBase = OpenLibrary("gadtools.library", 39);
    IconBase = OpenLibrary("icon.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    LocaleBase = (struct LocaleBase *)OpenLibrary("locale.library", 38);
    if (!IntuitionBase || !GfxBase || !GadToolsBase || !IconBase || !UtilityBase) goto out;

    strcpy(G.logName, "install_log_file");
    if (argc) {
        G.fromCLI = TRUE;
        if (!fromShell()) goto out;
    } else fromWorkbench((struct WBStartup *)argv);
    if (G.defUser < G.minUser) G.defUser = G.minUser;

    forced = *language != 0;
    if (!forced) {
        struct Locale *loc = LocaleBase ? OpenLocale(NULL) : NULL;
        char *s, *e;
        strcpy(language, "english");
        if (loc) {
            if (loc->loc_PrefLanguages[0]) copyTo(language, (char *)loc->loc_PrefLanguages[0], sizeof(language));
            CloseLocale(loc);
        }
        /* "deutsch.language" on some locale.library versions */
        s = language;
        if ((e = strstr(s, ".language"))) *e = 0;
    }
    me->pr_WindowPtr = (APTR)-1;                /* no requester if LOCALE: is missing */
    openCatalog(forced ? language : NULL);
    me->pr_WindowPtr = oldWindow;

    if (!*G.scriptName) {
        if (G.fromCLI) { PutStr((STRPTR)S(MSG_ERR_USAGE)); PutStr("\n"); }
        else fatalRequest(S(MSG_ERR_USAGE));
    } else {
        if ((stack = AllocMem(STACKSIZE, MEMF_ANY))) {
            sss.stk_Lower = stack;
            sss.stk_Upper = (ULONG)stack + STACKSIZE;
            sss.stk_Pointer = stack + STACKSIZE;
            onStack(&sss, realMain);
            FreeMem(stack, STACKSIZE);
            ret = rc;
        } else fatalRequest(S(MSG_NOMEM));
    }
out:
    closeCatalog();
    CurrentDir(oldDir);
    me->pr_WindowPtr = oldWindow;
    if (WorkbenchBase) CloseLibrary(WorkbenchBase);
    if (LocaleBase) CloseLibrary((struct Library *)LocaleBase);
    if (UtilityBase) CloseLibrary(UtilityBase);
    if (IconBase) CloseLibrary(IconBase);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return ret;
}
