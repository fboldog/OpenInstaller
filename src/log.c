/* Installation log.  SPDX-License-Identifier: MIT */
#include "installer.h"

static BPTR file;
static char path[PATHLEN];
static BOOL toFile, move;

void logOpen(int where)
{
    if (file || where == LOG_NONE) return;
    if (where == LOG_PRINTER) { file = Open("PRT:", MODE_NEWFILE); return; }
    /* A relative name goes to T: first and to @default-dest at the end. */
    move = !strchr(G.logName, ':');
    if (move) { strcpy(path, "T:"); AddPart(path, FilePart(G.logName), PATHLEN); }
    else strcpy(path, G.logName);
    file = Open(path, MODE_NEWFILE);
    toFile = file != 0;
}

void logf_(const char *fmt, ...)
{
    LONG a[4];
    int i, n = 0;
    const char *p, *t;
    void *mark = tmpMark();
    va_list va;
    LONG io;
    if (!file) return;
    io = IoErr();
    for (p = fmt; *p; p++) if (*p == '%') { if (p[1] == '%') p++; else if (n < 4) n++; }
    va_start(va, fmt);
    for (i = 0; i < n; i++) a[i] = va_arg(va, LONG);
    va_end(va);
    t = formatLongs(fmt, a, n);
    if (toNum(G.sPretend->v)) FPuts(file, (STRPTR)S(MSG_LOG_PRETEND));
    FPuts(file, (STRPTR)t);
    FPutC(file, '\n');
    tmpFree(mark, NULL);
    SetIoErr(io);
}

/* Close the log and move it where the application went. */
const char *logClose(void)
{
    const char *dest = toStr(G.sDest->v);
    char *to;
    static char buf[4096];
    BPTR in, out;
    LONG n;
    BOOL ok;
    if (!file) return NULL;
    Close(file);
    file = 0;
    if (!toFile) return NULL;
    if (!move) return path;
    if (!*dest || pathType(dest) != 2) return path;
    to = tmpAddPart(dest, G.logName);
    if (!(in = Open(path, MODE_OLDFILE))) return path;
    if (!(out = Open(to, MODE_NEWFILE))) { Close(in); return path; }
    while ((n = Read(in, buf, sizeof(buf))) > 0 && Write(out, buf, n) == n);
    ok = n == 0;
    if (!Close(out)) ok = FALSE;
    Close(in);
    if (!ok) { DeleteFile(to); return path; }
    DeleteFile(path);
    return to;
}
