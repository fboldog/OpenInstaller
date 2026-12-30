/* Strings, arithmetic, and queries about files and the system.
 * SPDX-License-Identifier: MIT */
#include "installer.h"
#include <resources/filesysres.h>

enum { F_ADD, F_SUB, F_MUL, F_DIV, F_AND, F_OR, F_XOR, F_NOT, F_BITAND, F_BITOR,
       F_BITXOR, F_BITNOT, F_SHL, F_SHR, F_IN, F_EQ, F_GT, F_GE, F_LT, F_LE, F_NE };

/* 68000 has no 32 bit multiply/divide; libgcc supplies them. */
static Value fnMath(Args *a, int id)
{
    LONG r = argNum(a, 0), v;
    int i;
    switch (id) {
    case F_NOT: return num(!r);
    case F_BITNOT: return num(~r);
    case F_AND: case F_OR: case F_XOR: r = r != 0; break;
    case F_IN: {
        LONG m = 0;
        for (i = 1; i < a->n; i++) { v = argNum(a, i); if (v >= 0 && v < 32) m |= 1UL << v; }
        return num(r & m);
    }
    case F_SHL: v = argNum(a, 1); return num(v < 0 || v > 31 ? 0 : (LONG)((ULONG)r << v));
    case F_SHR: v = argNum(a, 1); return num(v < 0 || v > 31 ? (r < 0 ? -1 : 0) : r >> v);
    }
    for (i = 1; i < a->n; i++) {
        v = argNum(a, i);
        switch (id) {
        case F_ADD: r += v; break;
        case F_SUB: r -= v; break;
        case F_MUL: r *= v; break;
        case F_DIV:
            if (!v) fail(E_ARGS, "%s", S(MSG_ERR_DIVZERO));
            r = v == -1 ? -r : r / v;
            break;
        case F_AND: r = r && v; break;
        case F_OR: r = r || v; break;
        case F_XOR: r = r != (v != 0); break;
        case F_BITAND: r &= v; break;
        case F_BITOR: r |= v; break;
        case F_BITXOR: r ^= v; break;
        }
    }
    return num(r);
}

/* If either side is a string both are compared as strings (an unset variable
 * counts as 0); this is what the original does, whatever its guide says. */
static Value fnCompare(Args *a, int id)
{
    LONG c;
    Value x = a->v[0], y = a->v[1];
    if (x.t == V_NIL) x = num(0);
    if (y.t == V_NIL) y = num(0);
    if (x.t == V_STR || y.t == V_STR) c = strcmp(toStr(x), toStr(y));
    else c = x.n < y.n ? -1 : x.n > y.n;
    switch (id) {
    case F_EQ: return num(c == 0);
    case F_GT: return num(c > 0);
    case F_GE: return num(c >= 0);
    case F_LT: return num(c < 0);
    case F_LE: return num(c <= 0);
    }
    return num(c != 0);
}

static Value fnCat(Args *a, int id) { return str(joinArgs(a->v, a->n, "")); }

static Value fnSubstr(Args *a, int id)
{
    const char *s = argStr(a, 0);
    LONG len = strlen(s), at = argNum(a, 1), n = a->n > 2 ? argNum(a, 2) : len;
    if (at < 0 || at >= len || n <= 0) return str("");
    if (n > len - at) n = len - at;
    return str(tmpStrN(s + at, n));
}

static Value fnStrlen(Args *a, int id) { return num(strlen(argStr(a, 0))); }
static Value fnSymbolval(Args *a, int id)
{
    Value v = intern(argStr(a, 0))->v;
    if (v.t == V_STR) v.s = tmpStr(v.s);
    return v;
}

static Value fnTackon(Args *a, int id) { return str(tmpAddPart(argStr(a, 0), argStr(a, 1))); }
static Value fnFileonly(Args *a, int id) { return str(tmpStr(FilePart((STRPTR)argStr(a, 0)))); }
static Value fnPathonly(Args *a, int id)
{
    const char *s = argStr(a, 0);
    return str(tmpStrN(s, (char *)PathPart((STRPTR)s) - s));
}

static Value fnPatmatch(Args *a, int id)
{
    return num(MatchPatternNoCase(tmpPattern(argStr(a, 0), NULL), (STRPTR)argStr(a, 1)) != 0);
}

static Value fnDebug(Args *a, int id)
{
    int i;
    if (!G.fromCLI) return nil();
    for (i = 0; i < a->n; i++) {
        PutStr((STRPTR)(a->v[i].t == V_NIL ? "<NIL>" : toStr(a->v[i])));
        PutStr(" ");
    }
    PutStr("\n");
    Flush(Output());
    return nil();
}

static Value fnUser(Args *a, int id)
{
    LONG old = userLevel(), n = argNum(a, 0);
    if (a->n) setSymNum(G.sLevel, n < NOVICE ? NOVICE : n > EXPERT ? EXPERT : n);
    return num(old);
}

const Builtin coreFuncs[] = {
    { "+", fnMath, 0, F_ADD }, { "-", fnMath, 0, F_SUB, 1 }, { "*", fnMath, 0, F_MUL },
    { "/", fnMath, 0, F_DIV, 2 }, { "and", fnMath, 0, F_AND }, { "or", fnMath, 0, F_OR },
    { "xor", fnMath, 0, F_XOR }, { "not", fnMath, 0, F_NOT, 1 }, { "bitand", fnMath, 0, F_BITAND },
    { "bitor", fnMath, 0, F_BITOR }, { "bitxor", fnMath, 0, F_BITXOR },
    { "bitnot", fnMath, 0, F_BITNOT, 1 }, { "shiftleft", fnMath, 0, F_SHL, 2 },
    { "shiftright", fnMath, 0, F_SHR, 2 }, { "shiftrght", fnMath, 0, F_SHR, 2 },
    { "in", fnMath, 0, F_IN, 1 }, { "=", fnCompare, 0, F_EQ, 2 }, { ">", fnCompare, 0, F_GT, 2 },
    { ">=", fnCompare, 0, F_GE, 2 }, { "<", fnCompare, 0, F_LT, 2 }, { "<=", fnCompare, 0, F_LE, 2 },
    { "<>", fnCompare, 0, F_NE, 2 }, { "cat", fnCat }, { "substr", fnSubstr, 0, 0, 2 },
    { "strlen", fnStrlen, 0, 0, 1 }, { "symbolval", fnSymbolval, 0, 0, 1 },
    { "tackon", fnTackon, 0, 0, 2 }, { "fileonly", fnFileonly, 0, 0, 1 },
    { "pathonly", fnPathonly, 0, 0, 1 }, { "patmatch", fnPatmatch, 0, 0, 2 },
    { "debug", fnDebug }, { "user", fnUser },
    { 0 }
};

/* ---- file queries -------------------------------------------------------- */

/* Suppress "please insert volume" requesters; returns the old setting. */
static APTR noRequesters(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old = me->pr_WindowPtr;
    me->pr_WindowPtr = (APTR)-1;
    return old;
}
static void requesters(APTR old) { ((struct Process *)FindTask(NULL))->pr_WindowPtr = old; }

static Value fnExists(Args *a, int id)
{
    const char *f = argStr(a, 0);
    LONG t;
    APTR old;
    if (!param(a, P_NOREQ)) return num(pathType(f));
    old = noRequesters();
    t = pathType(f);
    requesters(old);
    return num(t);
}

static BOOL examine(const char *name, struct FileInfoBlock *out)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l;
    BOOL ok = FALSE;
    if (!fib) return FALSE;
    if ((l = Lock((STRPTR)name, SHARED_LOCK))) {
        ok = Examine(l, fib) != 0;
        UnLock(l);
    }
    if (ok) *out = *fib;
    FreeDosObject(DOS_FIB, fib);
    return ok;
}

static Value fnEarlier(Args *a, int id)
{
    struct FileInfoBlock x, y;
    int i;
    for (i = 0; i < 2; i++)
        if (!examine(argStr(a, i), i ? &y : &x)) failDos(S(MSG_ERR_EXAMINE), argStr(a, i));
    /* CompareDates() > 0 when the first date is the earlier one */
    return num(CompareDates(&x.fib_Date, &y.fib_Date) > 0);
}

static Value fnGetsize(Args *a, int id)
{
    struct FileInfoBlock f;
    if (!examine(argStr(a, 0), &f)) return num(-1);
    return num(f.fib_Size);
}

/* Sum of the file's big-endian longwords, zero padded (as "instsum"). */
static Value fnGetsum(Args *a, int id)
{
    const char *name = argStr(a, 0);
    UBYTE *buf = tmpAlloc(8192);
    BPTR f = Open((STRPTR)name, MODE_OLDFILE);
    ULONG sum = 0;
    LONG n, i, shift = 24;
    if (!f) failDos(S(MSG_ERR_OPEN), name);
    while ((n = Read(f, buf, 8192)) > 0)
        for (i = 0; i < n; i++) { sum += (ULONG)buf[i] << shift; shift = shift ? shift - 8 : 24; }
    i = IoErr();
    Close(f);
    if (n < 0) { SetIoErr(i); failDos(S(MSG_ERR_READ), name); }
    return num(sum);
}

static Value fnExpandpath(Args *a, int id)
{
    char *buf = tmpAlloc(PATHLEN);
    BPTR l = Lock((STRPTR)argStr(a, 0), SHARED_LOCK);
    *buf = 0;
    if (l) {
        if (!NameFromLock(l, buf, PATHLEN)) *buf = 0;
        UnLock(l);
    }
    return str(buf);
}

/* Free space, scaled; saturates because script numbers are 32 bit signed. */
static Value fnGetdiskspace(Args *a, int id)
{
    struct InfoData *in = AllocDosObject(DOS_FIB, NULL);  /* longword aligned, large enough */
    BPTR l;
    LONG r = -1;
    const char *path = argStr(a, 0), *unit = argStr(a, 1);
    int shift = 0;
    APTR old;
    switch (*unit | 32) { case 'k': shift = 10; break; case 'm': shift = 20; break; case 'g': shift = 30; break; }
    old = noRequesters();
    l = in ? Lock((STRPTR)path, SHARED_LOCK) : 0;
    requesters(old);
    if (l) {
        if (Info(l, in)) {
            ULONG blocks = in->id_NumBlocks > in->id_NumBlocksUsed ? in->id_NumBlocks - in->id_NumBlocksUsed : 0;
            ULONG size = in->id_BytesPerBlock;
            unsigned long long n = ((unsigned long long)blocks * size) >> shift;
            r = n > 0x7fffffff ? 0x7fffffff : (LONG)n;
        }
        UnLock(l);
    }
    if (in) FreeDosObject(DOS_FIB, in);
    return num(r);
}

/* ---- versions -------------------------------------------------------------- */

/* First "<version>.<revision>" (or lone version) after the name in an ID. */
static LONG parseVersion(const char *s, const char *end)
{
    const char *p = s;
    while (p < end && *p == ' ') p++;
    while (p < end && *p && *p != '\n' && *p != '\r') {
        LONG v = 0, r = 0;
        while (p < end && *p && *p != ' ' && *p != '\t' && *p != '\n') p++;      /* a word */
        while (p < end && (*p == ' ' || *p == '\t')) p++;
        if (p >= end || *p < '0' || *p > '9') continue;
        while (p < end && *p >= '0' && *p <= '9') v = v * 10 + *p++ - '0';
        if (p < end && *p == '.') {
            p++;
            while (p < end && *p >= '0' && *p <= '9') r = r * 10 + *p++ - '0';
        } else if (p < end && *p && *p != ' ' && *p != '\n' && *p != '\r') continue;
        return (v << 16) | (r & 0xffff);
    }
    return 0;
}

static LONG residentVersion(struct Resident *r)
{
    LONG v = 0;
    if (r->rt_IdString) v = parseVersion(r->rt_IdString, r->rt_IdString + 256);
    return v ? v : (LONG)r->rt_Version << 16;
}

/* RomTag of a load file.  LoadSeg() does the relocation for us. */
static LONG romtagVersion(const char *name)
{
    BPTR seg = LoadSeg((STRPTR)name), s;
    LONG v = 0;
    if (!seg) return 0;
    for (s = seg; s && !v; s = *(BPTR *)BADDR(s)) {
        ULONG *base = BADDR(s);
        UWORD *p = (UWORD *)(base + 1), *end = (UWORD *)((UBYTE *)(base - 1) + base[-1]);
        for (; (UBYTE *)p + sizeof(struct Resident) <= (UBYTE *)end; p++)
            if (*p == RTC_MATCHWORD && *(UWORD **)(p + 1) == p) { v = residentVersion((struct Resident *)p); break; }
    }
    UnLoadSeg(seg);
    return v;
}

LONG fileVersion(const char *name)
{
    enum { CHUNK = 8192, KEEP = 256 };
    char *buf = tmpAlloc(CHUNK + KEEP);
    BPTR f = Open((STRPTR)name, MODE_OLDFILE);
    LONG have = 0, n, v = 0;
    BOOL first = TRUE;
    if (!f) return 0;
    for (;;) {
        char *p, *end;
        n = Read(f, buf + have, CHUNK);
        if (n < 0) break;
        have += n;
        if (first && have >= 4 && *(ULONG *)buf == 0x3f3) {
            Close(f);
            if ((v = romtagVersion(name))) return v;
            if (!(f = Open((STRPTR)name, MODE_OLDFILE))) return 0;
            first = FALSE;
            have = 0;
            continue;
        }
        first = FALSE;
        end = buf + have;
        for (p = buf; p + 5 < end; p++) {
            if (*p != '$' || memcmp(p, "$VER:", 5)) continue;
            if (end - p < KEEP && n > 0) break;         /* wait for the rest */
            v = parseVersion(p + 5, end);
            if (v) { Close(f); return v; }
        }
        if (n == 0) break;
        have = end - p < 5 ? 5 : end - p;               /* carry the tail over */
        if (have > end - buf) have = end - buf;
        memmove(buf, end - have, have);
    }
    Close(f);
    return 0;
}

static Value fnGetversion(Args *a, int id)
{
    if (!a->n) return num(((LONG)SysBase->LibNode.lib_Version << 16) | SysBase->LibNode.lib_Revision);
    if (param(a, P_RESIDENT)) {
        const char *n = FilePart((STRPTR)argStr(a, 0));
        struct Library *l;
        struct Resident *r;
        LONG v = 0;
        Forbid();
        if (!(l = (struct Library *)FindName(&SysBase->LibList, (STRPTR)n)))
            l = (struct Library *)FindName(&SysBase->DeviceList, (STRPTR)n);
        if (l) v = ((LONG)l->lib_Version << 16) | l->lib_Revision;
        Permit();
        if (!v && (r = FindResident((STRPTR)n))) v = residentVersion(r);
        return num(v);
    }
    return num(fileVersion(argStr(a, 0)));
}

/* ---- devices and assigns ---------------------------------------------------- */

/* Case-insensitive compare of a DOS list name; tolerates a trailing colon. */
static BOOL dosName(struct DosList *d, const char *name)
{
    UBYTE *b = BADDR(d->dol_Name);
    LONG n = strlen(name);
    if (n && name[n - 1] == ':') n--;
    return b && b[0] == n && !Strnicmp((STRPTR)b + 1, (STRPTR)name, n);
}

BOOL volumeMounted(const char *name, ULONG flags)
{
    struct DosList *d = LockDosList(flags | LDF_READ);
    BOOL hit = FALSE;
    while (!hit && (d = NextDosEntry(d, flags)))
        if (dosName(d, name) && (d->dol_Type != DLT_VOLUME || d->dol_Task)) hit = TRUE;
    UnLockDosList(flags | LDF_READ);
    return hit;
}

static Value fnGetdevice(Args *a, int id)
{
    struct DosList *d;
    struct MsgPort *port = NULL;
    char name[64];
    BPTR l = Lock((STRPTR)argStr(a, 0), SHARED_LOCK);
    *name = 0;
    if (!l) return str("");
    port = ((struct FileLock *)BADDR(l))->fl_Task;
    UnLock(l);
    d = LockDosList(LDF_DEVICES | LDF_READ);
    while ((d = NextDosEntry(d, LDF_DEVICES)))
        if (d->dol_Task == port) {
            UBYTE *b = BADDR(d->dol_Name);
            LONG n = b[0] < sizeof(name) ? b[0] : sizeof(name) - 1;
            memcpy(name, b + 1, n);
            name[n] = 0;
            break;
        }
    UnLockDosList(LDF_DEVICES | LDF_READ);
    return str(tmpStr(name));
}

static Value fnGetassign(Args *a, int id)
{
    const char *name = argStr(a, 0), *o = a->n > 1 ? argStr(a, 1) : "a";
    ULONG flags = 0;
    struct DosList *d;
    char *buf = tmpAlloc(PATHLEN);
    BPTR lock = 0;
    *buf = 0;
    for (; *o; o++) switch (*o | 32) {
        case 'v': flags |= LDF_VOLUMES; break;
        case 'a': flags |= LDF_ASSIGNS; break;
        case 'd': flags |= LDF_DEVICES; break;
    }
    if (!flags) flags = LDF_ASSIGNS;
    d = LockDosList(flags | LDF_READ);
    while ((d = NextDosEntry(d, flags))) {
        UBYTE *b;
        if (!dosName(d, name)) continue;
        if (d->dol_Type == DLT_DIRECTORY) lock = DupLock(d->dol_Lock);
        else if (d->dol_Type == DLT_VOLUME || d->dol_Type == DLT_DEVICE) {
            b = BADDR(d->dol_Name);
            memcpy(buf, b + 1, b[0]);
            strcpy(buf + b[0], d->dol_Type == DLT_VOLUME ? ":" : "");
        }                       /* late and non-binding assigns: "" */
        break;
    }
    UnLockDosList(flags | LDF_READ);
    if (lock) {
        if (!NameFromLock(lock, buf, PATHLEN)) *buf = 0;
        UnLock(lock);
    }
    return str(buf);
}

static Value fnGetenv(Args *a, int id)
{
    char *buf = tmpAlloc(4096);
    /* whole contents: scripts cut off the final newline themselves */
    if (GetVar((STRPTR)argStr(a, 0), buf, 4096, GVF_GLOBAL_ONLY | GVF_BINARY_VAR) < 0) *buf = 0;
    return str(buf);
}

static Value fnDatabase(Args *a, int id)
{
    const char *f = argStr(a, 0), *r = "unknown";
    UWORD at = SysBase->AttnFlags;
    if (!stricmpLatin(f, "vblank")) r = SysBase->VBlankFrequency == 60 ? "60" : "50";
    else if (!stricmpLatin(f, "cpu"))
        r = at & (1 << 7) ? "68060" : at & AFF_68040 ? "68040" : at & AFF_68030 ? "68030" :
            at & AFF_68020 ? "68020" : at & AFF_68010 ? "68010" : "68000";
    else if (!stricmpLatin(f, "fpu"))
        r = at & AFF_FPU40 ? "FPU40" : at & AFF_68882 ? "68882" : at & AFF_68881 ? "68881" : "NOFPU";
    else if (!stricmpLatin(f, "graphics-mem")) r = tfmt("%ld", AvailMem(MEMF_CHIP));
    else if (!stricmpLatin(f, "total-mem")) r = tfmt("%ld", AvailMem(MEMF_ANY));
    else if (!stricmpLatin(f, "chiprev")) {
        UBYTE c = GfxBase->ChipRevBits0;
        r = c & GFXF_AA_LISA ? "AA" : c & GFXF_HR_DENISE ? "ECS" : c & GFXF_HR_AGNUS ? "AGNUS" : "unknown";
    }
    if (a->n > 1) return num(!strcmp(r, argStr(a, 1)));
    return str(r);
}

static Value fnQuerydisplay(Args *a, int id)
{
    LONG w, h, l, t, r, b, sw, sh, sd;
    const char *obj = argStr(a, 0), *o = argStr(a, 1);
    BOOL win = !stricmpLatin(obj, "window");
    guiSize(&w, &h, &l, &t, &r, &b, &sw, &sh, &sd);
    if (!stricmpLatin(o, "width")) return num(win ? w : sw);
    if (!stricmpLatin(o, "height")) return num(win ? h : sh);
    if (!stricmpLatin(o, "depth")) return num(sd);
    if (!stricmpLatin(o, "colors")) return num(sd > 30 ? 0x7fffffff : 1L << sd);
    if (!stricmpLatin(o, "upper")) return num(t);
    if (!stricmpLatin(o, "lower")) return num(b);
    if (!stricmpLatin(o, "left")) return num(l);
    if (!stricmpLatin(o, "right")) return num(r);
    return num(0);
}

const Builtin dosFuncs[] = {
    { "exists", fnExists, 0, 0, 1 }, { "earlier", fnEarlier, 0, 0, 2 }, { "getsize", fnGetsize, 0, 0, 1 },
    { "getsum", fnGetsum, 0, 0, 1 }, { "expandpath", fnExpandpath, 0, 0, 1 },
    { "getdiskspace", fnGetdiskspace, 0, 0, 1 }, { "getversion", fnGetversion },
    { "getdevice", fnGetdevice, 0, 0, 1 }, { "getassign", fnGetassign, 0, 0, 1 },
    { "getenv", fnGetenv, 0, 0, 1 }, { "database", fnDatabase, 0, 0, 1 },
    { "querydisplay", fnQuerydisplay, 0, 0, 2 },
    { 0 }
};
