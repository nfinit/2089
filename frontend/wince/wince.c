/*
 * wince.c - 2089 for Windows CE: the H/PC, 640 x 240 and the like, from
 * Windows CE 2.0 up.
 *
 * Two ways to show the game, switched with Options > Floating Window (f):
 *
 *   - Full screen (the default): the board fills the screen above the
 *     taskbar, its tiles as wide as the screen makes them (about 100 x 48
 *     pixels on a 640 x 240 screen), with a panel beside it: a command bar
 *     (Game and Options menus, ? and X), the score, the best score for the
 *     board size and the moves, a line or two about the game, and New,
 *     Size and Undo (if allowed) buttons.
 *   - A floating window: square tiles in a small captioned window, which
 *     can be dragged about over other programs (and kept on top of them,
 *     Options > Always on Top).  The score is in the caption, with ? and X.
 *
 * Play with the arrow keys (or w a s d, h j k l, 8 4 2 6), or drag the
 * stylus across the board.  A tap on the board (or Alt+tap anywhere, or
 * Space) brings up the menu.  The other keys are the terminal frontends':
 * n new game, u undo, p copy the save string, c black and white, ? help, q quit;
 * and f for the floating window.  Undo is off unless allowed (Options >
 * Allow Undo).
 *
 * The game being played, the options and the best score for each board
 * size (as save strings, as ~/.2089 keeps them) are kept in the registry,
 * under HKEY_CURRENT_USER\Software\2089, so 2089 carries on where it left
 * off.  Save strings go to and from other 2089s through the clipboard.
 *
 * Windows CE 2.0 has a subset of Win32, and Unicode only.  This uses
 * nothing outside the subset: no TextOut (DrawTextW), no lines (FillRect),
 * no C library.  make wince-check compiles it against desktop Win32
 * headers with mingw-w64; the build itself is VC++ with the Windows CE
 * Toolkit (2089.dsp).
 *
 * Author: Claude Opus 5.5 (claude-opus-5-5), November 2026.
 * MIT License; see LICENSE.
 */

#include <windows.h>
#include <commctrl.h>
#include "2089.h"
#include "resource.h"

/* Not every CE SDK's headers have these. */
#ifndef ICON_SMALL
#define ICON_SMALL 0
#endif
#ifndef HWND_NOTOPMOST
#define HWND_NOTOPMOST ((HWND) -2)
#endif
#ifndef TPM_BOTTOMALIGN
#define TPM_BOTTOMALIGN 0x0020L
#endif
#ifndef WM_SETTINGCHANGE
#define WM_SETTINGCHANGE 0x001A
#endif
#ifndef WS_EX_CONTEXTHELP
#define WS_EX_CONTEXTHELP 0x00000400L
#endif

#define CLASSNAME L"2089"
#define BARCLASS  L"2089Bar"
#define REGKEY    L"Software\\2089"

/* Commands: the panel's buttons and the menu's items. */
#define C_NEW     1
#define C_SIZEBTN 2             /* the Size button: the size menu */
#define C_UNDO    3
#define C_NUMBER  5
#define C_COPY    6
#define C_PASTE   7
#define C_UNDOOK  8             /* Allow Undo */
#define C_FLOAT   9
#define C_ONTOP   10
#define C_BEST    11
#define C_HELP    12
#define C_ABOUT   13
#define C_EXIT    14
#define C_MONO    15
#define C_SIZE    30            /* + board size */

#define NBUTTONS 3              /* New, Size, Undo: C_NEW + i */

#define NTILES 20               /* 2 to 524288, then one for all larger */
#define FRAME 2                 /* the sunken frame around the board */

#define DRAG 12                 /* pixels the stylus goes for a move */

/* ------------------------------------------------------------ state */

static HINSTANCE hinst;
static HWND mainwin;            /* the window, in whichever form */
static HWND button[NBUTTONS];   /* the panel's, full screen only */
static HWND barwin, cmdbar;     /* the panel's command bar, and its parent */
static int barw, barh;          /* that parent's size (barh 0 if none) */

static struct t89_game game, before;
static int canundo;             /* before holds the game before the last move */
static unsigned long number;    /* this game's number (its seed), */
static int known;               /* ... if it has one */
static const WCHAR *note;       /* something to say until the next move */
static int justwon;             /* the last move reached 2048 */

static struct {
    int undo;                   /* allowed */
    int floating;
    int ontop;                  /* the floating window over the rest */
    int mono;                   /* black and white, not colors */
    int x, y;                   /* where the floating window was */
} opt;

/* The best score for each size: the game as it stood, as a save string. */
static char best[T89_MAXSIZE + 1][T89_SAVELEN];
static unsigned long bestscore[T89_MAXSIZE + 1];

/* The layout, in client coordinates. */
static RECT boardrc;            /* the board, gaps and all */
static int cw, ch, gap;         /* a cell, and the space between cells */
static int panelx;              /* left edge of the panel (full screen) */
static int width, height;       /* the client area */

/* Drawing. */
static HDC memdc;               /* the whole client area, drawn here first */
static HBITMAP membmp, oldbmp;
static int memw, memh;
static HFONT tilefont[12];      /* for tile text, by its length */
static HFONT labelfont, valuefont;

/* The stylus. */
static int dragging, dragged, downx, downy;

/* ------------------------------------------------------------ colors */

/*
 * The original game's colors, and past 2048 the greens, blues and violets
 * of the X frontends (frontend/x11/xboard.c tells their story).
 */
static const COLORREF gametile[NTILES] = {
    RGB(0xee, 0xe4, 0xda), RGB(0xed, 0xe0, 0xc8), RGB(0xf2, 0xb1, 0x79),
    RGB(0xf5, 0x95, 0x63), RGB(0xf6, 0x7c, 0x5f), RGB(0xf6, 0x5e, 0x3b),
    RGB(0xed, 0xcf, 0x72), RGB(0xed, 0xcc, 0x61), RGB(0xed, 0xc8, 0x50),
    RGB(0xed, 0xc5, 0x3f), RGB(0xed, 0xc2, 0x2e),
    RGB(0x5f, 0xda, 0xa8), RGB(0x25, 0xbb, 0x7e), RGB(0x23, 0x8c, 0x62),
    RGB(0x5e, 0x9c, 0xd9), RGB(0x25, 0x70, 0xbb), RGB(0x23, 0x57, 0x8b),
    RGB(0xa6, 0x5e, 0xd9), RGB(0x7d, 0x25, 0xbb), RGB(0x5f, 0x23, 0x8b)
};

#define GAMEBOARD   RGB(0xbb, 0xad, 0xa0)
#define GAMEEMPTY   RGB(0xcd, 0xc1, 0xb4)
#define GAMEDARK    RGB(0x77, 0x6e, 0x65)
#define GAMELIGHT   RGB(0xf9, 0xf6, 0xf2)
#define BLACK       RGB(0, 0, 0)
#define WHITE       RGB(0xff, 0xff, 0xff)
#define GREY        RGB(0x80, 0x80, 0x80)

/* ------------------------------------------------------------ text */

/* Copy s to d; return the end of d. */
static WCHAR *put(WCHAR *d, const WCHAR *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

/* n in decimal at d, with commas if sep; return the end. */
static WCHAR *putnum(WCHAR *d, unsigned long n, int sep)
{
    WCHAR t[16];
    int i = 0, digits = 0;

    do {
        if (sep && digits > 0 && digits % 3 == 0)
            t[i++] = L',';
        t[i++] = (WCHAR) (L'0' + n % 10);
        n /= 10;
        digits++;
    } while (n > 0);
    while (i > 0)
        *d++ = t[--i];
    *d = 0;
    return d;
}

/* A tile's text: its value, or 2^n if that won't fit in 32 bits. */
static int tiletext(WCHAR *s, int exp)
{
    unsigned long v = t89_value(exp);

    if (v != 0)
        return (int) (putnum(s, v, 0) - s);
    s[0] = L'2';
    s[1] = L'^';
    return (int) (putnum(s + 2, (unsigned long) exp, 0) - s);
}

/* Copy a save string. */
static void copy(char *d, const char *s)
{
    while ((*d++ = *s++) != '\0')
        ;
}

/* A save string (ASCII) as wide characters, and back: 0 if it isn't one. */
static void widen(WCHAR *d, const char *s)
{
    while (*s)
        *d++ = (WCHAR) (unsigned char) *s++;
    *d = 0;
}

static int narrow(char *d, const WCHAR *s, int len)
{
    int n = 0;

    for (; *s; s++) {
        if (*s > 0x7E || n >= len - 1)
            return 0;
        d[n++] = (char) *s;
    }
    d[n] = '\0';
    return 1;
}

/* ------------------------------------------------------------ registry */

static HKEY openkey(void)
{
    HKEY k;
    DWORD disp;

    /* CE ignores the access rights (it has none); 0 is what it documents. */
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REGKEY, 0, NULL, 0, 0, NULL, &k, &disp)
        != ERROR_SUCCESS)
        return NULL;
    return k;
}

static long getnum(HKEY k, const WCHAR *name, long def)
{
    DWORD v, type, size = sizeof v;

    if (k == NULL || RegQueryValueExW(k, name, NULL, &type, (LPBYTE) &v, &size)
        != ERROR_SUCCESS || type != REG_DWORD)
        return def;
    return (long) v;
}

static void setnum(HKEY k, const WCHAR *name, unsigned long v)
{
    DWORD d = (DWORD) v;

    RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *) &d, sizeof d);
}

/* A save string from the registry into s (T89_SAVELEN); 0 if none. */
static int getsave(HKEY k, const WCHAR *name, char *s)
{
    WCHAR w[T89_SAVELEN + 1];
    DWORD type, size = sizeof w - sizeof w[0];

    s[0] = '\0';
    if (k == NULL || RegQueryValueExW(k, name, NULL, &type, (LPBYTE) w, &size)
        != ERROR_SUCCESS || type != REG_SZ)
        return 0;
    w[size / sizeof w[0]] = 0;
    return narrow(s, w, T89_SAVELEN);
}

static void setsave(HKEY k, const WCHAR *name, const char *s)
{
    WCHAR w[T89_SAVELEN];
    int n = 0;

    widen(w, s);
    while (w[n])
        n++;
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *) w, ((DWORD) n + 1) * sizeof w[0]);
}

/* "Best4" and the like. */
static void bestname(WCHAR *name, int size)
{
    putnum(put(name, L"Best"), (unsigned long) size, 0);
}

static unsigned long newseed(unsigned long salt);

/*
 * Everything from the registry: the options, the best scores, and the game
 * that was being played (or a new one, the first time).  Black and white
 * is the default below 256 colors.
 */
static void load(void)
{
    HKEY k = openkey();
    HDC dc;
    WCHAR name[16];
    char s[T89_SAVELEN];
    struct t89_game g;
    int i, deep;

    dc = GetDC(NULL);
    deep = GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES) >= 8;
    ReleaseDC(NULL, dc);
    opt.undo = getnum(k, L"Undo", 0) != 0;
    opt.floating = getnum(k, L"Floating", 0) != 0;
    opt.ontop = getnum(k, L"OnTop", 0) != 0;
    opt.mono = getnum(k, L"Mono", !deep) != 0;
    opt.x = (int) getnum(k, L"X", -1);
    opt.y = (int) getnum(k, L"Y", -1);
    for (i = T89_MINSIZE; i <= T89_MAXSIZE; i++) {
        bestname(name, i);
        if (getsave(k, name, s) && t89_load(&g, s) == 0 && g.size == i) {
            copy(best[i], s);
            bestscore[i] = g.score;
        }
    }
    if (getsave(k, L"Game", s) && t89_load(&game, s) == 0) {
        number = (unsigned long) getnum(k, L"Number", 0);
        known = getnum(k, L"Known", 0) != 0;
    } else {
        number = newseed(0);
        known = 1;
        if (t89_new(&game, (int) getnum(k, L"Size", T89_SIZE), number) < 0)
            t89_new(&game, T89_SIZE, number);
    }
    if (k)
        RegCloseKey(k);
}

/* Everything back to the registry. */
static void save(void)
{
    HKEY k = openkey();
    WCHAR name[16];
    char s[T89_SAVELEN];
    int i;

    if (k == NULL)
        return;
    setnum(k, L"Undo", (unsigned long) opt.undo);
    setnum(k, L"Floating", (unsigned long) opt.floating);
    setnum(k, L"OnTop", (unsigned long) opt.ontop);
    setnum(k, L"Mono", (unsigned long) opt.mono);
    RegDeleteValueW(k, L"Scheme");      /* build 2's, before Mono */
    setnum(k, L"X", (unsigned long) opt.x);
    setnum(k, L"Y", (unsigned long) opt.y);
    setnum(k, L"Size", (unsigned long) game.size);
    for (i = T89_MINSIZE; i <= T89_MAXSIZE; i++) {
        bestname(name, i);
        if (best[i][0])
            setsave(k, name, best[i]);
        else
            RegDeleteValueW(k, name);
    }
    if (t89_save(&game, s, (int) sizeof s) > 0) {
        setsave(k, L"Game", s);
        setnum(k, L"Number", number);
        setnum(k, L"Known", (unsigned long) known);
    }
    RegCloseKey(k);
}

/* ------------------------------------------------------------ drawing */

static HFONT makefont(int px, int bold)
{
    static const LOGFONTW zero;
    LOGFONTW lf;

    lf = zero;
    lf.lfHeight = -px;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = DEFAULT_QUALITY;
    put(lf.lfFaceName, L"Tahoma");
    return CreateFontIndirectW(&lf);
}

static void dropfonts(void)
{
    int i;

    for (i = 0; i < 12; i++)
        if (tilefont[i]) {
            DeleteObject(tilefont[i]);
            tilefont[i] = NULL;
        }
}

/*
 * The tile font for text of len characters: the tallest, up to 55% of the
 * cell's height, in which len of the widest digit fit across the cell with
 * a twelfth to spare on each side.  Made the first time it's wanted for
 * this layout.
 */
static HFONT fontfor(HDC dc, int len)
{
    WCHAR s[12];
    SIZE sz;
    HFONT f, old;
    int i, px, room = cw - cw / 6, low = 6;

    if (len < 1 || len > 11)
        len = 11;
    if (tilefont[len])
        return tilefont[len];
    for (i = 0; i < len; i++)
        s[i] = L'8';
    px = (cw < ch ? cw : ch) * 55 / 100;
    if (px < low)
        px = low;
    for (;;) {
        f = makefont(px, 1);
        old = (HFONT) SelectObject(dc, f);
        GetTextExtentPoint32W(dc, s, len, &sz);
        SelectObject(dc, old);
        if (sz.cx <= room || px <= low)
            break;
        DeleteObject(f);
        /* straight to the size that should fit, then a pixel at a time */
        i = px * room / (int) sz.cx;
        px = i < px ? i : px - 1;
        if (px < low)
            px = low;
    }
    return tilefont[len] = f;
}

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r;
    HBRUSH b = CreateSolidBrush(c);

    SetRect(&r, x, y, x + w, y + h);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void syscolor(HDC dc, int x, int y, int w, int h, int which)
{
    fill(dc, x, y, w, h, GetSysColor(which));
}

/*
 * A color a part k (of 100) of the way to white, or k of itself (darker).
 * For bevels: Motif works its shadows out from a color's own; so do we.
 */
static COLORREF lighter(COLORREF c, int k)
{
    int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);

    return RGB(r + (255 - r) * k / 100, g + (255 - g) * k / 100, b + (255 - b) * k / 100);
}

static COLORREF darker(COLORREF c, int k)
{
    return RGB(GetRValue(c) * k / 100, GetGValue(c) * k / 100, GetBValue(c) * k / 100);
}

/*
 * A Windows edge around a rectangle, two pixels deep as CE's own controls
 * have them (one if the rectangle is too small for two): the outer and
 * inner colors of the top and left, then the inner and outer of the bottom
 * and right.  Raised, light over dark; sunken, the other way round.
 */
static void edge(HDC dc, int x, int y, int w, int h, COLORREF otl, COLORREF itl,
                 COLORREF ibr, COLORREF obr)
{
    fill(dc, x, y, w, 1, otl);
    fill(dc, x, y, 1, h, otl);
    fill(dc, x, y + h - 1, w, 1, obr);
    fill(dc, x + w - 1, y, 1, h, obr);
    if (w < 12 || h < 12)
        return;
    fill(dc, x + 1, y + 1, w - 2, 1, itl);
    fill(dc, x + 1, y + 1, 1, h - 2, itl);
    fill(dc, x + 1, y + h - 2, w - 2, 1, ibr);
    fill(dc, x + w - 2, y + 1, 1, h - 2, ibr);
}

/* A face raised out of the board, or sunk into it, in shades of its color. */
static void raised(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    fill(dc, x, y, w, h, c);
    edge(dc, x, y, w, h, lighter(c, 35), lighter(c, 75), darker(c, 62), darker(c, 30));
}

static void sunken(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    fill(dc, x, y, w, h, c);
    edge(dc, x, y, w, h, darker(c, 62), darker(c, 30), lighter(c, 35), lighter(c, 75));
}

/* The sunken edge of CE's edit boxes and list boxes, in the system's colors. */
static void sysedge(HDC dc, int x, int y, int w, int h)
{
    edge(dc, x, y, w, h, GetSysColor(COLOR_BTNSHADOW), BLACK,
         GetSysColor(COLOR_BTNFACE), GetSysColor(COLOR_BTNHIGHLIGHT));
}

/*
 * One tile at x, y.  In color, raised out of the board in shades of its
 * own color, as Motif's tiles are in xm2089, and an empty cell sunk into
 * it.  In black and white, as the other frontends' mono style: 2 and 4
 * outlined, 8 to 64 outlined heavily, 128 to 1024 black, 2048 and up black
 * inside a white frame.
 */
static void drawtile(HDC dc, int x, int y, int exp)
{
    int t = exp > NTILES ? NTILES - 1 : exp - 1, len, thin, thick, w;
    COLORREF ink;
    WCHAR s[12];
    RECT r;

    thin = (cw < ch ? cw : ch) / 40 > 1 ? (cw < ch ? cw : ch) / 40 : 1;
    thick = (cw < ch ? cw : ch) / 14 > 2 ? (cw < ch ? cw : ch) / 14 : 2;
    if (exp == 0) {
        if (opt.mono)
            fill(dc, x, y, cw, ch, WHITE);
        else
            sunken(dc, x, y, cw, ch, GAMEEMPTY);
        return;
    }
    if (!opt.mono) {
        raised(dc, x, y, cw, ch, gametile[t]);
        ink = t < 2 ? GAMEDARK : GAMELIGHT;
    } else if (exp <= 6) {
        fill(dc, x, y, cw, ch, BLACK);
        w = exp <= 2 ? thin : thick;
        fill(dc, x + w, y + w, cw - 2 * w, ch - 2 * w, WHITE);
        ink = BLACK;
    } else {
        fill(dc, x, y, cw, ch, BLACK);
        if (exp > 10) {
            fill(dc, x + thin, y + thin, cw - 2 * thin, ch - 2 * thin, WHITE);
            fill(dc, x + 2 * thin, y + 2 * thin, cw - 4 * thin, ch - 4 * thin, BLACK);
        }
        ink = WHITE;
    }
    len = tiletext(s, exp);
    SelectObject(dc, fontfor(dc, len));
    SetTextColor(dc, ink);
    SetRect(&r, x, y, x + cw, y + ch);
    DrawTextW(dc, s, len, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* The board, in a sunken frame around it. */
static void drawboard(HDC dc)
{
    int r, c;

    sysedge(dc, boardrc.left - FRAME, boardrc.top - FRAME,
            boardrc.right - boardrc.left + 2 * FRAME, boardrc.bottom - boardrc.top + 2 * FRAME);
    fill(dc, boardrc.left, boardrc.top, boardrc.right - boardrc.left,
         boardrc.bottom - boardrc.top, opt.mono ? GREY : GAMEBOARD);
    for (r = 0; r < game.size; r++)
        for (c = 0; c < game.size; c++)
            drawtile(dc, boardrc.left + gap + c * (cw + gap),
                     boardrc.top + gap + r * (ch + gap), game.cell[r * game.size + c]);
}

/* A sunken field with a number in it, right-aligned. */
static void field(HDC dc, int x, int y, int w, int h, unsigned long n)
{
    WCHAR s[16];
    RECT r;

    fill(dc, x, y, w, h, WHITE);
    sysedge(dc, x, y, w, h);
    putnum(s, n, 1);
    SetRect(&r, x + 2, y + 1, x + w - 5, y + h - 1);
    SelectObject(dc, valuefont);
    SetTextColor(dc, BLACK);
    DrawTextW(dc, s, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}

/* The panel's layout: a margin, the label column, rows, the buttons. */
#define PM 6                    /* margin */
#define PLABEL 46               /* label column */
#define PROW 24                 /* a row of the fields */
#define PFIELD 20               /* a field's height */
#define PBUTTON 24              /* a button's height */

static int over(void)
{
    return t89_over(&game);
}

/* What to say about the game: on the panel, or in short in the caption. */
static void about(WCHAR *line1, WCHAR *line2)
{
    WCHAR *p;

    if (known)
        putnum(put(line1, L"Game "), number, 0);
    else
        put(line1, L"A game from a save string");
    p = line2;
    if (note)
        p = put(p, note);
    else if (over())
        p = put(p, opt.undo && canundo ? L"No moves left. Undo, or start a new game."
                : L"No moves left. Tap New for another game.");
    else if (game.moves == 0)
        p = put(p, L"Arrow keys, or drag across the board, to play. Tap the board for the menu.");
    *p = 0;
}

static int buttontop(void);

static void drawpanel(HDC dc)
{
    static const WCHAR *label[3] = { L"Score", L"Best", L"Moves" };
    unsigned long value[3];
    WCHAR line1[64], line2[96];
    RECT r;
    int i, x = panelx + PM, w = width - panelx - 2 * PM, top = barh + 4;

    value[0] = game.score;
    value[1] = bestscore[game.size] > game.score ? bestscore[game.size] : game.score;
    value[2] = game.moves;
    SetBkMode(dc, TRANSPARENT);
    for (i = 0; i < 3; i++) {
        SelectObject(dc, labelfont);
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        SetRect(&r, x, top + i * PROW, x + PLABEL, top + i * PROW + PFIELD);
        DrawTextW(dc, label[i], -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        field(dc, x + PLABEL, top + i * PROW, w - PLABEL, PFIELD, value[i]);
    }
    about(line1, line2);
    SelectObject(dc, labelfont);
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    SetRect(&r, x, top + 3 * PROW + 2, x + w, top + 3 * PROW + 16);
    DrawTextW(dc, line1, -1, &r, DT_LEFT | DT_SINGLELINE);
    SetRect(&r, x, top + 3 * PROW + 18, x + w, buttontop() - 4);
    DrawTextW(dc, line2, -1, &r, DT_LEFT | DT_WORDBREAK);
}

/* The client area, into memdc.  Its own font goes back afterwards, so
   that ours can be deleted (Windows won't delete a font in use). */
static void render(void)
{
    HFONT was = (HFONT) SelectObject(memdc, labelfont);

    syscolor(memdc, 0, 0, width, height, COLOR_BTNFACE);
    SetBkMode(memdc, TRANSPARENT);
    drawboard(memdc);
    if (!opt.floating)
        drawpanel(memdc);
    SelectObject(memdc, was);
}

/* The caption: the score in it when floating, where the panel isn't. */
static void caption(void)
{
    WCHAR s[48], *p = s;

    if (opt.floating) {
        p = put(p, over() ? L"Over: " : justwon ? L"2048! " : L"2089: ");
        putnum(p, game.score, 1);
    } else
        put(p, L"2089");
    SetWindowTextW(mainwin, s);
}

static void redraw(void)
{
    caption();
    InvalidateRect(mainwin, NULL, FALSE);
    UpdateWindow(mainwin);
}

/* ------------------------------------------------------------ layout */

/* The gap between cells, tight as Motif's are, for a board of size n. */
static int gapfor(int n)
{
    return n <= 6 ? 2 : 1;
}

/* The side of the floating window's client area: the board and its frame. */
static int floatside(int n)
{
    int g = gapfor(n), side = n <= 4 ? 176 : 188, c = (side - (n + 1) * g) / n;

    return n * c + (n + 1) * g + 2 * FRAME;
}

/*
 * Place the buttons (full screen): New and Size along the bottom, Undo
 * above them if it's allowed.
 */
static void placebuttons(void)
{
    int x = panelx + PM, w = width - panelx - 2 * PM, half = (w - 4) / 2;
    int y2 = height - PM - PBUTTON, y1 = y2 - PBUTTON - 4;

    if (button[0] == NULL)
        return;
    MoveWindow(button[0], x, y2, half, PBUTTON, TRUE);
    MoveWindow(button[1], x + w - half, y2, half, PBUTTON, TRUE);
    MoveWindow(button[2], x, y1, w, PBUTTON, TRUE);
    ShowWindow(button[2], opt.undo ? SW_SHOW : SW_HIDE);
}

/* Where the buttons start: the status lines end above them. */
static int buttontop(void)
{
    return height - PM - PBUTTON - (opt.undo ? PBUTTON + 4 : 0);
}

/* The Size button says the size. */
static void sizelabel(void)
{
    WCHAR s[16], *p;

    if (button[1] == NULL)
        return;
    p = put(s, L"Size: ");
    putnum(p, (unsigned long) game.size, 0);
    SetWindowTextW(button[1], s);
}

static HMENU menubar(void);

/*
 * The command bar across the top of the panel (full screen): the Game and
 * Options menus, and the ? and X that CE puts on a command bar.  A command
 * bar spans its parent, so it has one of its own, the width of the panel,
 * and the board keeps the screen's whole height.  Made again if the panel
 * changes width.
 */
static void makebar(HWND hwnd)
{
    int w = width - panelx;

    if (barwin && barw == w)
        return;
    if (barwin)
        DestroyWindow(barwin);          /* and the command bar in it */
    barwin = CreateWindowW(BARCLASS, NULL, WS_CHILD | WS_VISIBLE, panelx, 0, w, 26,
                           hwnd, NULL, hinst, NULL);
    cmdbar = barwin ? CommandBar_Create(hinst, barwin, 1) : NULL;
    if (cmdbar == NULL) {
        barh = 0;
        return;
    }
    CommandBar_InsertMenubarEx(cmdbar, NULL, (LPTSTR) menubar(), 0);
    CommandBar_AddAdornments(cmdbar, CMDBAR_HELP, 0);
    barw = w;
    barh = CommandBar_Height(cmdbar);
    MoveWindow(barwin, panelx, 0, w, barh, TRUE);
}

/*
 * Lay the window out for its size and the board's: full screen, the board
 * in what the panel leaves, its tiles as wide as that makes them (but never
 * taller than wide); floating, the board is the whole window.
 */
static void layout(HWND hwnd)
{
    RECT rc;
    HDC dc;
    int n = game.size, ax, ay, aw, ah, bw, bh, pw;

    GetClientRect(hwnd, &rc);
    width = rc.right - rc.left;
    height = rc.bottom - rc.top;
    gap = gapfor(n);
    if (opt.floating) {
        panelx = width;
        ax = ay = FRAME;
        aw = width - 2 * FRAME;
        ah = height - 2 * FRAME;
    } else {
        pw = width / 3;
        pw = pw < 180 ? 180 : pw > 240 ? 240 : pw;
        panelx = width - pw;
        ax = ay = 4 + FRAME;
        aw = panelx - 4 - 2 * FRAME;
        ah = height - 8 - 2 * FRAME;
    }
    cw = (aw - (n + 1) * gap) / n;
    ch = (ah - (n + 1) * gap) / n;
    if (cw < 1)
        cw = 1;
    if (ch < 1)
        ch = 1;
    if (ch > cw)
        ch = cw;
    bw = n * cw + (n + 1) * gap;
    bh = n * ch + (n + 1) * gap;
    boardrc.left = ax + (aw - bw) / 2;
    boardrc.top = ay + (ah - bh) / 2;
    boardrc.right = boardrc.left + bw;
    boardrc.bottom = boardrc.top + bh;
    dropfonts();
    if (memdc == NULL || memw != width || memh != height) {
        dc = GetDC(hwnd);
        if (memdc == NULL)
            memdc = CreateCompatibleDC(dc);
        if (membmp) {
            SelectObject(memdc, oldbmp);
            DeleteObject(membmp);
        }
        membmp = CreateCompatibleBitmap(dc, width > 0 ? width : 1, height > 0 ? height : 1);
        oldbmp = (HBITMAP) SelectObject(memdc, membmp);
        memw = width;
        memh = height;
        ReleaseDC(hwnd, dc);
    }
    if (!opt.floating) {
        makebar(hwnd);
        placebuttons();
        sizelabel();
    }
}

/* The floating window, sized to its board and kept on the screen. */
static void fitfloat(HWND hwnd)
{
    RECT win, cli, work;
    int side = floatside(game.size), w, h, x, y;

    GetWindowRect(hwnd, &win);
    GetClientRect(hwnd, &cli);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    w = side + (win.right - win.left) - (cli.right - cli.left);
    h = side + (win.bottom - win.top) - (cli.bottom - cli.top);
    x = opt.x >= 0 ? opt.x : work.right - w - 8;
    y = opt.y >= 0 ? opt.y : work.top + 8;
    if (x + w > work.right)
        x = work.right - w;
    if (y + h > work.bottom)
        y = work.bottom - h;
    if (x < work.left)
        x = work.left;
    if (y < work.top)
        y = work.top;
    SetWindowPos(hwnd, opt.ontop ? HWND_TOPMOST : HWND_NOTOPMOST, x, y, w, h, 0);
}

/* ------------------------------------------------------------ playing */

/*
 * A seed for a new game: the tick count and the time, mixed with salt (the
 * RNG state of the game being replaced), as f89_seed does from time() and
 * clock().
 */
static unsigned long newseed(unsigned long salt)
{
    SYSTEMTIME st;
    unsigned long s;

    GetLocalTime(&st);
    s = (unsigned long) GetTickCount();
    s ^= ((unsigned long) st.wSecond + 60UL * (st.wMinute + 60UL * (st.wHour
          + 24UL * st.wDay))) * 0x9E3779B9UL & 0xFFFFFFFFUL;
    s ^= salt * 0x85EBCA6BUL & 0xFFFFFFFFUL;
    return s;
}

/* The game as the record for its size, if it beats it. */
static void noterecord(void)
{
    char s[T89_SAVELEN];

    if (game.score > bestscore[game.size] && t89_save(&game, s, (int) sizeof s) > 0) {
        copy(best[game.size], s);
        bestscore[game.size] = game.score;
    }
}

/* Size the window for a board that may have changed size. */
static void reshape(void)
{
    if (opt.floating)
        fitfloat(mainwin);
    layout(mainwin);
    redraw();
}

/* A new game: game number n, of the given size. */
static void deal(int size, unsigned long n)
{
    if (t89_new(&game, size, n) < 0)
        return;
    number = n;
    known = 1;
    canundo = 0;
    justwon = 0;
    note = NULL;
    reshape();
}

/* Is it all right to drop the game being played?  Asks if it's under way. */
static int mayend(const WCHAR *what)
{
    WCHAR s[160], *p;

    if (game.moves == 0 || over())
        return 1;
    p = put(s, what);
    put(p, L" This game will be lost.");
    return MessageBoxW(mainwin, s, L"2089", MB_YESNO | MB_ICONQUESTION) == IDYES;
}

static void play(int dir)
{
    struct t89_game was;
    struct t89_result r;

    was = game;
    if (!t89_move(&game, dir, &r))
        return;
    before = was;
    canundo = 1;
    justwon = (r.events & T89_EV_WON) != 0;
    note = justwon ? L"2048! Keep going if you like." : NULL;
    noterecord();
    redraw();
}

static void undo(void)
{
    if (!opt.undo || !canundo)
        return;
    game = before;
    canundo = 0;
    justwon = 0;
    note = NULL;
    redraw();
}

static void copysave(void)
{
    char s[T89_SAVELEN];
    HANDLE h;
    WCHAR *w;

    if (t89_save(&game, s, (int) sizeof s) < 0 || !OpenClipboard(mainwin))
        return;
    EmptyClipboard();
    /* CE wants the clipboard's memory from LocalAlloc */
    h = LocalAlloc(LMEM_FIXED, T89_SAVELEN * sizeof(WCHAR));
    if (h) {
        w = (WCHAR *) h;
        widen(w, s);
        if (SetClipboardData(CF_UNICODETEXT, h) == NULL)
            LocalFree(h);
    }
    CloseClipboard();
    note = L"Save string copied: paste it into another 2089 to carry on there.";
    redraw();
}

/* A save string from the clipboard, spaces and newlines around it trimmed. */
static void pastesave(void)
{
    HANDLE h;
    const WCHAR *w, *end;
    WCHAR buf[T89_SAVELEN];
    char s[T89_SAVELEN];
    struct t89_game g;
    int ok = 0, n;

    if (!OpenClipboard(mainwin))
        return;
    h = GetClipboardData(CF_UNICODETEXT);
    if (h && (w = (const WCHAR *) h) != NULL) {
        while (*w == L' ' || *w == L'\t' || *w == L'\r' || *w == L'\n')
            w++;
        for (end = w; *end && *end != L' ' && *end != L'\t' && *end != L'\r' && *end != L'\n'; end++)
            ;
        n = (int) (end - w);
        if (n > 0 && n < T89_SAVELEN) {
            for (n = 0; w + n < end; n++)
                buf[n] = w[n];
            buf[n] = 0;
            ok = narrow(s, buf, T89_SAVELEN) && t89_load(&g, s) == 0;
        }
    }
    CloseClipboard();
    if (!ok) {
        MessageBoxW(mainwin, L"The clipboard doesn't hold a 2089 save string.", L"2089",
                    MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    if (!mayend(L"Play the game from the clipboard?"))
        return;
    game = g;
    known = 0;
    canundo = 0;
    note = L"Carrying on from the save string.";
    noterecord();
    reshape();
}

/* ------------------------------------------------------------ dialogs */

static unsigned long asked;     /* the number typed in */

/* Center a dialog on the screen (DS_CENTER may not be there). */
static void center(HWND dlg)
{
    RECT r, work;
    int w, h;

    GetWindowRect(dlg, &r);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    w = r.right - r.left;
    h = r.bottom - r.top;
    SetWindowPos(dlg, NULL, work.left + (work.right - work.left - w) / 2,
                 work.top + (work.bottom - work.top - h) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

/* Game Number: 0 to 4294967295, as 2089 -r takes. */
static BOOL CALLBACK numberproc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    WCHAR s[16];
    const WCHAR *p;
    unsigned long n;
    int ok;

    (void) lp;
    switch (msg) {
    case WM_INITDIALOG:
        center(dlg);
        if (known) {
            putnum(s, number, 0);
            SetWindowTextW(GetDlgItem(dlg, IDC_NUMBER), s);
        }
        SetFocus(GetDlgItem(dlg, IDC_NUMBER));
        SendMessageW(GetDlgItem(dlg, IDC_NUMBER), EM_SETSEL, 0, -1);
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            GetWindowTextW(GetDlgItem(dlg, IDC_NUMBER), s, 16);
            n = 0;
            ok = s[0] != 0;
            for (p = s; *p && ok; p++) {
                if (*p < L'0' || *p > L'9' || n > (0xFFFFFFFFUL - (unsigned long) (*p - L'0')) / 10)
                    ok = 0;
                else
                    n = n * 10 + (unsigned long) (*p - L'0');
            }
            if (!ok) {
                MessageBoxW(dlg, L"A game number is 0 to 4294967295.", L"2089",
                            MB_OK | MB_ICONEXCLAMATION);
                return TRUE;
            }
            asked = n;
            EndDialog(dlg, 1);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

static void asknumber(void)
{
    int r;

    r = (int) DialogBoxParamW(hinst, MAKEINTRESOURCEW(IDD_NUMBER), mainwin,
                              (DLGPROC) numberproc, 0);
    SetFocus(mainwin);
    if (r == 1 && mayend(L"Start that game?"))
        deal(game.size, asked);
}

static void showbest(void)
{
    WCHAR s[320], *p = s;
    int i, any = 0;

    p = put(p, L"Best scores:\n");
    for (i = T89_MINSIZE; i <= T89_MAXSIZE; i++)
        if (best[i][0]) {
            p = putnum(p, (unsigned long) i, 0);
            p = put(p, L" x ");
            p = putnum(p, (unsigned long) i, 0);
            p = put(p, L":  ");
            p = putnum(p, bestscore[i], 1);
            p = put(p, L"\n");
            any = 1;
        }
    if (!any)
        put(s, L"No best scores yet.");
    MessageBoxW(mainwin, s, L"2089", MB_OK);
}

static void help(void)
{
    MessageBoxW(mainwin,
        L"Slide the tiles with the arrow keys, or drag the stylus across the "
        L"board. Two tiles of the same number merge into one. Reach 2048 to "
        L"win; you can keep going.\n\n"
        L"Tap the board (or Alt+tap, or Space) for the menu.\n\n"
        L"Keys: arrows, or W A S D, H J K L, 8 4 2 6\n"
        L"N  new game     U  undo (if allowed)\n"
        L"P  copy the save string     C  black and white\n"
        L"F  floating window     Q  quit",
        L"2089 Help", MB_OK);
}

static void showabout(void)
{
    WCHAR s[200], *p = s;

    p = put(p, L"2089 ");
    widen(p, T89_VERSION);
    while (*p)
        p++;
    p = put(p, L" for Windows CE, build ");
    p = putnum(p, W89_BUILD, 0);
    put(p, L"\n\nAn implementation of 2048 that runs on anything.\n"
           L"MIT License.");
    MessageBoxW(mainwin, s, L"About 2089", MB_OK);
}

/* ------------------------------------------------------------ menus */

static HMENU sizemenu(void)
{
    HMENU m = CreatePopupMenu();
    WCHAR s[16], *p;
    int i;

    for (i = T89_MINSIZE; i <= T89_MAXSIZE; i++) {
        p = putnum(s, (unsigned long) i, 0);
        p = put(p, L" x ");
        putnum(p, (unsigned long) i, 0);
        AppendMenuW(m, MF_STRING, (UINT) (C_SIZE + i), s);
    }
    return m;
}

/* The game's commands, as far as Best Scores. */
static void gameitems(HMENU m)
{
    HMENU str = CreatePopupMenu();

    AppendMenuW(str, MF_STRING, C_COPY, L"Copy\tP");
    AppendMenuW(str, MF_STRING, C_PASTE, L"Paste");
    AppendMenuW(m, MF_STRING, C_NEW, L"New Game\tN");
    AppendMenuW(m, MF_STRING, C_NUMBER, L"Game Number...");
    AppendMenuW(m, MF_POPUP, (UINT) sizemenu(), L"Board Size");
    AppendMenuW(m, MF_STRING, C_UNDO, L"Undo\tU");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_POPUP, (UINT) str, L"Save String");
    AppendMenuW(m, MF_STRING, C_BEST, L"Best Scores...");
}

static HMENU optionsmenu(void)
{
    HMENU o = CreatePopupMenu();

    AppendMenuW(o, MF_STRING, C_UNDOOK, L"Allow Undo");
    AppendMenuW(o, MF_STRING, C_FLOAT, L"Floating Window\tF");
    AppendMenuW(o, MF_STRING, C_ONTOP, L"Always on Top");
    AppendMenuW(o, MF_SEPARATOR, 0, NULL);
    AppendMenuW(o, MF_STRING, C_MONO, L"Black and White\tC");
    return o;
}

static void check(HMENU m, int c, int on)
{
    CheckMenuItem(m, (UINT) c, (UINT) (MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED)));
}

static void enable(HMENU m, int c, int on)
{
    EnableMenuItem(m, (UINT) c, (UINT) (MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED)));
}

/* Check and gray a menu's items (and its submenus') as things stand. */
static void menustate(HMENU m)
{
    int i;

    for (i = T89_MINSIZE; i <= T89_MAXSIZE; i++)
        check(m, C_SIZE + i, i == game.size);
    enable(m, C_UNDO, opt.undo && canundo);
    check(m, C_UNDOOK, opt.undo);
    check(m, C_FLOAT, opt.floating);
    check(m, C_ONTOP, opt.ontop);
    enable(m, C_ONTOP, opt.floating);
    check(m, C_MONO, opt.mono);
}

/* The panel's menu bar: Game and Options. */
static HMENU menubar(void)
{
    HMENU bar = CreateMenu(), g = CreatePopupMenu();

    gameitems(g);
    AppendMenuW(g, MF_SEPARATOR, 0, NULL);
    AppendMenuW(g, MF_STRING, C_ABOUT, L"About 2089...");
    AppendMenuW(g, MF_STRING, C_EXIT, L"Exit\tQ");
    AppendMenuW(bar, MF_POPUP, (UINT) g, L"Game");
    AppendMenuW(bar, MF_POPUP, (UINT) optionsmenu(), L"Options");
    return bar;
}

/*
 * The menu that a tap on the board brings up, the floating window's only
 * one: all of the menu bar's, kept short enough for a 240-line screen.
 */
static HMENU mainmenu(void)
{
    HMENU m = CreatePopupMenu();

    gameitems(m);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_POPUP, (UINT) optionsmenu(), L"Options");
    AppendMenuW(m, MF_STRING, C_HELP, L"Help\t?");
    AppendMenuW(m, MF_STRING, C_ABOUT, L"About 2089...");
    AppendMenuW(m, MF_STRING, C_EXIT, L"Exit\tQ");
    menustate(m);
    return m;
}

/* Pop a menu up at x, y in the client area. */
static void popup(HMENU m, int x, int y)
{
    POINT p;

    p.x = x;
    p.y = y;
    ClientToScreen(mainwin, &p);
    TrackPopupMenuEx(m, TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, mainwin, NULL);
    DestroyMenu(m);             /* and its submenus */
}

/* Pop a menu up from a button, above it. */
static void popbutton(HMENU m, HWND b)
{
    RECT r;

    GetWindowRect(b, &r);
    TrackPopupMenuEx(m, TPM_LEFTALIGN | TPM_BOTTOMALIGN, r.left, r.top, mainwin, NULL);
    DestroyMenu(m);
}

/* ------------------------------------------------------------ the window */

static HWND makewindow(void);

/* Switch between full screen and floating: a new window, then the old one goes. */
static void setfloating(int on)
{
    HWND old = mainwin, w;

    if (on == opt.floating)
        return;
    opt.floating = on;
    w = makewindow();
    if (w == NULL) {
        opt.floating = !on;
        return;
    }
    mainwin = w;
    DestroyWindow(old);
    SetForegroundWindow(mainwin);
    SetFocus(mainwin);
    redraw();
}

static void command(int c)
{
    HMENU m;

    switch (c) {
    case C_NEW:
        if (mayend(L"Start a new game?"))
            deal(game.size, newseed(game.rng));
        break;
    case C_SIZEBTN:
        if (button[1]) {
            m = sizemenu();
            menustate(m);
            popbutton(m, button[1]);
        }
        break;
    case C_UNDO:    undo(); break;
    case C_NUMBER:  asknumber(); break;
    case C_COPY:    copysave(); break;
    case C_PASTE:   pastesave(); break;
    case C_UNDOOK:
        opt.undo = !opt.undo;
        if (!opt.floating)
            placebuttons();
        redraw();
        break;
    case C_FLOAT:   setfloating(!opt.floating); break;
    case C_ONTOP:
        opt.ontop = !opt.ontop;
        if (opt.floating)
            SetWindowPos(mainwin, opt.ontop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE);
        break;
    case C_MONO:
        opt.mono = !opt.mono;
        redraw();
        break;
    case C_BEST:    showbest(); break;
    case C_HELP:    help(); break;
    case C_ABOUT:   showabout(); break;
    case C_EXIT:    PostMessageW(mainwin, WM_CLOSE, 0, 0); break;
    default:
        if (c >= C_SIZE + T89_MINSIZE && c <= C_SIZE + T89_MAXSIZE) {
            if (c - C_SIZE != game.size && mayend(L"Start a game of that size?"))
                deal(c - C_SIZE, newseed(game.rng));
        }
        break;
    }
}

/* A typed character: the terminal frontends' keys, and f and Space. */
static void key(WCHAR k)
{
    if (k >= L'A' && k <= L'Z')
        k = (WCHAR) (k - L'A' + L'a');
    switch (k) {
    case L'w': case L'k': case L'8': play(T89_UP); break;
    case L'd': case L'l': case L'6': play(T89_RIGHT); break;
    case L's': case L'j': case L'2': play(T89_DOWN); break;
    case L'a': case L'h': case L'4': play(T89_LEFT); break;
    case L'u': undo(); break;
    case L'n': command(C_NEW); break;
    case L'p': copysave(); break;
    case L'?': help(); break;
    case L'c':
        command(C_MONO);
        break;
    case L'f': setfloating(!opt.floating); break;
    case L'q': PostMessageW(mainwin, WM_CLOSE, 0, 0); break;
    case L' ': popup(mainmenu(), boardrc.left, boardrc.top); break;
    }
}

static int onboard(int x, int y)
{
    return x >= boardrc.left && x < boardrc.right && y >= boardrc.top && y < boardrc.bottom;
}

static LRESULT CALLBACK winproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static const WCHAR *names[NBUTTONS] = { L"New", L"Size", L"Undo" };
    PAINTSTRUCT ps;
    HDC dc;
    RECT r;
    int i, x, y, dx, dy;

    switch (msg) {
    case WM_CREATE:
        barwin = cmdbar = NULL;                 /* layout makes this window's */
        barw = barh = 0;
        for (i = 0; i < NBUTTONS; i++)
            button[i] = opt.floating ? NULL
                : CreateWindowW(L"BUTTON", names[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                0, 0, 10, 10, hwnd, (HMENU) (C_NEW + i), hinst, NULL);
        return 0;
    case WM_SIZE:
        /* a window being made is laid out by makewindow */
        if (hwnd == mainwin) {
            layout(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = BeginPaint(hwnd, &ps);
        if (memdc) {
            render();
            BitBlt(dc, 0, 0, width, height, memdc, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    case WM_KEYDOWN:
        switch (wp) {
        case VK_UP:    play(T89_UP); return 0;
        case VK_RIGHT: play(T89_RIGHT); return 0;
        case VK_DOWN:  play(T89_DOWN); return 0;
        case VK_LEFT:  play(T89_LEFT); return 0;
        }
        break;
    case WM_CHAR:
        key((WCHAR) wp);
        return 0;
    case WM_LBUTTONDOWN:
        x = (short) LOWORD(lp);
        y = (short) HIWORD(lp);
        if (GetKeyState(VK_MENU) < 0) {         /* Alt+tap */
            popup(mainmenu(), x, y);
            return 0;
        }
        SetFocus(hwnd);
        dragging = 1;
        dragged = 0;
        downx = x;
        downy = y;
        SetCapture(hwnd);
        return 0;
    case WM_MOUSEMOVE:
        if (dragging && !dragged) {
            dx = (short) LOWORD(lp) - downx;
            dy = (short) HIWORD(lp) - downy;
            if (dx * dx + dy * dy >= DRAG * DRAG) {
                dragged = 1;
                if ((dx < 0 ? -dx : dx) >= (dy < 0 ? -dy : dy))
                    play(dx < 0 ? T89_LEFT : T89_RIGHT);
                else
                    play(dy < 0 ? T89_UP : T89_DOWN);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (dragging) {
            dragging = 0;
            ReleaseCapture();
            if (!dragged && onboard(downx, downy))
                popup(mainmenu(), downx, downy);
        }
        return 0;
    case WM_COMMAND:
        if (lp != 0 && HIWORD(wp) != BN_CLICKED)
            return 0;
        command(LOWORD(wp));
        if (lp != 0)                            /* a button: keys back to the board */
            SetFocus(mainwin);
        return 0;
    case WM_MOVE:
        if (opt.floating && hwnd == mainwin) {
            GetWindowRect(hwnd, &r);
            opt.x = r.left;
            opt.y = r.top;
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE)
            save();
        else
            SetFocus(hwnd);
        return 0;
    case WM_SETTINGCHANGE:
        if (!opt.floating && hwnd == mainwin) {
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
            MoveWindow(hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
        }
        return 0;
    case WM_HELP:                               /* the caption's ? (floating) */
        help();
        return TRUE;
    case WM_CLOSE:
        save();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (hwnd == mainwin)
            PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/*
 * The command bar's parent, across the top of the panel: what comes from
 * the command bar goes to the game.  Its menus are checked and grayed as
 * they open; the ? is help and the X closes 2089.
 */
static LRESULT CALLBACK barproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITMENUPOPUP:
        if (cmdbar)
            menustate(CommandBar_GetMenu(cmdbar, 0));
        return 0;
    case WM_COMMAND:
        command(LOWORD(wp));
        SetFocus(mainwin);
        return 0;
    case WM_HELP:
        help();
        return TRUE;
    case WM_CLOSE:
        PostMessageW(mainwin, WM_CLOSE, 0, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/*
 * The window, in the form opt.floating asks for: full screen above the
 * taskbar, borderless; or a small window with a caption, ? and X.  Full
 * screen is a popup: a window that is neither popup nor child is an
 * overlapped one, which the emulator (NT's window manager underneath)
 * gives a caption whether asked or not.
 */
static HWND makewindow(void)
{
    RECT work;
    HWND w;
    HICON icon;

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (opt.floating)
        w = CreateWindowExW(WS_EX_CONTEXTHELP, CLASSNAME, L"2089",
                            WS_POPUP | WS_CAPTION | WS_SYSMENU,
                            work.left, work.top, 200, 220, NULL, NULL, hinst, NULL);
    else
        w = CreateWindowExW(0, CLASSNAME, L"2089", WS_POPUP, work.left, work.top,
                            work.right - work.left, work.bottom - work.top,
                            NULL, NULL, hinst, NULL);
    if (w == NULL)
        return NULL;
    if (opt.floating)
        fitfloat(w);
    layout(w);
    icon = (HICON) LoadImageW(hinst, MAKEINTRESOURCEW(IDI_2089), IMAGE_ICON, 16, 16, 0);
    if (icon)
        SendMessageW(w, WM_SETICON, ICON_SMALL, (LPARAM) icon);
    ShowWindow(w, SW_SHOW);
    return w;
}

static void cleanup(void)
{
    dropfonts();
    if (labelfont)
        DeleteObject(labelfont);
    if (valuefont)
        DeleteObject(valuefont);
    if (memdc) {
        SelectObject(memdc, oldbmp);
        DeleteObject(membmp);
        DeleteDC(memdc);
    }
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmdline, int show)
{
    WNDCLASSW wc;
    MSG msg;
    HWND other;

    (void) prev;
    (void) cmdline;
    (void) show;
    hinst = inst;

    /* One 2089 at a time, as CE programs go: bring the running one forward. */
    other = FindWindowW(CLASSNAME, NULL);
    if (other) {
        SetForegroundWindow(other);
        return 0;
    }

    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = winproc;
    wc.cbClsExtra = 0;
    wc.cbWndExtra = 0;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_2089));
    wc.hCursor = NULL;
    wc.hbrBackground = NULL;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = CLASSNAME;
    if (!RegisterClassW(&wc))
        return 1;
    wc.lpfnWndProc = barproc;
    wc.hIcon = NULL;
    wc.hbrBackground = (HBRUSH) (COLOR_BTNFACE + 1);
    wc.lpszClassName = BARCLASS;
    if (!RegisterClassW(&wc))
        return 1;
    InitCommonControls();

    load();
    labelfont = makefont(11, 0);
    valuefont = makefont(13, 1);
    mainwin = makewindow();
    if (mainwin == NULL)
        return 1;
    redraw();
    SetFocus(mainwin);

    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    cleanup();
    return (int) msg.wParam;
}
