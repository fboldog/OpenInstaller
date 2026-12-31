/* OpenInstaller - common definitions.  SPDX-License-Identifier: MIT */
#ifndef INSTALLER_H
#define INSTALLER_H

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/datetime.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <graphics/gfxbase.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>
#include <workbench/icon.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>
#include <proto/icon.h>
#include <proto/utility.h>
#include <proto/locale.h>

#include <setjmp.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>

#include "strings.h"
#include "version.h"

#define PATHLEN 512
#define NORETURN __attribute__((noreturn))

/* ---- values ----------------------------------------------------------- */

enum { V_NIL, V_NUM, V_STR };

/* Strings are immutable; they live in the script, in a symbol or in the
 * temporary pool (see tmpAlloc), never in memory the holder must free. */
typedef struct { int t; union { LONG n; const char *s; }; } Value;     /* n is 0 for V_NIL */

/* ---- program tree ----------------------------------------------------- */

struct Builtin;

typedef struct PNode {
    struct PNode *next;
    LONG line;
    UBYTE type;                 /* N_xxx */
    UBYTE hasTrace;             /* this or a later statement of the sequence is (trace) */
    union { LONG num; char *str; struct Symbol *sym; struct PNode *kids; } u;
} PNode;
enum { N_NUM, N_STR, N_SYM, N_LIST };

typedef struct Symbol {
    struct Symbol *next;
    const char *name;
    Value v;                    /* v.s is owned by the symbol */
    const struct Builtin *fn;
    PNode *proc;                 /* children of (procedure ...), from the name on */
} Symbol;

/* Evaluated arguments: positional values and (parameter ...) clauses. */
typedef struct Param {
    struct Param *next;
    int id, n;
    Value *v;
    PNode *kids;
} Param;
typedef struct { int n; Value *v; Param *params; const char *name; } Args;

typedef struct Builtin {
    const char *name;
    Value (*fn)(Args *a, int id);           /* normal function */
    Value (*special)(PNode *kids, int id);   /* evaluates its own arguments */
    short id;
    short min;                              /* minimum positional arguments */
} Builtin;

/* (parameter ...) ids; their Builtin has neither fn nor special */
enum {
    P_NONE, P_HELP, P_PROMPT, P_CHOICES, P_PATTERN, P_ALL, P_SOURCE, P_DEST,
    P_NEWNAME, P_CONFIRM, P_SAFE, P_INFOS, P_SETTOOLTYPE, P_SETDEFAULTTOOL,
    P_SETSTACK, P_NOPOSITION, P_DEFAULT, P_RANGE, P_COMMAND, P_APPEND, P_FILES,
    P_INCLUDE, P_OPTIONAL, P_FONTS, P_DISK, P_RESIDENT, P_SWAPCOLORS, P_NEWPATH,
    P_NOREQ, P_ASSIGNS, P_NOGAUGE, P_COMPRESSION, P_QUIET, P_GETTOOLTYPE,
    P_GETDEFAULTTOOL, P_GETSTACK, P_SETPOSITION, P_GETPOSITION, P_DELOPTS, P_BACK
};

/* ---- errors ----------------------------------------------------------- */

enum {
    E_NONE, E_ABORT, E_MEM, E_SCRIPT, E_DOS, E_ARGS,    /* visible to (trap) */
    E_EXIT, E_ABORTSTMT, E_RETRACE                      /* internal unwinding */
};

typedef struct Frame { struct Frame *prev; jmp_buf jb; void *tmpMark; int depth; } Frame;

/* ---- globals ---------------------------------------------------------- */

enum { NOVICE, AVERAGE, EXPERT };

struct Globals {
    Frame *frame;               /* innermost error handler */
    int err;
    LONG errLine;
    char errMsg[1024];
    LONG line;                  /* line being executed */
    int depth;                  /* evaluator nesting */
    UBYTE *stackLow;            /* scripts may not nest beyond this */

    PNode *program, *onerror;
    BOOL hasWelcome;            /* script contains (welcome) */
    BOOL welcomed;
    BOOL quiet;                 /* (exit (quiet)) */
    BOOL reboot;
    char *exitText;

    Symbol *sPretend, *sLevel, *sErrMsg, *sSpecial, *sIoErr, *sEachName,
           *sEachType, *sDest, *sApp, *sIcon, *sLang, *sExecDir, *sAbort;

    int minUser, defUser;
    BOOL noPretend, noLog, noPrint;
    char logName[PATHLEN];
    char scriptName[PATHLEN];
    LONG percent;               /* (complete), -1 if unset */
    BOOL fromCLI;
};
extern struct Globals G;

/* ---- mem.c ------------------------------------------------------------ */
void *tmpAlloc(ULONG size);                 /* freed when the statement ends */
char *tmpStr(const char *s);
char *tmpStrN(const char *s, LONG n);
char *tfmt(const char *fmt, ...);           /* %s %ld %lx %lc, temporary */
char *formatLongs(const char *fmt, const LONG *args, int n);
void *tmpMark(void);
const char *tmpFree(void *mark, const char *keep);  /* returns the new place of keep */
void *xmalloc(ULONG size);                  /* permanent */
char *xstrdup(const char *s);

void fail(int type, const char *fmt, ...) NORETURN;
void failDos(const char *fmt, ...) NORETURN;    /* uses IoErr() */
void rethrow(void) NORETURN;

/* ---- parse.c ---------------------------------------------------------- */
Symbol *intern(const char *name);
PNode *parseScript(char *text, LONG len);

/* ---- eval.c ----------------------------------------------------------- */
Value eval(PNode *n);
Value evalSeq(PNode *n);
Value num(LONG n);
Value str(const char *s);                   /* s must be temporary or static */
Value nil(void);
LONG toNum(Value v);
const char *toStr(Value v);
BOOL isTrue(Value v);
void setSym(Symbol *s, Value v);
void setSymStr(Symbol *s, const char *t);
void setSymNum(Symbol *s, LONG n);
int stricmpLatin(const char *a, const char *b);

Param *param(Args *a, int id);
const char *paramStr(Args *a, int id);      /* all strings joined; NULL if absent */
LONG argNum(Args *a, int i);
const char *argStr(Args *a, int i);
const char *joinArgs(Value *v, int n, const char *sep);
BOOL pretending(Args *a);                   /* pretend mode and no (safe) */
int userLevel(void);
BOOL needConfirm(Args *a);
void initSymbols(void);

/* ---- function tables --------------------------------------------------- */
extern const Builtin coreFuncs[], dosFuncs[], fileFuncs[], askFuncs[], sysFuncs[];

/* ---- gui.c ------------------------------------------------------------ */
enum { PG_TEXT, PG_BOOL, PG_CHOICE, PG_OPTIONS, PG_STRING, PG_NUMBER,
       PG_DIR, PG_FILE, PG_OPTLIST };
enum { R_OK = 1, R_NO, R_ABORT, R_BACK, R_HELP, R_ABOUT, R_DISK, R_PARENT, R_DRIVES, R_MAKE };

typedef struct Page {
    int kind;
    const char *title;          /* bold heading, may be NULL */
    const char *text;
    const char *help;           /* NULL: no help button */
    const char *ok, *no;        /* button texts; no may be NULL */
    BOOL canAbort, back, about, waitDisk;
    /* choices */
    const char **labels; int nlabels;
    ULONG disabled;             /* bit mask of ghosted radio buttons */
    ULONG mask;                 /* PG_CHOICE: index, PG_OPTIONS: bits */
    UBYTE *sel;                 /* PG_OPTLIST: one flag per label */
    /* second radio group (setup page) */
    const char *title2;
    const char **labels2; int nlabels2; ULONG mask2, disabled2;
    /* entry */
    LONG number, min, max; BOOL ranged;
    char buf[PATHLEN];          /* PG_STRING, PG_DIR, PG_FILE */
    BOOL showDrives;
} Page;

BOOL guiOpen(void);
void guiClose(void);
int guiPage(Page *p);           /* R_OK/R_NO/R_BACK; throws E_ABORT */
int guiMessage(const char *title, const char *text, const char *ok, const char *no);
void guiTitle(void);
void guiWorking(const char *text);
void guiProgressStart(const char *text, BOOL gauge);
void guiProgress(const char *file, ULONG done, ULONG total);
void guiProgressEnd(void);
void guiProgressDrop(void);
void guiPoll(void);             /* handle ESC/abort while busy */
BOOL guiWantAbort(void);        /* same, but returns instead of throwing */
void guiSize(LONG *w, LONG *h, LONG *left, LONG *top, LONG *right, LONG *bottom,
             LONG *sw, LONG *sh, LONG *sd);
void fatalRequest(const char *text);

/* ---- log.c ------------------------------------------------------------ */
enum { LOG_NONE, LOG_FILE, LOG_PRINTER };
void logOpen(int where);
void logf_(const char *fmt, ...);
const char *logClose(void);     /* final location or NULL */

/* ---- strings.c -------------------------------------------------------- */
const char *S(int id);
void openCatalog(const char *language);
void closeCatalog(void);

/* ---- files.c ---------------------------------------------------------- */
LONG pathType(const char *path);            /* 0 none, 1 file, 2 directory */
BOOL makePath(const char *path, BOOL icon);
BOOL volumeMounted(const char *name, ULONG flags);
char *tmpPattern(const char *p, LONG *wild);
char *tmpAddPart(const char *dir, const char *file);
char *readFile(const char *name, LONG *len);    /* AllocVec'ed or NULL */
int dirCompare(const char *a, const char *b);
void askNewDrawer(char *path);

/* Replacing a file so that the old one survives a failure: write to what
 * swapOpen() returns, close it and tell swapEnd() whether that went well.
 * swapEnd() must also be called if swapOpen() returned 0. */
typedef struct { BPTR dir, old; LONG prot; const char *name; BOOL made; char real[108], note[80]; } Swap;
BPTR swapOpen(Swap *s, const char *to, LONG size);
BOOL swapEnd(Swap *s, BOOL ok);             /* FALSE leaves IoErr() set */

/* ---- main.c ----------------------------------------------------------- */
void doWelcome(const char *text);

#endif
