/* Questions to the user: askdir, askfile, askstring, asknumber, askchoice,
 * askoptions, askbool, askdisk.  SPDX-License-Identifier: MIT */
#include "installer.h"

static void initPage(Page *p, Args *a, int kind, int defHelp)
{
    memset(p, 0, sizeof(*p));
    p->kind = kind;
    p->text = paramStr(a, P_PROMPT);
    p->help = paramStr(a, P_HELP);
    if (!p->help || !*p->help) p->help = S(defHelp);
    p->ok = S(MSG_PROCEED);
    p->canAbort = TRUE;
    p->back = param(a, P_BACK) != NULL;
}

/* Show the page; TRUE when (back) was chosen and has been run. */
static BOOL ask(Page *p, Args *a, int *result)
{
    int r = guiPage(p);
    if (result) *result = r;
    if (r != R_BACK) return FALSE;
    evalSeq(param(a, P_BACK)->kids);
    return TRUE;
}

static LONG defNum(Args *a, LONG other)
{
    Param *p = param(a, P_DEFAULT);
    return p && p->n ? toNum(p->v[0]) : other;
}

static const char **choices(Args *a, int *n)
{
    Param *p = param(a, P_CHOICES);
    const char **l;
    int i;
    if (!p || !p->n) fail(E_ARGS, S(MSG_ERR_MISSING), a->name, "choices");
    *n = p->n > 32 ? 32 : p->n;
    l = tmpAlloc((*n + 1) * sizeof(char *));
    for (i = 0; i < *n; i++) l[i] = toStr(p->v[i]);
    return l;
}

static Value fnChoice(Args *a, int options)
{
    Page p;
    int n;
    const char **l = choices(a, &n);
    initPage(&p, a, options ? PG_OPTIONS : PG_CHOICE, options ? MSG_HELP_ASKOPTIONS : MSG_HELP_ASKCHOICE);
    p.labels = l;
    p.nlabels = n;
    p.mask = defNum(a, options ? -1 : 0);
    if (userLevel() != NOVICE && ask(&p, a, NULL)) return num(0);
    if (options && userLevel() != NOVICE && n < 32) p.mask &= (1UL << n) - 1;
    logf_(S(MSG_LOG_ASKNUM), p.text ? p.text : "", p.mask);
    return num(p.mask);
}

static Value fnBool(Args *a, int id)
{
    Page p;
    int r = defNum(a, 0) ? R_OK : R_NO;
    Param *c = param(a, P_CHOICES);
    initPage(&p, a, PG_BOOL, MSG_HELP_ASKBOOL);
    p.ok = c && c->n > 0 ? toStr(c->v[0]) : S(MSG_YES);
    p.no = c && c->n > 1 ? toStr(c->v[1]) : S(MSG_NO);
    if (userLevel() != NOVICE && ask(&p, a, &r)) return num(0);
    logf_(S(MSG_LOG_ASKSTR), p.text ? p.text : "", r == R_OK ? p.ok : p.no);
    return num(r == R_OK);
}

static Value fnString(Args *a, int id)
{
    Page p;
    const char *d = paramStr(a, P_DEFAULT);
    initPage(&p, a, PG_STRING, MSG_HELP_ASKSTRING);
    if (!d) d = "";
    if (userLevel() == NOVICE) return str(d);
    strncpy(p.buf, d, 255);
    if (ask(&p, a, NULL)) return str("");
    logf_(S(MSG_LOG_ASKSTR), p.text ? p.text : "", p.buf);
    return str(tmpStr(p.buf));
}

static Value fnNumber(Args *a, int id)
{
    Page p;
    Param *r = param(a, P_RANGE);
    initPage(&p, a, PG_NUMBER, MSG_HELP_ASKNUMBER);
    p.number = defNum(a, 0);
    p.max = 0x7fffffff;
    if (r && r->n > 1) {
        p.min = toNum(r->v[0]);
        p.max = toNum(r->v[1]);
        if (p.min > p.max) { LONG t = p.min; p.min = p.max; p.max = t; }
        p.ranged = TRUE;
    } else if (p.number < 0) p.min = p.number;
    if (p.number < p.min) p.number = p.min;
    if (p.number > p.max) p.number = p.max;
    if (userLevel() != NOVICE && ask(&p, a, NULL)) return num(0);
    logf_(S(MSG_LOG_ASKNUM), p.text ? p.text : "", p.number);
    return num(p.number);
}

/* "Make New Drawer" button: path is the proposal and receives the result. */
void askNewDrawer(char *path)
{
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PG_STRING;
    p.title = S(MSG_MAKEDRAWER);
    p.text = S(MSG_MAKEDRAWER_TEXT);
    p.no = S(MSG_CANCEL);
    strcpy(p.buf, path);
    {
        LONG n = strlen(p.buf);
        if (n && n < 250 && p.buf[n - 1] != ':' && p.buf[n - 1] != '/') strcpy(p.buf + n, "/");
    }
    while (guiPage(&p) == R_OK) {
        if (!*p.buf) continue;
        /* in pretend mode only the name is taken over */
        if (toNum(G.sPretend->v) || makePath(p.buf, TRUE)) {
            LONG n = strlen(p.buf);
            if (n && p.buf[n - 1] == '/') p.buf[n - 1] = 0;
            strcpy(path, p.buf);
            return;
        }
        guiMessage(NULL, tfmt(S(MSG_CANTMAKE), p.buf), S(MSG_CONTINUE), NULL);
    }
}

static Value fnPath(Args *a, int kind)
{
    Page p;
    const char *d = paramStr(a, P_DEFAULT);
    BOOL newpath = param(a, P_NEWPATH) != NULL;
    initPage(&p, a, kind, kind == PG_DIR ? MSG_HELP_ASKDIR : MSG_HELP_ASKFILE);
    if (!d) d = kind == PG_DIR ? toStr(G.sDest->v) : "";
    if (userLevel() == NOVICE) return str(d);
    strncpy(p.buf, d, 255);
    if (!newpath && *p.buf && !pathType(p.buf)) {
        /* start at the nearest drawer that exists */
        while (*p.buf && pathType(p.buf) != 2) {
            char *q = (char *)PathPart(p.buf);
            if (!*q) *p.buf = 0;                /* not even the volume exists */
            else *q = 0;
        }
    }
    if (!*p.buf) p.showDrives = TRUE;
    if (param(a, P_DISK)) p.showDrives = TRUE;
    for (;;) {
        LONG t;
        if (ask(&p, a, NULL)) return str("");
        t = pathType(p.buf);
        if (kind == PG_FILE) {
            if (t == 1 || (!t && newpath)) break;
            guiMessage(NULL, tfmt(S(MSG_NOTAFILE), p.buf), S(MSG_CONTINUE), NULL);
            continue;
        }
        if (t == 2 || (!t && newpath)) break;
        if (t == 1) { guiMessage(NULL, tfmt(S(MSG_NOTADRAWER), p.buf), S(MSG_CONTINUE), NULL); continue; }
        if (guiMessage(NULL, tfmt(S(MSG_CREATE_CONFIRM), p.buf), S(MSG_YES), S(MSG_NO)) != R_OK) continue;
        if (toNum(G.sPretend->v) || makePath(p.buf, TRUE)) break;
        guiMessage(NULL, tfmt(S(MSG_CANTMAKE), p.buf), S(MSG_CONTINUE), NULL);
    }
    logf_(S(MSG_LOG_ASKSTR), p.text ? p.text : "", p.buf);
    return str(tmpStr(p.buf));
}

static Value fnDisk(Args *a, int id)
{
    Page p;
    const char *dest = paramStr(a, P_DEST), *newname = paramStr(a, P_NEWNAME), *path;
    ULONG flags = LDF_VOLUMES | (param(a, P_ASSIGNS) ? LDF_ASSIGNS : 0);
    BPTR l;
    if (!dest || !*dest) fail(E_ARGS, S(MSG_ERR_MISSING), a->name, "dest");
    initPage(&p, a, PG_TEXT, MSG_HELP_ASKDISK);
    if (!p.text) p.text = tfmt(S(MSG_INSERT), dest);
    p.waitDisk = TRUE;
    while (!volumeMounted(dest, flags)) if (ask(&p, a, NULL)) return num(0);
    if (newname && *newname) {
        path = tfmt("%s:", dest);
        if (!(l = Lock((STRPTR)path, SHARED_LOCK))) failDos(S(MSG_ERR_EXAMINE), path);
        if (!AssignLock((STRPTR)newname, l)) { UnLock(l); failDos(S(MSG_ERR_ASSIGN), newname); }
    }
    return num(1);
}

const Builtin askFuncs[] = {
    { "askchoice", fnChoice, 0, 0 }, { "askoptions", fnChoice, 0, 1 }, { "askbool", fnBool },
    { "askstring", fnString }, { "asknumber", fnNumber }, { "askdir", fnPath, 0, PG_DIR },
    { "askfile", fnPath, 0, PG_FILE }, { "askdisk", fnDisk },
    { 0 }
};
