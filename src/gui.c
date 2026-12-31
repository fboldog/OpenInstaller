/* User interface: one Intuition window, GadTools gadgets, screen font.
 *
 * Every question is a Page.  A page is rebuilt from its Page structure, which
 * also receives the user's input, so help or abort requesters can take over
 * the window and hand it back without losing anything.
 * SPDX-License-Identifier: MIT */
#include "installer.h"

#define PAD 6
#define LEAD (fh + 1)                   /* line pitch of running text */

static struct Window *win;
static struct Screen *scr;
static struct DrawInfo *dri;
static APTR vi;
static struct TextFont *font, *ownFont;
static struct TextAttr *attr;
static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
static struct Gadget *glist;
static UBYTE cw[256];                   /* character widths */
static WORD fh, fw, ix, iy, iw, ih;     /* font and inner window metrics */
static char titleBuf[200];

/* gadget ids; buttons use their R_xxx value */
enum { G_LIST = 100, G_MX, G_MX2, G_STR, G_CHECK = 200 };

/* ---- text layout ----------------------------------------------------------- */

typedef struct { const char *s; WORD len, w; } Line;

static LONG textW(const char *s, LONG n)
{
    LONG w = 0;
    while (n-- > 0) w += cw[(UBYTE)*s++];
    return w;
}

/* Word wrap.  Newlines break, hard spaces do not, and a quoted section is
 * kept together when it is short enough. */
static Line *wrap(const char *text, WORD width, int *count)
{
    int max = 16, n = 0;
    Line *l = tmpAlloc(max * sizeof(Line));
    const char *p = text;
    while (*p) {
        const char *start = p, *brk = NULL, *end, *q = NULL;
        LONG w = 0;
        for (;; p++) {
            if (!*p || *p == '\n') { end = p; if (*p) p++; break; }
            if (*p == '"') {
                if (q == p) q = NULL;
                else if (!q) {
                    const char *e = p + 1;
                    while (*e && *e != '"' && *e != '\n' && e - p < 48) e++;
                    if (*e == '"' && textW(p, e - p + 1) <= width) q = e;
                }
            }
            if ((*p == ' ' || *p == '\t') && !q) brk = p;
            w += cw[(UBYTE)*p];
            if (w > width && p > start && *p != ' ') {
                if (brk && brk > start) { end = brk; p = brk + 1; }
                else end = p;
                break;
            }
        }
        while (end > start && end[-1] == ' ') end--;
        if (n == max) {
            Line *m = tmpAlloc(max * 2 * sizeof(Line));
            memcpy(m, l, max * sizeof(Line));
            l = m;
            max *= 2;
        }
        l[n].s = start;
        l[n].len = end - start;
        l[n++].w = textW(start, end - start);
    }
    while (n && !l[n - 1].len) n--;
    *count = n;
    return l;
}

static void drawAt(const char *s, WORD len, WORD x, WORD y, int pen, BOOL bold)
{
    struct RastPort *rp = win->RPort;
    if (len <= 0) return;
    SetAPen(rp, dri->dri_Pens[pen]);
    SetDrMd(rp, JAM1);
    SetSoftStyle(rp, bold ? FSF_BOLD : FS_NORMAL, FSF_BOLD);
    Move(rp, x, y + font->tf_Baseline);
    Text(rp, (STRPTR)s, len);
    SetSoftStyle(rp, FS_NORMAL, FSF_BOLD);
}

static void centre(const char *s, WORD len, WORD y, int pen, BOOL bold)
{
    LONG w = textW(s, len);
    while (len > 0 && w > iw - 4) w -= cw[(UBYTE)s[--len]];
    drawAt(s, len, ix + (iw - w) / 2, y, pen, bold);
}

static void box(WORD x, WORD y, WORD w, WORD h, BOOL recessed)
{
    if (recessed) DrawBevelBox(win->RPort, x, y, w, h, GT_VisualInfo, vi, GTBB_Recessed, TRUE, TAG_DONE);
    else DrawBevelBox(win->RPort, x, y, w, h, GT_VisualInfo, vi, TAG_DONE);
}

/* ---- window ------------------------------------------------------------------ */

static BOOL openWindow(void)
{
    struct RastPort rp;
    LONG w, h, bl = 0, bt = 0, i;
    static const char *sample = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

    if (!(scr = LockPubScreen(NULL))) return FALSE;
    attr = scr->Font;
    for (;;) {
        InitRastPort(&rp);
        if (!(font = ownFont = OpenFont(attr))) { attr = &topaz8; if (!(font = ownFont = OpenFont(attr))) break; }
        SetFont(&rp, font);
        fh = font->tf_YSize;
        fw = (TextLength(&rp, (STRPTR)sample, 52) + 51) / 52;
        bl = scr->WBorLeft + scr->WBorRight;
        bt = scr->WBorTop + scr->Font->ta_YSize + 1 + scr->WBorBottom;
        /* a huge screen font falls back to topaz 8 */
        if (attr == &topaz8 || (54 * fw + 16 + bl <= scr->Width &&
                                18 * fh + 24 + bt + scr->BarHeight + 1 <= scr->Height)) break;
        CloseFont(font);
        attr = &topaz8;
    }
    if (!font) return FALSE;
    for (i = 0; i < 256; i++) { UBYTE c = i; cw[i] = i == '\n' ? 0 : TextLength(&rp, &c, 1); }

    w = 62 * fw + 2 * PAD;
    h = 20 * fh + 40;
    if (w > scr->Width - bl) w = scr->Width - bl;
    if (h > scr->Height - scr->BarHeight - 1 - bt) h = scr->Height - scr->BarHeight - 1 - bt;
    if (!(vi = GetVisualInfo(scr, TAG_DONE)) || !(dri = GetScreenDrawInfo(scr))) return FALSE;
    win = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)scr, WA_Title, (ULONG)"Installer",
        WA_InnerWidth, w, WA_InnerHeight, h,
        WA_Left, (scr->Width - w - bl) / 2,
        WA_Top, scr->BarHeight + 1 + (scr->Height - scr->BarHeight - 1 - h - bt) / 2,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Activate, TRUE,
        WA_SmartRefresh, TRUE, WA_AutoAdjust, TRUE,
        WA_IDCMP, IDCMP_REFRESHWINDOW | IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | IDCMP_RAWKEY |
                  IDCMP_DISKINSERTED | BUTTONIDCMP | LISTVIEWIDCMP | MXIDCMP | CHECKBOXIDCMP | STRINGIDCMP,
        TAG_DONE);
    if (!win) return FALSE;
    SetFont(win->RPort, font);
    ix = win->BorderLeft;
    iy = win->BorderTop;
    iw = win->Width - win->BorderLeft - win->BorderRight;
    ih = win->Height - win->BorderTop - win->BorderBottom;
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = win;
    guiTitle();
    return TRUE;
}

BOOL guiOpen(void)
{
    if (win) return TRUE;
    if (openWindow()) return TRUE;
    guiClose();                                 /* release what we did get */
    return FALSE;
}

static void removeGadgets(void)
{
    if (glist) {
        if (win) RemoveGList(win, glist, -1);
        FreeGadgets(glist);
        glist = NULL;
    }
}

static void freeEntries(void);

void guiClose(void)
{
    removeGadgets();
    freeEntries();
    if (win) {
        ((struct Process *)FindTask(NULL))->pr_WindowPtr = NULL;
        CloseWindow(win);
        win = NULL;
    }
    if (dri) { FreeScreenDrawInfo(scr, dri); dri = NULL; }
    if (vi) { FreeVisualInfo(vi); vi = NULL; }
    if (ownFont) { CloseFont(ownFont); ownFont = font = NULL; }
    if (scr) { UnlockPubScreen(NULL, scr); scr = NULL; }
}

static void clearPage(void)
{
    removeGadgets();
    SetAPen(win->RPort, dri->dri_Pens[BACKGROUNDPEN]);
    SetDrMd(win->RPort, JAM1);
    RectFill(win->RPort, ix, iy, ix + iw - 1, iy + ih - 1);
}

void guiTitle(void)
{
    const char *app = toStr(G.sApp->v), *t;
    if (!*app) app = (char *)FilePart((STRPTR)G.scriptName);
    if (G.percent >= 0) t = tfmt(S(MSG_TITLE_PERCENT), app, G.percent);
    else t = tfmt(S(MSG_TITLE), app);
    strncpy(titleBuf, t, sizeof(titleBuf) - 1);
    if (win) SetWindowTitles(win, titleBuf, (STRPTR)-1);
}

void guiSize(LONG *w, LONG *h, LONG *l, LONG *t, LONG *r, LONG *b, LONG *sw, LONG *sh, LONG *sd)
{
    *w = iw; *h = ih;
    *l = win ? win->BorderLeft : 0; *t = win ? win->BorderTop : 0;
    *r = win ? win->BorderRight : 0; *b = win ? win->BorderBottom : 0;
    *sw = scr ? scr->Width : 0; *sh = scr ? scr->Height : 0;
    *sd = dri ? dri->dri_Depth : 1;
}

/* Works without our window, for errors during startup. */
void fatalRequest(const char *text)
{
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"Installer", (STRPTR)"%s", (STRPTR)"OK" };
    ULONG arg = (ULONG)text;
    if (IntuitionBase) EasyRequestArgs(win, &es, NULL, &arg);
}

/* ---- gadget construction --------------------------------------------------------- */

static struct Gadget *ctx;              /* last created gadget */

static struct Gadget *gad(ULONG kind, int id, const char *label, ULONG place,
                          WORD x, WORD y, WORD w, WORD h, ULONG tag, ...)
{
    struct NewGadget ng;
    memset(&ng, 0, sizeof(ng));
    ng.ng_LeftEdge = x; ng.ng_TopEdge = y; ng.ng_Width = w; ng.ng_Height = h;
    ng.ng_GadgetText = (STRPTR)label;
    ng.ng_TextAttr = attr;
    ng.ng_GadgetID = id;
    ng.ng_Flags = place;
    ng.ng_VisualInfo = vi;
    ctx = CreateGadgetA(kind, ctx, &ng, (struct TagItem *)&tag);
    return ctx;
}

static void newList(struct List *l)
{
    l->lh_Head = (struct Node *)&l->lh_Tail;
    l->lh_Tail = NULL;
    l->lh_TailPred = (struct Node *)&l->lh_Head;
}

static struct List *makeList(const char **s, int n)
{
    struct List *l = tmpAlloc(sizeof(*l));
    struct Node *nd = tmpAlloc((n + 1) * sizeof(*nd));
    int i;
    newList(l);
    for (i = 0; i < n; i++) {
        nd[i].ln_Name = (char *)s[i];
        nd[i].ln_Type = 0;
        nd[i].ln_Pri = 0;
        AddTail(l, &nd[i]);
    }
    return l;
}

/* A row of equally wide buttons. */
typedef struct { const char *label; int id; } Button;
static WORD btnH(void) { return fh + 5; }

static void buttonRow(Button *b, int n, WORD y)
{
    int i;
    WORD w, x;
    if (!n) return;
    w = (iw - 2 * PAD - (n - 1) * 4) / n;
    if (n == 1 && w > iw / 2) w = iw / 2;
    x = ix + (iw - n * w - (n - 1) * 4) / 2;
    for (i = 0; i < n; i++, x += w + 4)
        gad(BUTTON_KIND, b[i].id, b[i].label, PLACETEXT_IN, x, y, w, btnH(), TAG_DONE);
}

/* Text in a region: centred if it fits, else in a scrolling list. */
static WORD showText(const char *text, WORD y, WORD h, BOOL middle)
{
    int n, i;
    Line *l;
    if (!text || !*text || h < fh) return y;
    l = wrap(text, iw - 2 * PAD, &n);
    if (n * LEAD <= h) {
        if (middle) y += (h - n * LEAD) / 2;
        for (i = 0; i < n; i++, y += LEAD)
            drawAt(l[i].s, l[i].len, ix + (iw - l[i].w) / 2, y, TEXTPEN, FALSE);
        return y;
    }
    {
        const char **s;
        l = wrap(text, iw - 2 * PAD - 18 - 10, &n);
        s = tmpAlloc((n + 1) * sizeof(char *));
        for (i = 0; i < n; i++) s[i] = tmpStrN(l[i].s, l[i].len);
        gad(LISTVIEW_KIND, 0, NULL, 0, ix + PAD, y, iw - 2 * PAD, h,
            GTLV_Labels, (ULONG)makeList(s, n), GTLV_ReadOnly, TRUE, GTLV_ScrollWidth, 18, LAYOUTA_Spacing, 1, TAG_DONE);
        return y + h;
    }
}

static WORD textHeight(const char *text)
{
    int n = 0;
    if (text && *text) wrap(text, iw - 2 * PAD, &n);
    return n * LEAD;
}

/* ---- directory listing for askdir/askfile ------------------------------------------ */

typedef struct Entry { struct Node n; struct Entry *next; char dir, name[1]; } Entry;
static struct List entries;
static Entry *entryChain;

static void freeEntries(void)
{
    Entry *e;
    while ((e = entryChain)) { entryChain = e->next; free(e); }
    newList(&entries);
}

static void addEntry(const char *name, BOOL dir, const char *mark)
{
    struct Node *p, *prev = NULL;
    LONG n = strlen(name);
    Entry *e = malloc(sizeof(*e) + 2 * n + 16);
    if (!e) return;
    e->dir = dir;
    strcpy(e->name, name);
    e->n.ln_Name = e->name + n + 1;
    strcpy(e->n.ln_Name, mark);
    strcat(e->n.ln_Name, name);
    e->next = entryChain;
    entryChain = e;
    for (p = entries.lh_Head; p->ln_Succ; p = p->ln_Succ) {
        Entry *o = (Entry *)p;
        if (dir > o->dir || (dir == o->dir && dirCompare(name, o->name) < 0)) break;
        prev = p;
    }
    if (prev) Insert(&entries, &e->n, prev);
    else AddHead(&entries, &e->n);
}

static void loadDrives(void)
{
    static const struct { ULONG f; const char *mark; } t[2] = { { LDF_VOLUMES, "" }, { LDF_ASSIGNS, "  " } };
    int i;
    freeEntries();
    for (i = 0; i < 2; i++) {
        struct DosList *d = LockDosList(t[i].f | LDF_READ);
        while ((d = NextDosEntry(d, t[i].f))) {
            char n[64];
            UBYTE *b = BADDR(d->dol_Name);
            int l = b[0] < 60 ? b[0] : 60;
            if (d->dol_Type == DLT_VOLUME && !d->dol_Task) continue;    /* not inserted */
            memcpy(n, b + 1, l);
            strcpy(n + l, ":");
            addEntry(n, i ? 1 : 2, t[i].mark);
        }
        UnLockDosList(t[i].f | LDF_READ);
    }
}

static BOOL loadDir(const char *dir, BOOL files)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l;
    BOOL ok = FALSE;
    freeEntries();
    if (!fib) return FALSE;
    if ((l = Lock((STRPTR)dir, SHARED_LOCK))) {
        if (Examine(l, fib) && fib->fib_DirEntryType > 0) {
            ok = TRUE;
            while (ExNext(l, fib)) {
                BOOL d = fib->fib_DirEntryType > 0;
                LONG n = strlen(fib->fib_FileName);
                if (!d && !files) continue;
                if (!d && n > 5 && !stricmpLatin(fib->fib_FileName + n - 5, ".info")) continue;
                addEntry(fib->fib_FileName, d, d ? S(MSG_DIRMARK) : files ? "      " : "");
            }
        }
        UnLock(l);
    }
    FreeDosObject(DOS_FIB, fib);
    return ok;
}

/* Remove the last component; FALSE when already at the root. */
static BOOL parentOf(char *path)
{
    char *p;
    LONG n = strlen(path);
    if (n && path[n - 1] == '/') path[n - 1] = 0;
    p = (char *)PathPart(path);
    if (!*path || !*p) return FALSE;
    *p = 0;
    return TRUE;
}

/* The directory shown for the path being edited. */
static void browse(Page *p, char *dir)
{
    if (p->showDrives) { loadDrives(); *dir = 0; return; }
    strcpy(dir, p->buf);
    while (!loadDir(dir, p->kind == PG_FILE))
        if (!parentOf(dir)) { loadDrives(); *dir = 0; p->showDrives = TRUE; return; }
}

static struct { BOOL on, gauge; const char *text; char file[108]; WORD y; LONG pct; } prog;
static void drawProgress(void);

/* ---- pages ------------------------------------------------------------------------------ */

static int visible(const char **labels, int n, ULONG hidden, const char **out, int *map)
{
    int i, k = 0;
    for (i = 0; i < n && i < 32; i++) {
        const char *s = labels[i];
        if (!strncmp(s, "\033[2p", 4)) s += 4;          /* "proportional" escape */
        if (!strncmp(s, "\2332p", 3)) s += 3;
        if (!*s || (hidden & (1UL << i))) continue;
        out[k] = s;
        map[k++] = i;
    }
    out[k] = NULL;
    return k;
}

static WORD labelsWidth(const char **l, int n)
{
    LONG w = 0, x;
    int i;
    for (i = 0; i < n; i++) if ((x = textW(l[i], strlen(l[i]))) > w) w = x;
    return w;
}

typedef struct {
    const char *vis[2][33];
    int map[2][33], nvis[2];
    struct Gadget *list, *string;
    char dir[PATHLEN];
    char **toggles;             /* mutable "[x] label" strings */
    struct List *toggleList;
} State;

/* Radio buttons in a bevelled box; returns the height used. */
static WORD radio(Page *p, State *s, int g, WORD y)
{
    WORD mh = fh > 9 ? fh : 9, mw = mh * 17 / 9, sp = mh + 1 - fh, w, h;
    int i, sel = 0, n = s->nvis[g];
    ULONG mask = g ? p->mask2 : p->mask;
    if (sp < 2) sp = 2;
    h = n * (fh + sp) + 8;
    w = mw + 8 + labelsWidth(s->vis[g], n);
    if (w > iw - 4 * PAD) w = iw - 4 * PAD;
    for (i = 0; i < n; i++) if (s->map[g][i] == mask) sel = i;
    if (g) p->mask2 = s->map[g][sel]; else p->mask = s->map[g][sel];
    box(ix + PAD, y, iw - 2 * PAD, h, TRUE);
    gad(MX_KIND, g ? G_MX2 : G_MX, NULL, PLACETEXT_RIGHT, ix + (iw - w) / 2, y + 5, mw, mh,
        GTMX_Labels, (ULONG)s->vis[g], GTMX_Active, sel, GTMX_Spacing, sp, GTMX_Scaled, TRUE, TAG_DONE);
    return h;
}

static WORD radioHeight(int n)
{
    WORD mh = fh > 9 ? fh : 9, sp = mh + 1 - fh;
    return n * (fh + (sp < 2 ? 2 : sp)) + 8;
}

static WORD checkRow(void) { return (fh > 11 ? fh : 11) + 2; }

static void buildToggles(Page *p, State *s)
{
    int i, n = p->kind == PG_OPTLIST ? p->nlabels : s->nvis[0];
    s->toggles = tmpAlloc((n + 1) * sizeof(char *));
    for (i = 0; i < n; i++) {
        BOOL on = p->kind == PG_OPTLIST ? p->sel[i] : (p->mask >> s->map[0][i]) & 1;
        s->toggles[i] = tfmt("[%lc] %s", on ? 'x' : ' ', p->kind == PG_OPTLIST ? p->labels[i] : s->vis[0][i]);
    }
    s->toggleList = makeList((const char **)s->toggles, n);
}

static void build(Page *p, State *s)
{
    WORD y = iy + 4, bottom, avail, th, need, wy, wh;
    Button b[4];
    int n, n2, i;
    const char *abort = toStr(G.sAbort->v);

    clearPage();
    s->list = s->string = NULL;
    ctx = CreateContext(&glist);

    /* buttons, from the bottom up */
    n2 = 0;
    if (p->about) { b[n2].label = S(MSG_ABOUT); b[n2++].id = R_ABOUT; }
    if (p->help) { b[n2].label = S(MSG_HELP); b[n2++].id = R_HELP; }
    if (p->canAbort) { b[n2].label = *abort ? abort : S(MSG_ABORT); b[n2++].id = R_ABORT; }
    bottom = iy + ih - 4;
    if (n2) { bottom -= btnH(); buttonRow(b, n2, bottom); bottom -= 3; }
    n = 0;
    b[n].label = p->ok; b[n++].id = R_OK;
    if (p->no) { b[n].label = p->no; b[n++].id = R_NO; }
    if (p->back) { b[n].label = S(MSG_BACK); b[n++].id = R_BACK; }
    bottom -= btnH();
    buttonRow(b, n, bottom);
    bottom -= 4;

    if (p->title && p->kind != PG_CHOICE) { centre(p->title, strlen(p->title), y, HIGHLIGHTTEXTPEN, TRUE); y += fh + 4; }
    avail = bottom - y;
    th = textHeight(p->text);

    /* what the page's own gadgets need at least */
    switch (p->kind) {
    case PG_CHOICE:
        need = radioHeight(s->nvis[0]) + (p->title ? fh + 4 : 0);
        if (p->nlabels2) need += radioHeight(s->nvis[1]) + fh + 8;
        break;
    case PG_OPTIONS: need = s->nvis[0] * checkRow() + 8; break;
    case PG_OPTLIST: need = 5 * fh + 4; break;
    case PG_STRING: need = fh + 6; break;
    case PG_NUMBER: need = 2 * fh + 10; break;
    case PG_DIR: case PG_FILE: need = 5 * fh + 4 + fh + 9 + btnH() + 3; break;
    default: need = 0;
    }
    if (!need) { showText(p->text, y, avail, TRUE); goto add; }
    need += 4;

    /* the text gives way to the gadgets, but keeps four lines */
    if (th > avail - need) {
        WORD keep = avail - 4 * LEAD;
        BOOL list = p->kind == PG_OPTIONS || (p->kind == PG_CHOICE && !p->nlabels2);
        if (list && need > keep) need = keep;
        th = avail - need;
    }
    showText(p->text, y, th, FALSE);
    wy = y + th + 4;
    wh = bottom - wy;

    switch (p->kind) {
    case PG_CHOICE:
        n = radioHeight(s->nvis[0]) + (p->title ? fh + 4 : 0);
        if (p->nlabels2) {
            n2 = n + radioHeight(s->nvis[1]) + fh + 8;
            if (wh > n2) wy += (wh - n2) / 2;
        } else if (n > wh) {                    /* too many: a list instead */
            int sel = 0;
            for (i = 0; i < s->nvis[0]; i++) if (s->map[0][i] == p->mask) sel = i;
            p->mask = s->map[0][sel];
            s->list = gad(LISTVIEW_KIND, G_LIST, NULL, 0, ix + PAD, wy, iw - 2 * PAD, wh,
                GTLV_Labels, (ULONG)makeList(s->vis[0], s->nvis[0]), GTLV_ShowSelected, 0,
                GTLV_Selected, sel, GTLV_MakeVisible, sel, GTLV_ScrollWidth, 18, LAYOUTA_Spacing, 1, TAG_DONE);
            break;
        } else wy += (wh - n) / 2;
        if (p->title) { centre(p->title, strlen(p->title), wy, HIGHLIGHTTEXTPEN, TRUE); wy += fh + 4; }
        wy += radio(p, s, 0, wy);
        if (p->nlabels2) {
            wy += 4;
            centre(p->title2, strlen(p->title2), wy, HIGHLIGHTTEXTPEN, TRUE);
            radio(p, s, 1, wy + fh + 4);
        }
        break;
    case PG_OPTIONS:
        n = s->nvis[0] * checkRow() + 8;
        if (n <= wh) {
            WORD ch = checkRow() - 2, cwid = ch * 26 / 11, w = cwid + 8 + labelsWidth(s->vis[0], s->nvis[0]);
            if (w > iw - 4 * PAD) w = iw - 4 * PAD;
            wy += (wh - n) / 2;
            box(ix + PAD, wy, iw - 2 * PAD, n, TRUE);
            for (i = 0; i < s->nvis[0]; i++)
                gad(CHECKBOX_KIND, G_CHECK + i, s->vis[0][i], PLACETEXT_RIGHT, ix + (iw - w) / 2,
                    wy + 5 + i * checkRow(), cwid, ch,
                    GTCB_Checked, (p->mask >> s->map[0][i]) & 1, GTCB_Scaled, TRUE, TAG_DONE);
            break;
        }
        /* fall through */
    case PG_OPTLIST:
        buildToggles(p, s);
        s->list = gad(LISTVIEW_KIND, G_LIST, NULL, 0, ix + PAD, wy, iw - 2 * PAD, wh,
            GTLV_Labels, (ULONG)s->toggleList, GTLV_ScrollWidth, 18, LAYOUTA_Spacing, 1, TAG_DONE);
        break;
    case PG_STRING:
        s->string = gad(STRING_KIND, G_STR, NULL, 0, ix + PAD, wy + (wh - fh - 6) / 2, iw - 2 * PAD, fh + 6,
            GTST_String, (ULONG)p->buf, GTST_MaxChars, 255, TAG_DONE);
        break;
    case PG_NUMBER: {
        WORD w = 14 * fw;
        wy += (wh - 2 * fh - 10) / 2;
        s->string = gad(INTEGER_KIND, G_STR, NULL, 0, ix + (iw - w) / 2, wy, w, fh + 6,
            GTIN_Number, p->number, GTIN_MaxChars, 11, TAG_DONE);
        if (p->ranged) {
            const char *r = tfmt(S(MSG_RANGE), p->min, p->max);
            centre(r, strlen(r), wy + fh + 10, TEXTPEN, FALSE);
        }
        break;
    }
    case PG_DIR: case PG_FILE: {
        WORD by = bottom - btnH();
        n = 0;
        b[n].label = S(MSG_PARENT); b[n++].id = R_PARENT;
        b[n].label = S(MSG_DRIVES); b[n++].id = R_DRIVES;
        if (p->kind == PG_DIR) { b[n].label = S(MSG_MAKEDRAWER); b[n++].id = R_MAKE; }
        buttonRow(b, n, by);
        by -= fh + 6 + 3;
        s->string = gad(STRING_KIND, G_STR, NULL, 0, ix + PAD, by, iw - 2 * PAD, fh + 6,
            GTST_String, (ULONG)p->buf, GTST_MaxChars, 255, TAG_DONE);
        browse(p, s->dir);
        s->list = gad(LISTVIEW_KIND, G_LIST, NULL, 0, ix + PAD, wy, iw - 2 * PAD, by - wy - 3,
            GTLV_Labels, (ULONG)&entries, GTLV_ScrollWidth, 18, LAYOUTA_Spacing, 1, TAG_DONE);
        break;
    }
    }
add:
    if (!ctx) { removeGadgets(); fail(E_MEM, "%s", S(MSG_NOMEM)); }
    AddGList(win, glist, ~0, -1, NULL);
    RefreshGList(glist, win, NULL, -1);
    GT_RefreshWindow(win, NULL);
    if (s->string && p->kind != PG_DIR && p->kind != PG_FILE) {
        struct StringInfo *si = s->string->SpecialInfo;
        si->BufferPos = strlen(si->Buffer);
        ActivateGadget(s->string, win, NULL);
    }
}

/* Move what the user has typed into the Page. */
static void harvest(Page *p, State *s)
{
    struct StringInfo *si;
    if (!s->string) return;
    si = s->string->SpecialInfo;
    if (p->kind == PG_NUMBER) p->number = si->LongInt;
    else strcpy(p->buf, si->Buffer);
}

static void setPath(Page *p, State *s)
{
    GT_SetGadgetAttrs(s->list, win, NULL, GTLV_Labels, ~0, TAG_DONE);
    browse(p, s->dir);
    GT_SetGadgetAttrs(s->list, win, NULL, GTLV_Labels, (ULONG)&entries, GTLV_Top, 0, TAG_DONE);
    GT_SetGadgetAttrs(s->string, win, NULL, GTST_String, (ULONG)p->buf, TAG_DONE);
}

static BOOL confirmAbort(void)
{
    Page q;
    memset(&q, 0, sizeof(q));
    q.kind = PG_TEXT;
    q.title = S(MSG_CONFIRM_TITLE);
    q.text = S(MSG_ABORT_CONFIRM);
    q.ok = S(MSG_YES);
    q.no = S(MSG_NO);
    return guiPage(&q) == R_OK;
}

static void listClick(Page *p, State *s, UWORD code)
{
    if (p->kind == PG_CHOICE) { if (code < s->nvis[0]) p->mask = s->map[0][code]; }
    else if (p->kind == PG_DIR || p->kind == PG_FILE) {
        struct Node *n = entries.lh_Head;
        Entry *e;
        while (code-- && n->ln_Succ) n = n->ln_Succ;
        if (!n->ln_Succ) return;
        e = (Entry *)n;
        if (p->showDrives) strcpy(p->buf, e->name);
        else {
            if (strlen(s->dir) + strlen(e->name) + 2 >= 255) { DisplayBeep(NULL); return; }
            strcpy(p->buf, s->dir);
            AddPart(p->buf, e->name, PATHLEN);
        }
        if (e->dir || p->showDrives) { p->showDrives = FALSE; setPath(p, s); }
        else GT_SetGadgetAttrs(s->string, win, NULL, GTST_String, (ULONG)p->buf, TAG_DONE);
    } else {
        LONG top = 0;
        BOOL on;
        if (code >= (p->kind == PG_OPTLIST ? p->nlabels : s->nvis[0])) return;
        if (p->kind == PG_OPTLIST) on = p->sel[code] = !p->sel[code];
        else { p->mask ^= 1UL << s->map[0][code]; on = (p->mask >> s->map[0][code]) & 1; }
        s->toggles[code][1] = on ? 'x' : ' ';
        GT_GetGadgetAttrs(s->list, win, NULL, GTLV_Top, (ULONG)&top, TAG_DONE);
        GT_SetGadgetAttrs(s->list, win, NULL, GTLV_Labels, (ULONG)s->toggleList, GTLV_Top, top, TAG_DONE);
    }
}

int guiPage(Page *p)
{
    State s;
    int r = 0;
    void *mark = tmpMark();

    if (!guiOpen()) fail(E_MEM, "%s", S(MSG_ERR_WINDOW));
    if (!p->ok) p->ok = S(MSG_PROCEED);
    memset(&s, 0, sizeof(s));
    s.nvis[0] = p->kind == PG_CHOICE || p->kind == PG_OPTIONS ? visible(p->labels, p->nlabels, p->disabled, s.vis[0], s.map[0]) : 0;
    s.nvis[1] = visible(p->labels2, p->nlabels2, p->disabled2, s.vis[1], s.map[1]);
    if (p->kind == PG_CHOICE && !s.nvis[0]) return R_OK;
    build(p, &s);

    while (!r) {
        struct IntuiMessage *m;
        ULONG sig = Wait((1UL << win->UserPort->mp_SigBit) | SIGBREAKF_CTRL_C);
        if (sig & SIGBREAKF_CTRL_C) r = R_ABORT;
        while (!r && (m = GT_GetIMsg(win->UserPort))) {
            ULONG cl = m->Class;
            UWORD code = m->Code;
            struct Gadget *g = m->IAddress;
            GT_ReplyIMsg(m);
            switch (cl) {
            case IDCMP_REFRESHWINDOW:
                GT_BeginRefresh(win);
                GT_EndRefresh(win, TRUE);
                break;
            case IDCMP_CLOSEWINDOW: r = R_ABORT; break;
            case IDCMP_DISKINSERTED: if (p->waitDisk) r = R_DISK; break;
            case IDCMP_VANILLAKEY:
                if (code == 27) r = R_ABORT;
                else if (code == 13) r = R_OK;
                break;
            case IDCMP_RAWKEY: if (code == 0x5f && p->help) r = R_HELP; break;
            case IDCMP_GADGETDOWN: case IDCMP_GADGETUP:
                if (g->GadgetID == G_LIST) listClick(p, &s, code);
                else if (g->GadgetID == G_MX) p->mask = s.map[0][code];
                else if (g->GadgetID == G_MX2) p->mask2 = s.map[1][code];
                else if (g->GadgetID >= G_CHECK) {
                    ULONG bit = 1UL << s.map[0][g->GadgetID - G_CHECK];
                    if (g->Flags & GFLG_SELECTED) p->mask |= bit; else p->mask &= ~bit;
                } else if (g->GadgetID == G_STR) {
                    if (cl != IDCMP_GADGETUP) break;
                    harvest(p, &s);
                    if (p->kind == PG_DIR || p->kind == PG_FILE) { p->showDrives = FALSE; setPath(p, &s); }
                    else if (code != 9) r = R_OK;           /* Return, not Tab */
                } else if (g->GadgetID && cl == IDCMP_GADGETUP) r = g->GadgetID;
                break;
            }
        }
        if (!r) continue;
        harvest(p, &s);
        switch (r) {
        case R_ABORT:
            /* requesters without an abort button: closing means "no" */
            if (!p->canAbort) { r = p->no ? R_NO : R_OK; break; }
            if (confirmAbort()) { clearPage(); fail(E_ABORT, "%s", S(MSG_ERR_ABORTED)); }
            r = 0;
            break;
        case R_HELP: guiMessage(S(MSG_HELP_TITLE), p->help, S(MSG_CONTINUE), NULL); r = 0; break;
        case R_ABOUT: guiMessage(S(MSG_ABOUT_TITLE), S(MSG_ABOUT_TEXT), S(MSG_CONTINUE), NULL); r = 0; break;
        case R_PARENT:
            r = 0;
            if (p->showDrives) break;
            if (p->kind == PG_FILE) strcpy(p->buf, s.dir);
            if (!parentOf(p->buf)) p->showDrives = TRUE;
            setPath(p, &s);
            break;
        case R_DRIVES: p->showDrives = TRUE; setPath(p, &s); r = 0; break;
        case R_MAKE: askNewDrawer(p->buf); p->showDrives = FALSE; r = 0; break;
        case R_OK:
            if (p->kind == PG_NUMBER && (p->number < p->min || p->number > p->max)) {
                DisplayBeep(NULL);
                r = 0;
                break;
            }
            if ((p->kind == PG_DIR || p->kind == PG_FILE) && !*p->buf) { DisplayBeep(NULL); r = 0; }
            break;
        }
        if (!r) build(p, &s);
    }
    clearPage();
    freeEntries();
    if (prog.on) drawProgress();
    else guiWorking(NULL);
    tmpFree(mark, NULL);
    return r;
}

int guiMessage(const char *title, const char *text, const char *ok, const char *no)
{
    Page q;
    memset(&q, 0, sizeof(q));
    q.kind = PG_TEXT;
    q.title = title;
    q.text = text;
    q.ok = ok;
    q.no = no;
    return guiPage(&q);
}

/* ---- busy displays ------------------------------------------------------------------ */

void guiWorking(const char *text)
{
    static char keep[512];
    if (text) { strncpy(keep, text, sizeof(keep) - 1); }
    else *keep = 0;
    if (!win) { if (!text || !guiOpen()) return; }
    clearPage();
    centre(S(MSG_WORKING), strlen(S(MSG_WORKING)), iy + 4, HIGHLIGHTTEXTPEN, TRUE);
    if (*keep) {
        void *mark = tmpMark();
        showText(keep, iy + 2 * fh + 4, ih - 3 * fh, TRUE);
        if (glist) removeGadgets();
        tmpFree(mark, NULL);
    }
}

static void drawFile(void)
{
    WORD y = prog.y - fh - 6;
    SetAPen(win->RPort, dri->dri_Pens[BACKGROUNDPEN]);
    RectFill(win->RPort, ix + PAD, y, ix + iw - PAD - 1, y + fh - 1);
    centre(prog.file, strlen(prog.file), y, TEXTPEN, FALSE);
}

static void drawGauge(void)
{
    WORD x = ix + PAD + 2, w = iw - 2 * PAD - 4, f;
    if (prog.pct < 0) return;
    f = (LONG)w * prog.pct / 100;
    if (f > 0) {
        SetAPen(win->RPort, dri->dri_Pens[FILLPEN]);
        RectFill(win->RPort, x, prog.y + 1, x + f - 1, prog.y + fh + 2);
    }
}

static void drawProgress(void)
{
    Button b;
    const char *abort = toStr(G.sAbort->v);
    WORD bottom = iy + ih - 4 - btnH();
    clearPage();
    if ((ctx = CreateContext(&glist))) {
        b.label = *abort ? abort : S(MSG_ABORT);
        b.id = R_ABORT;
        buttonRow(&b, 1, bottom);
        prog.y = bottom - fh - 12;
        showText(prog.text, iy + 4, prog.y - fh - 10 - iy - 4, TRUE);
        AddGList(win, glist, ~0, -1, NULL);
        RefreshGList(glist, win, NULL, -1);
        GT_RefreshWindow(win, NULL);
    }
    if (prog.gauge) { box(ix + PAD, prog.y, iw - 2 * PAD, fh + 4, TRUE); drawGauge(); drawFile(); }
}

void guiProgressStart(const char *text, BOOL gauge)
{
    if (!guiOpen()) return;
    prog.on = TRUE;
    prog.gauge = gauge;
    prog.text = text;
    prog.file[0] = 0;
    prog.pct = 0;
    drawProgress();
}

void guiProgress(const char *file, ULONG done, ULONG total)
{
    LONG pct = 100;
    if (!prog.on) return;
    if (total) {
        while (total > 40000000) { total >>= 1; done >>= 1; }
        pct = done >= total ? 100 : done * 100 / total;
    }
    if (file) {
        strncpy(prog.file, (char *)FilePart((STRPTR)file), sizeof(prog.file) - 1);
        drawFile();
    }
    if (pct != prog.pct) { prog.pct = pct; drawGauge(); }
}

/* Called when an error unwinds past a running copy. */
void guiProgressDrop(void) { prog.on = FALSE; }

void guiProgressEnd(void) { prog.on = FALSE; guiWorking(NULL); }

/* TRUE if the user confirmed aborting.  Does not throw, so it may be called
 * while files are open. */
BOOL guiWantAbort(void)
{
    struct IntuiMessage *m;
    BOOL ask = (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) != 0, was = prog.on;
    if (!win) return ask;
    /* called for every pass of a loop: look before asking gadtools */
    while (win->UserPort->mp_MsgList.lh_TailPred != (struct Node *)&win->UserPort->mp_MsgList &&
           (m = GT_GetIMsg(win->UserPort))) {
        ULONG cl = m->Class;
        UWORD code = m->Code;
        struct Gadget *g = m->IAddress;
        GT_ReplyIMsg(m);
        if (cl == IDCMP_CLOSEWINDOW || (cl == IDCMP_VANILLAKEY && code == 27) ||
            (cl == IDCMP_GADGETUP && g->GadgetID == R_ABORT)) ask = TRUE;
        else if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win, TRUE); }
    }
    if (!ask) return FALSE;
    prog.on = FALSE;
    {
        Frame f;                                /* no memory for the question: abort */
        BOOL yes = TRUE;
        f.prev = G.frame;
        f.tmpMark = tmpMark();
        if (!setjmp(f.jb)) {
            G.frame = &f;
            yes = confirmAbort();
        }
        G.frame = f.prev;
        tmpFree(f.tmpMark, NULL);
        if (yes) return TRUE;
    }
    if ((prog.on = was)) drawProgress();
    return FALSE;
}

void guiPoll(void) { if (guiWantAbort()) fail(E_ABORT, "%s", S(MSG_ERR_ABORTED)); }
