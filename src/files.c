/* File operations: copying, deleting, directories, protection.
 * SPDX-License-Identifier: MIT */
#include "installer.h"

LONG fileVersion(const char *name);

LONG pathType(const char *path)
{
    struct FileInfoBlock *fib;
    LONG t = 0;
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (!l) return IoErr() == ERROR_OBJECT_IN_USE ? 1 : 0;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib)) t = fib->fib_DirEntryType > 0 ? 2 : 1;
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
    return t;
}

char *tmpAddPart(const char *dir, const char *file)
{
    LONG n = strlen(dir) + strlen(file) + 4;
    char *b = tmpAlloc(n);
    strcpy(b, dir);
    AddPart(b, (STRPTR)file, n);
    return b;
}

/* Tokenized, case-insensitive pattern; *wild tells if it has wildcards. */
char *tmpPattern(const char *p, LONG *wild)
{
    LONG n = strlen(p) * 3 + 24, w;
    char *tok = tmpAlloc(n);
    w = ParsePatternNoCase((STRPTR)p, tok, n);
    /* "a|b" is only legal inside parentheses, but scripts rely on it */
    if (w < 0) w = ParsePatternNoCase(tfmt("(%s)", p), tok, n);
    if (w < 0) fail(E_ARGS, S(MSG_ERR_PATTERN), p);
    if (wild) *wild = w;
    return tok;
}

static void makeIcon(const char *path)
{
    struct DiskObject *d;
    LONG n = strlen(path);
    if (!n || path[n - 1] == ':') return;       /* volumes have a Disk.info */
    if (path[n - 1] == '/') path = tmpStrN(path, n - 1);
    if (pathType(tfmt("%s.info", path))) return;
    if ((d = GetDefDiskObject(WBDRAWER))) {
        d->do_CurrentX = d->do_CurrentY = NO_ICON_POSITION;
        PutDiskObject((STRPTR)path, d);
        FreeDiskObject(d);
    }
}

/* Create a drawer including missing parents.  FALSE leaves IoErr() set. */
BOOL makePath(const char *path, BOOL icon)
{
    char *b = tmpStr(path), *p;
    LONG n = strlen(b);
    BPTR l;
    if (n && b[n - 1] == '/') b[n - 1] = 0;
    for (p = b;; p++) {
        if (*p == ':') { if (!p[1]) return pathType(b) == 2; continue; }
        if (*p && *p != '/') continue;
        if (p > b && p[-1] != ':' && p[-1] != '/') {
            char c = *p;
            LONG t;
            *p = 0;
            t = pathType(b);
            if (t == 1) { SetIoErr(ERROR_OBJECT_WRONG_TYPE); return FALSE; }
            if (!t) {
                if (!(l = CreateDir(b))) return FALSE;
                UnLock(l);
                if (icon && !c) makeIcon(b);
                logf_(S(MSG_LOG_MKDIR), b);
            }
            *p = c;
        }
        if (!*p) return TRUE;
    }
}

/* ---- options common to copyfiles, copylib and delete ---------------------- */

enum { O_NOFAIL = 1, O_OKNODELETE = 2, O_FORCE = 4, O_ASKUSER = 8 };

static int options(Args *a)
{
    static const struct { const char *n; int f; } t[] = {
        { "fail", 0 }, { "nofail", O_NOFAIL }, { "oknodelete", O_OKNODELETE },
        { "force", O_FORCE }, { "askuser", O_ASKUSER } };
    Param *p;
    int o = 0, i, k;
    /* (delopts) only cancels defaults, and there are none: like the original
     * it does not undo an (optional) of the same statement */
    for (p = a->params; p; p = p->next) {
        if (p->id != P_OPTIONAL) continue;
        for (i = 0; i < p->n; i++)
            for (k = 0; k < 5; k++)
                if (!stricmpLatin(toStr(p->v[i]), t[k].n)) o |= t[k].f;
    }
    return o;
}

/* Make an existing file replaceable.  1 = go on, 0 = it is protected,
 * -1 = the user wants to keep it.  (askuser) asks even together with
 * (force), except in novice mode. */
static int unprotect(const char *name, int opts)
{
    struct FileInfoBlock *fib;
    LONG prot = 0;
    BPTR l = Lock((STRPTR)name, SHARED_LOCK);
    if (!l) return 1;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib)) prot = fib->fib_Protection;
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
    if (!(prot & (FIBF_DELETE | FIBF_WRITE))) return 1;
    if ((opts & O_ASKUSER) && userLevel() != NOVICE) {
        if (guiMessage(NULL, tfmt(S(MSG_ASK_UNPROTECT), name), S(MSG_YES), S(MSG_NO)) != R_OK) return -1;
    } else if (!(opts & O_FORCE)) return 0;
    return SetProtection((STRPTR)name, 0) != 0;
}

/* ---- copying -------------------------------------------------------------- */

static struct { ULONG done, total; BOOL gauge; } job;

enum { C_OK, C_ERROR, C_PROTECTED, C_SKIPPED, C_ABORTED };

/* An existing file is not touched until its successor is complete.  That is
 * written next to it; the drawer is made current instead of using its path,
 * because two volumes may have the same name. */
#define SWAPNAME "OInstall.tmp"

/* Must the new file overwrite the old one, as there is no room for both?  Not
 * if it does not fit even then: the user may make room or keep the old one. */
static BOOL inPlace(BPTR lock, ULONG old, ULONG size)
{
    struct InfoData *in = AllocDosObject(DOS_FIB, NULL);    /* aligned, large enough */
    ULONG room = 0, need = size + size / 64 + 2048;
    if (!in) return FALSE;
    if (Info(lock, in) && in->id_NumBlocks > in->id_NumBlocksUsed) {
        room = in->id_NumBlocks - in->id_NumBlocksUsed;
        room = room > 0x7fffffff / in->id_BytesPerBlock ? 0x7fffffff : room * in->id_BytesPerBlock;
    }
    FreeDosObject(DOS_FIB, in);
    return room < need && (size <= old || room + old >= need);
}

BPTR swapOpen(Swap *s, const char *to, LONG size)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)to, SHARED_LOCK), out;
    s->dir = 0;
    s->name = to;
    /* links are written to directly, or they would be replaced by a file */
    if (l && fib && Examine(l, fib) && fib->fib_DirEntryType == ST_FILE &&
        !inPlace(l, fib->fib_Size, size) && (s->dir = ParentDir(l))) {
        strcpy(s->real, fib->fib_FileName);
        strcpy(s->note, fib->fib_Comment);
        s->prot = fib->fib_Protection;
        s->old = CurrentDir(s->dir);
        s->name = SWAPNAME;
    }
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    out = Open((STRPTR)s->name, MODE_NEWFILE);
    s->made = out != 0;                         /* never delete anything else */
    return out;
}

BOOL swapEnd(Swap *s, BOOL ok)
{
    LONG io = IoErr();
    if (ok && s->dir) {
        if (!DeleteFile(s->real)) { ok = FALSE; io = IoErr(); }
        else if (!Rename((STRPTR)s->name, s->real)) {   /* keep the new file at least */
            io = IoErr();
            s->made = FALSE;
            ok = FALSE;
        } else {                                /* as if it had been overwritten */
            if (*s->note) SetComment(s->real, s->note);
            SetProtection(s->real, s->prot & ~FIBF_ARCHIVE);
        }
    }
    if (!ok && s->made) DeleteFile((STRPTR)s->name);
    if (s->dir) UnLock(CurrentDir(s->old));
    s->dir = 0;
    if (!ok) SetIoErr(io);
    return ok;
}

/* Write the rest of a file.  C_OK, C_ERROR with IoErr() set, or C_ABORTED. */
static int copyBytes(BPTR in, BPTR out, char *buf, LONG bs)
{
    LONG n, io = 0;
    int r = C_ERROR;
    if (!out) return C_ERROR;
    for (;;) {
        n = Read(in, buf, bs);
        if (n < 0) { io = IoErr(); break; }
        if (!n) { r = C_OK; break; }
        if (Write(out, buf, n) != n) { io = IoErr(); break; }
        job.done += n;
        if (job.gauge) guiProgress(NULL, job.done, job.total);
        if (guiWantAbort()) { r = C_ABORTED; break; }
    }
    if (!Close(out) && r == C_OK) { r = C_ERROR; io = IoErr(); }
    SetIoErr(io);
    return r;
}

/* Copy one file in CLONE mode.  Errors are returned, never thrown, while
 * files are open; the user can still abort between blocks. */
static int copyFile(const char *from, const char *to, int opts)
{
    enum { BUF = 32768 };
    struct FileInfoBlock *fib = NULL;
    BPTR in = 0;
    char *buf;
    LONG io, bs = BUF;
    int r = C_ERROR;

    switch (unprotect(to, opts)) {
    case 0: SetIoErr(ERROR_DELETE_PROTECTED); return C_PROTECTED;
    case -1: return C_SKIPPED;
    }
    if (!(buf = AllocVec(bs, MEMF_ANY)) && !(buf = AllocVec(bs = 2048, MEMF_ANY))) {
        SetIoErr(ERROR_NO_FREE_STORE);
        return C_ERROR;
    }
    if (job.gauge) guiProgress(to, job.done, job.total);
    if ((fib = AllocDosObject(DOS_FIB, NULL)) && (in = Open((STRPTR)from, MODE_OLDFILE)) && ExamineFH(in, fib)) {
        Swap s;
        r = copyBytes(in, swapOpen(&s, to, fib->fib_Size), buf, bs);
        io = IoErr();
        Close(in);                              /* it may be the old file itself */
        in = 0;
        SetIoErr(io);
        if (!swapEnd(&s, r == C_OK) && r == C_OK) r = C_ERROR;
        io = IoErr();
        if (r == C_OK) {
            SetFileDate((STRPTR)to, &fib->fib_Date);
            if (fib->fib_Comment[0]) SetComment((STRPTR)to, fib->fib_Comment);
            SetProtection((STRPTR)to, fib->fib_Protection & ~FIBF_ARCHIVE);
        }
    } else io = IoErr();
    if (in) Close(in);
    if (fib) FreeDosObject(DOS_FIB, fib);
    FreeVec(buf);
    if (r == C_ABORTED) fail(E_ABORT, "%s", S(MSG_ERR_ABORTED));
    if (r == C_OK) logf_(S(MSG_LOG_COPY), from, to);
    SetIoErr(io);
    return r;
}

static void copyOne(const char *from, const char *to, int opts, const char *who)
{
    LONG io;
    int r = copyFile(from, to, opts);
    if (r == C_OK) return;
    io = IoErr();
    logf_(S(MSG_LOG_NOCOPY), from, to);
    if (r == C_SKIPPED || (opts & O_NOFAIL) || (r == C_PROTECTED && (opts & O_OKNODELETE))) return;
    SetIoErr(io);
    failDos(S(MSG_ERR_COPY), who, to);
}

typedef struct Item { struct Item *next; char *name; UBYTE isDir, show, on, extra; ULONG size; } Item;

int dirCompare(const char *a, const char *b) { return stricmpLatin(a, b); }

/* Directory contents as a sorted temporary list. */
static Item *readDir(const char *dir)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l;
    Item *first = NULL, *i, *n, *copy = NULL, **p;
    LONG io;
    if (!fib) fail(E_MEM, "%s", S(MSG_NOMEM));
    if (!(l = Lock((STRPTR)dir, SHARED_LOCK))) {
        io = IoErr();
        FreeDosObject(DOS_FIB, fib);
        SetIoErr(io);
        failDos(S(MSG_ERR_READDIR), dir);
    }
    if (!Examine(l, fib)) io = IoErr();
    else for (;;) {
        if (!ExNext(l, fib)) { io = IoErr(); if (io == ERROR_NO_MORE_ENTRIES) io = 0; break; }
        if (!(i = calloc(1, sizeof(*i) + strlen(fib->fib_FileName) + 1))) { io = ERROR_NO_FREE_STORE; break; }
        i->name = (char *)(i + 1);
        strcpy(i->name, fib->fib_FileName);
        i->isDir = fib->fib_DirEntryType > 0;
        i->size = fib->fib_Size;
        for (p = &first; *p && dirCompare((*p)->name, i->name) < 0; p = &(*p)->next);
        i->next = *p;
        *p = i;
    }
    UnLock(l);
    FreeDosObject(DOS_FIB, fib);
    if (io) {
        for (; first; first = n) { n = first->next; free(first); }
        SetIoErr(io);
        failDos(S(MSG_ERR_READDIR), dir);
    }
    for (p = &copy; first; first = n) {         /* move into the pool */
        n = first->next;
        i = tmpAlloc(sizeof(*i) + strlen(first->name) + 1);
        *i = *first;
        i->name = (char *)(i + 1);
        strcpy(i->name, first->name);
        i->next = NULL;
        *p = i;
        p = &i->next;
        free(first);
    }
    return copy;
}

static ULONG treeSize(const char *dir)
{
    void *mark = tmpMark();
    ULONG n = 0;
    Item *i;
    for (i = readDir(dir); i; i = i->next)
        n += i->isDir ? treeSize(tmpAddPart(dir, i->name)) : i->size;
    guiPoll();
    tmpFree(mark, NULL);
    return n;
}

static void copyTree(const char *from, const char *to, int opts, const char *who)
{
    void *mark = tmpMark();
    Item *i = readDir(from);                    /* first: "to" may be inside "from" */
    if (!makePath(to, FALSE)) {
        if (opts & O_NOFAIL) return;
        failDos(S(MSG_ERR_MKDIR), who, to);
    }
    for (; i; i = i->next) {
        const char *f = tmpAddPart(from, i->name), *t = tmpAddPart(to, i->name);
        if (i->isDir) copyTree(f, t, opts, who);
        else copyOne(f, t, opts, who);
    }
    tmpFree(mark, NULL);
}

static BOOL hasSuffix(const char *s, const char *suf)
{
    LONG n = strlen(s), m = strlen(suf);
    return n > m && !stricmpLatin(s + n - m, suf);
}

static void clearPosition(const char *file)
{
    struct DiskObject *d;
    char *base = tmpStr(file);
    base[strlen(base) - 5] = 0;                 /* strip ".info" */
    if ((d = GetDiskObject(base))) {
        d->do_CurrentX = d->do_CurrentY = NO_ICON_POSITION;
        PutDiskObject(base, d);
        FreeDiskObject(d);
    }
}

static const char *need(Args *a, int id, const char *what)
{
    const char *s = paramStr(a, id);
    if (!s) fail(E_ARGS, S(MSG_ERR_MISSING), a->name, what);
    return s;
}

static Value fnCopyfiles(Args *a, int id)
{
    const char *src = need(a, P_SOURCE, "source"), *dst = need(a, P_DEST, "dest");
    const char *newname = paramStr(a, P_NEWNAME), *pattern = paramStr(a, P_PATTERN);
    const char *prompt = paramStr(a, P_PROMPT);
    Param *ch = param(a, P_CHOICES);
    BOOL infos = param(a, P_INFOS) != NULL, fonts = param(a, P_FONTS) != NULL;
    BOOL filesOnly = param(a, P_FILES) != NULL, noPos = param(a, P_NOPOSITION) != NULL;
    int opts = options(a), nshow = 0;
    LONG type = pathType(src);
    Item *list = NULL, *i;
    const char *srcDir = src;

    if (param(a, P_COMPRESSION)) fail(E_ARGS, "%s", S(MSG_ERR_COMPRESSION));
    if (!type) {
        if (opts & O_NOFAIL) return nil();
        failDos(S(MSG_ERR_SOURCE), a->name, src);
    }
    if (type == 1) {
        struct FileInfoBlock *f = AllocDosObject(DOS_FIB, NULL);
        BPTR l;
        list = tmpAlloc(sizeof(*list));
        memset(list, 0, sizeof(*list));
        list->name = tmpStr(FilePart((STRPTR)src));
        list->show = list->on = TRUE;
        if (f) {
            if ((l = Lock((STRPTR)src, SHARED_LOCK))) { if (Examine(l, f)) list->size = f->fib_Size; UnLock(l); }
            FreeDosObject(DOS_FIB, f);
        }
        srcDir = tmpStrN(src, (char *)PathPart((STRPTR)src) - src);
        nshow = 1;
    } else {
        char *tok = NULL;
        if (!ch && !pattern && !param(a, P_ALL)) fail(E_ARGS, S(MSG_ERR_COPYWHAT), a->name);
        if (pattern) tok = tmpPattern(pattern, NULL);
        list = readDir(src);
        if (ch) {
            /* every listed name must exist */
            int k;
            for (k = 0; k < ch->n; k++) {
                const char *want = toStr(ch->v[k]);
                if (!*want) continue;
                for (i = list; i && stricmpLatin(i->name, want); i = i->next);
                if (i) i->show = TRUE;
                else if (!(opts & O_NOFAIL)) {
                    LONG t = pathType(tmpAddPart(src, want));
                    if (!t) failDos(S(MSG_ERR_SOURCE), a->name, tmpAddPart(src, want));
                    /* a name with a path: copy it by its full name */
                    i = tmpAlloc(sizeof(*i));
                    memset(i, 0, sizeof(*i));
                    i->name = tmpStr(want);
                    i->isDir = t == 2;
                    i->show = TRUE;
                    i->next = list;
                    list = i;
                }
            }
        } else for (i = list; i; i = i->next)
            /* (files) only restricts patterns, as in the original */
            i->show = !tok || ((!i->isDir || !filesOnly) && MatchPatternNoCase(tok, i->name));
        /* icons and .font files follow their parents without being offered */
        for (i = list; i; i = i->next) {
            const char *suf = hasSuffix(i->name, ".info") ? ".info" : fonts && hasSuffix(i->name, ".font") ? ".font" : NULL;
            i->on = i->show;
            if (suf) {
                Item *p;
                char *base = tmpStrN(i->name, strlen(i->name) - 5);
                for (p = list; p && (!p->show || stricmpLatin(p->name, base)); p = p->next);
                if (p && (infos || *suf != '.' || suf[1] == 'f')) { i->extra = TRUE; i->show = FALSE; }
            }
            if (i->show) nshow++;
        }
    }

    if (needConfirm(a) && nshow) {
        Page p;
        int r, k = 0;
        memset(&p, 0, sizeof(p));
        p.text = tfmt(S(MSG_COPY_CONFIRM), prompt ? prompt : "", dst);
        p.help = paramStr(a, P_HELP);
        if (!p.help) p.help = S(MSG_HELP_COPYFILES);
        p.ok = S(MSG_PROCEED);
        p.no = S(MSG_SKIP);
        p.canAbort = TRUE;
        p.back = param(a, P_BACK) != NULL;
        p.kind = PG_OPTLIST;
        p.labels = tmpAlloc((nshow + 1) * sizeof(char *));
        p.sel = tmpAlloc(nshow + 1);
        for (i = list; i; i = i->next) if (i->show) {
            p.labels[k] = i->isDir ? tfmt(S(MSG_FMT_DRAWER), i->name) : i->name;
            p.sel[k++] = 1;
        }
        p.nlabels = nshow;
        r = guiPage(&p);
        if (r == R_BACK) { evalSeq(param(a, P_BACK)->kids); return nil(); }
        if (r == R_NO) { logf_(S(MSG_LOG_SKIPPED), a->name, src); return nil(); }
        for (k = 0, i = list; i; i = i->next) if (i->show) i->on = p.sel[k++];
    }

    for (i = list; i; i = i->next) if (i->extra) {      /* follow the parent's choice */
        Item *p;
        char *base = tmpStrN(i->name, strlen(i->name) - 5);
        for (p = list; p && (!p->show || stricmpLatin(p->name, base)); p = p->next);
        i->on = p && p->on;
    }

    if (pretending(a)) {
        for (i = list; i; i = i->next) if (i->on) logf_(S(MSG_LOG_COPY), tmpAddPart(srcDir, i->name), dst);
        return str(dst);
    }

    job.done = job.total = 0;
    job.gauge = !param(a, P_NOGAUGE);
    guiProgressStart(prompt && *prompt ? prompt : S(MSG_COPYING), job.gauge);
    if (job.gauge) for (i = list; i; i = i->next)
        if (i->on) job.total += i->isDir ? treeSize(tmpAddPart(srcDir, i->name)) : i->size;
    if (!pathType(dst) && !makePath(dst, infos)) {
        if (opts & O_NOFAIL) { guiProgressEnd(); return str(dst); }
        failDos(S(MSG_ERR_MKDIR), a->name, dst);
    }
    if (infos) makeIcon(dst);                   /* also for a drawer that existed */
    for (i = list; i; i = i->next) {
        const char *from, *to;
        void *mark = tmpMark();
        if (!i->on) continue;
        from = tmpAddPart(srcDir, i->name);
        to = tmpAddPart(dst, FilePart((STRPTR)(type == 1 && newname && *newname ? newname : i->name)));
        if (i->isDir) copyTree(from, to, opts, a->name);
        else {
            copyOne(from, to, opts, a->name);
            if (noPos && hasSuffix(to, ".info")) clearPosition(to);
        }
        /* a single file or explicit choice may have an icon we did not list */
        if (infos && (type == 1 || (ch && !hasSuffix(i->name, ".info")))) {
            const char *fi = tfmt("%s.info", from), *ti = tfmt("%s.info", to);
            Item *k;
            for (k = list; k && !(k->on && !stricmpLatin(k->name, FilePart((STRPTR)fi))); k = k->next);
            if (!k && pathType(fi) == 1) {
                copyOne(fi, ti, opts, a->name);
                if (noPos) clearPosition(ti);
            }
        }
        tmpFree(mark, NULL);
    }
    guiProgressEnd();
    return str(dst);
}

static const char *verStr(LONG v)
{
    return v ? tfmt("%ld.%ld", (LONG)((ULONG)v >> 16), v & 0xffff) : S(MSG_VER_UNKNOWN);
}

static Value fnCopylib(Args *a, int id)
{
    const char *src = need(a, P_SOURCE, "source"), *dst = need(a, P_DEST, "dest");
    const char *newname = paramStr(a, P_NEWNAME), *prompt = paramStr(a, P_PROMPT), *to;
    int opts = options(a);
    LONG vs, vd = 0;
    BOOL there, copy;

    if (pathType(src) != 1) {
        if (opts & O_NOFAIL) return nil();
        failDos(S(MSG_ERR_SOURCE), a->name, src);
    }
    to = tmpAddPart(dst, newname && *newname ? newname : (char *)FilePart((STRPTR)src));
    vs = fileVersion(src);
    there = pathType(to) == 1;
    if (there) vd = fileVersion(to);
    copy = !there || (ULONG)vs > (ULONG)vd;

    /* only an expert may replace a file with the same or an older version */
    if (needConfirm(a) && (copy || userLevel() == EXPERT)) {
        Page p;
        int r;
        memset(&p, 0, sizeof(p));
        p.kind = PG_TEXT;
        p.text = tfmt(there ? S(MSG_LIB_CONFIRM) : S(MSG_LIB_CONFIRMNEW), prompt ? prompt : "",
                      verStr(vs), dst, verStr(vd));
        p.help = paramStr(a, P_HELP);
        if (!p.help) p.help = S(MSG_HELP_COPYLIB);
        p.ok = S(MSG_PROCEED);
        p.no = S(MSG_SKIP);
        p.canAbort = TRUE;
        p.back = param(a, P_BACK) != NULL;
        r = guiPage(&p);
        if (r == R_BACK) { evalSeq(param(a, P_BACK)->kids); return nil(); }
        copy = r == R_OK;
    }
    if (!copy) { logf_(S(MSG_LOG_LIBSKIP), to, verStr(vd), verStr(vs)); return nil(); }
    if (pretending(a)) { logf_(S(MSG_LOG_COPY), src, to); return nil(); }
    if (!pathType(dst) && !makePath(dst, FALSE)) {
        if (opts & O_NOFAIL) return nil();
        failDos(S(MSG_ERR_MKDIR), a->name, dst);
    }
    job.done = 0;
    job.total = 0;
    {
        BPTR f = Open((STRPTR)src, MODE_OLDFILE);
        if (f) { Seek(f, 0, OFFSET_END); job.total = Seek(f, 0, OFFSET_BEGINNING); Close(f); }
    }
    job.gauge = !param(a, P_NOGAUGE);
    guiProgressStart(prompt && *prompt ? prompt : S(MSG_COPYING), job.gauge);
    copyOne(src, to, opts, a->name);
    if (param(a, P_INFOS) && pathType(tfmt("%s.info", src)) == 1) {
        const char *ti = tfmt("%s.info", to);
        copyOne(tfmt("%s.info", src), ti, opts, a->name);
        if (param(a, P_NOPOSITION)) clearPosition(ti);
    }
    guiProgressEnd();
    return nil();
}

/* ---- confirm helper for the simple statements ------------------------------ */

/* 1 = go on, 0 = user skipped it or went back */
int confirmed(Args *a, const char *defText)
{
    Page p;
    int r;
    if (!needConfirm(a)) return 1;
    memset(&p, 0, sizeof(p));
    p.kind = PG_TEXT;
    p.text = paramStr(a, P_PROMPT);
    if (!p.text || !*p.text) p.text = defText;
    p.help = paramStr(a, P_HELP);
    p.ok = S(MSG_PROCEED);
    p.no = S(MSG_SKIP);
    p.canAbort = TRUE;
    p.back = param(a, P_BACK) != NULL;
    r = guiPage(&p);
    if (r == R_BACK) { evalSeq(param(a, P_BACK)->kids); return 0; }
    if (r == R_NO) logf_(S(MSG_LOG_SKIPPED), a->name, defText);
    return r == R_OK;
}

static Value fnMakedir(Args *a, int id)
{
    const char *d = argStr(a, 0);
    if (!confirmed(a, tfmt(S(MSG_MKDIR_CONFIRM), d))) return num(0);
    if (pretending(a)) { logf_(S(MSG_LOG_MKDIR), d); return num(1); }
    if (pathType(d) == 2) return num(1);
    if (!makePath(d, param(a, P_INFOS) != NULL)) failDos(S(MSG_ERR_MKDIR), a->name, d);
    return num(1);
}

/* ---- delete ------------------------------------------------------------------ */

static BOOL deleteOne(const char *name, int opts)
{
    BOOL ok = unprotect(name, opts) > 0 && DeleteFile((STRPTR)name);
    logf_(ok ? S(MSG_LOG_DELETE) : S(MSG_LOG_NODELETE), name);
    return ok;
}

static BOOL deleteTree(const char *dir, int opts)
{
    void *mark = tmpMark();
    Item *i;
    for (i = readDir(dir); i; i = i->next) {
        const char *n = tmpAddPart(dir, i->name);
        if (i->isDir) deleteTree(n, opts);
        else deleteOne(n, opts);
    }
    tmpFree(mark, NULL);
    return deleteOne(dir, opts);
}

/* Matching files and drawers.  Drawers that do not match are never entered. */
static LONG deletePattern(const char *dir, char *tok, BOOL all, BOOL infos, int opts)
{
    void *mark = tmpMark();
    LONG n = 0;
    Item *i;
    for (i = readDir(dir); i; i = i->next) {
        const char *f = tmpAddPart(dir, i->name);
        if (MatchPatternNoCase(tok, i->name)) {
            if (i->isDir && all) n += deleteTree(f, opts);
            else n += deleteOne(f, opts);
            if (infos && pathType(tfmt("%s.info", f)) == 1) deleteOne(tfmt("%s.info", f), opts);
        }
    }
    tmpFree(mark, NULL);
    return n;
}

static Value fnDelete(Args *a, int id)
{
    const char *f = argStr(a, 0), *file = (char *)FilePart((STRPTR)f);
    int opts = options(a);
    BOOL all = param(a, P_ALL) != NULL, infos = param(a, P_INFOS) != NULL, ok;
    LONG wild = 0, type = pathType(f);
    char *tok = type ? NULL : tmpPattern(file, &wild);

    if (!type && !wild) return num(0);
    if (!confirmed(a, tfmt(S(MSG_DELETE_CONFIRM), f))) return num(0);
    if (pretending(a)) { logf_(S(MSG_LOG_DELETE), f); return num(1); }
    if (wild) {
        const char *dir = tmpStrN(f, (char *)PathPart((STRPTR)f) - f);
        if (pathType(dir) != 2) return num(0);
        return num(deletePattern(dir, tok, all, infos, opts) > 0);
    }
    ok = type == 2 && all ? deleteTree(f, opts) : deleteOne(f, opts);
    if (infos && pathType(tfmt("%s.info", f)) == 1) deleteOne(tfmt("%s.info", f), opts);
    return num(ok);
}

/* ---- rename, protect ----------------------------------------------------------- */

static Value fnRename(Args *a, int id)
{
    const char *from = argStr(a, 0), *to = argStr(a, 1);
    BOOL ok;
    if (!confirmed(a, tfmt(S(MSG_RENAME_CONFIRM), from, to))) return num(0);
    if (pretending(a)) ok = TRUE;
    else if (param(a, P_DISK)) {
        char *n = tmpStr(to);
        LONG l = strlen(n);
        if (l && n[l - 1] == ':') n[l - 1] = 0;
        l = strlen(from);
        if (l && from[l - 1] != ':') from = tfmt("%s:", from);
        ok = Relabel((STRPTR)from, n) != 0;
    } else ok = Rename((STRPTR)from, (STRPTR)to) != 0;
    setSymNum(G.sIoErr, ok ? 0 : IoErr());
    logf_(ok ? S(MSG_LOG_RENAME) : S(MSG_LOG_NORENAME), from, to);
    return num(ok ? -1 : 0);
}

static Value fnProtect(Args *a, int id)
{
    const char *f = argStr(a, 0), *p;
    struct FileInfoBlock *fib;
    BPTR l;
    LONG prot = -1;
    BOOL ok;

    if ((l = Lock((STRPTR)f, SHARED_LOCK))) {
        if ((fib = AllocDosObject(DOS_FIB, NULL))) {
            if (Examine(l, fib)) prot = fib->fib_Protection;
            FreeDosObject(DOS_FIB, fib);
        }
        UnLock(l);
    }
    if (a->n < 2) return num(prot);
    if (prot == -1) return num(0);
    p = argStr(a, 1);
    if (a->v[1].t == V_NUM || (*p >= '0' && *p <= '9')) prot = argNum(a, 1);
    else {
        /* "+rw -d +grw": work on active-high copies of the RWED groups */
        int sign = 1, base = 0;
        ULONG v = prot ^ 0xf;
        for (; *p; p++) {
            static const char bits[] = "dewrapsh";
            const char *b;
            LONG m;
            char c = *p | 32;
            if (*p == '+') { sign = 1; base = 0; continue; }
            if (*p == '-') { sign = 0; base = 0; continue; }
            if (c == 'g') { base = 8; continue; }
            if (c == 'o') { base = 12; continue; }
            if (!(b = strchr(bits, c)) || !*b) { if (*p == ' ') base = 0; continue; }
            m = b - bits;
            m = 1L << (m < 4 ? m + base : m);
            if (sign) v |= m; else v &= ~m;
        }
        prot = v ^ 0xf;
    }
    if (pretending(a)) ok = TRUE;
    else ok = SetProtection((STRPTR)f, prot) != 0;
    setSymNum(G.sIoErr, ok ? 0 : IoErr());
    logf_(S(MSG_LOG_PROTECT), f);
    return num(ok ? -1 : 0);
}

const Builtin fileFuncs[] = {
    { "copyfiles", fnCopyfiles }, { "copylib", fnCopylib }, { "makedir", fnMakedir, 0, 0, 1 },
    { "delete", fnDelete, 0, 0, 1 }, { "rename", fnRename, 0, 0, 2 }, { "protect", fnProtect, 0, 0, 1 },
    { 0 }
};
