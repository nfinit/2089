/*
 * wince.c - 2048 for Windows CE: the H/PC, 640 x 240 and the like, from
 * Windows CE 2.0 up.
 *
 * Two ways to show the game, switched with Options > Floating Window (f):
 *
 *   - Full screen (the default): the board fills the screen above the
 *     taskbar, its tiles as wide as the screen makes them (about 100 x 48
 *     pixels on a 640 x 240 screen), with a panel beside it: a command bar
 *     (Game and Options menus, a button to float the board, ? and X), the
 *     score, the best score for the board size and the moves, a few lines
 *     about the game, and New and Size buttons (and Undo, below).
 *   - A floating window: square tiles in a small captioned window, which
 *     can be dragged about over other programs (and kept on top of them,
 *     Options > Always on Top).  The score is in the caption, with OK (back to
 *     full screen) and X.
 *
 * Play with the arrow keys (or w a s d, h j k l, 8 4 2 6), or drag the
 * stylus across the board.  Alt+tap anywhere, or Space, brings up the
 * menu (a plain tap does nothing: a short drag isn't taken for one).  The
 * other keys are the terminal frontends':
 * n new game, c black and white, ? help, q quit; and f for the floating
 * window.
 *
 * The game being played, the options and the best score for each board
 * size (as save strings, as ~/.2089 keeps them) are kept in the registry,
 * under HKEY_CURRENT_USER\Software\2089, so 2048 carries on where it left
 * off.
 *
 * Built with W89_SHARE 1 (resource.h), the Game menu also has Game
 * Number... (each new game's number, its seed: the same number deals the
 * same tiles) and Copy Game and Paste Game (the game as a save string, to
 * and from other 2089 programs through the clipboard; p copies).  They are
 * left out by default: the registry already keeps the game between
 * sessions, and few players want more.
 *
 * Built with W89_UNDO 1, there is undo, as the terminal frontends have it:
 * Options > Allow Undo turns it on, and then Game > Undo, an Undo button
 * on the panel and u take back the last move.  It's left out by default:
 * starting over is part of 2048.
 *
 * Windows CE 2.0 has a subset of Win32, and Unicode only.  This uses
 * nothing outside the subset: no TextOut (DrawTextW), no lines (FillRect),
 * no C library.  make wince-check compiles it against desktop Win32
 * headers with mingw-w64; the build itself is VC++ with the Windows CE
 * Toolkit (2048.dsp).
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
#ifndef SWP_FRAMECHANGED
#define SWP_FRAMECHANGED 0x0020
#endif
#ifndef WS_EX_CAPTIONOKBTN
#define WS_EX_CAPTIONOKBTN 0x80000000L
#endif

#define CLASSNAME L"2089"
#define BARCLASS  L"2089Bar"
#define REGKEY    L"Software\\2089"

/*
 * Commands: the panel's buttons and the menu's items.  Clear of IDOK and
 * IDCANCEL (1 and 2): the floating window's caption sends IDOK for its OK.
 */
#define C_NEW     101
#define C_SIZEBTN 102           /* the Size button: the size menu */
#define C_UNDO    103           /* W89_UNDO */
#define C_NUMBER  105
#define C_COPY    106
#define C_PASTE   107
#define C_UNDOOK  108           /* Allow Undo (W89_UNDO) */
#define C_FLOAT   109
#define C_ONTOP   110
#define C_BEST    111
#define C_HELP    112
#define C_ABOUT   113
#define C_EXIT    114
#define C_MONO    115
#define C_SIZE    130           /* + board size */

/* Posted to switch between full screen and floating, after whatever asked
   (the command bar's own button, say) is done with the window. */
#define W89_FLOAT (WM_USER + 1)

#define NBUTTONS (2 + W89_UNDO) /* New, Size, Undo: C_NEW + i */

#define NTILES 20               /* 2 to 524288, then one for all larger */
#define FRAME 2                 /* the sunken frame around the board */

#define DRAG 12                 /* pixels the stylus goes for a move */

/* ------------------------------------------------------------ state */

static HINSTANCE hinst;
static HWND mainwin;            /* the window, in whichever form */
static HWND button[NBUTTONS];   /* the panel's, full screen only */
static HWND barwin, cmdbar;     /* the panel's command bar, and its parent */
static int barw, barh;          /* that parent's size (barh 0 if none) */

static struct t89_game game;
#if W89_UNDO
static struct t89_game before;
static int canundo;             /* before holds the game before the last move */
#endif
static unsigned long number;    /* this game's number (its seed), */
static int known;               /* ... if it has one */
static const WCHAR *note;       /* something to say until the next move */
static int justwon;             /* the last move reached 2048 */

static struct {
#if W89_UNDO
    int undo;                   /* allowed */
#endif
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

/*
 * What memdc holds, so that a move redraws only what it changed.  whole
 * says it must all be drawn again (a new layout, a new scheme); drawn[] is
 * the tile each cell shows there.  Each tile up to NTILES - 1 (and the
 * empty cell, 0) is drawn once into a strip in tiledc, and copied from
 * there: a copy is all a tile costs after it first appears.
 */
static int whole = 1;
static DWORD lastpaint;         /* GetTickCount at the last WM_PAINT */
#define PAINTGAP 50             /* ms: paint at once if it's been this long */
static int drawn[T89_CELLS];
static HDC tiledc;
static HBITMAP tilebmp, oldtilebmp;
static int tilew, tileh;
static char tileready[NTILES];

/* Brushes, kept: making and deleting one per rectangle is slow on a device. */
#define NBRUSHES 64
static COLORREF brushcolor[NBRUSHES];
static HBRUSH brush[NBRUSHES];
static int nbrushes;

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
#if W89_UNDO
    opt.undo = getnum(k, L"Undo", 0) != 0;
#endif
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
#if W89_UNDO
    setnum(k, L"Undo", (unsigned long) opt.undo);
#endif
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
    HBRUSH b = NULL;
    int i;

    for (i = 0; i < nbrushes && b == NULL; i++)
        if (brushcolor[i] == c)
            b = brush[i];
    if (b == NULL && nbrushes < NBRUSHES && (b = CreateSolidBrush(c)) != NULL) {
        brushcolor[nbrushes] = c;
        brush[nbrushes++] = b;
    }
    SetRect(&r, x, y, x + w, y + h);
    if (b)
        FillRect(dc, &r, b);
    else if ((b = CreateSolidBrush(c)) != NULL) {     /* every slot taken */
        FillRect(dc, &r, b);
        DeleteObject(b);
    }
}

static void dropbrushes(void)
{
    while (nbrushes > 0)
        DeleteObject(brush[--nbrushes]);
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
 * own color, as Motif's tiles are in xm2048, and an empty cell sunk into
 * it.  In black and white, as the other frontends' mono style: 2 and 4
 * outlined, 8 to 64 outlined heavily, 128 to 1024 black, 2048 and up black
 * inside a white frame.
 */
static void drawtile(HDC dc, int x, int y, int exp)
{
    int t = exp > NTILES ? NTILES - 1 : exp - 1, len, thin, thick, w;
    COLORREF ink;
    HFONT was;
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
    was = (HFONT) SelectObject(dc, fontfor(dc, len));
    SetTextColor(dc, ink);
    SetRect(&r, x, y, x + cw, y + ch);
    DrawTextW(dc, s, len, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, was);              /* so that the font can go later */
}

/* A tile into memdc at x, y: from the strip, drawing it there first if
   it isn't yet; tiles past the strip, drawn each time. */
static void puttile(int x, int y, int exp)
{
    if (exp >= NTILES || tiledc == NULL) {
        drawtile(memdc, x, y, exp);
        return;
    }
    if (!tileready[exp]) {
        drawtile(tiledc, exp * cw, 0, exp);
        tileready[exp] = 1;
    }
    BitBlt(memdc, x, y, cw, ch, tiledc, exp * cw, 0, SRCCOPY);
}

/* Where cell i is. */
static void cellrect(int i, RECT *r)
{
    r->left = boardrc.left + gap + i % game.size * (cw + gap);
    r->top = boardrc.top + gap + i / game.size * (ch + gap);
    r->right = r->left + cw;
    r->bottom = r->top + ch;
}

/* The board, in a sunken frame around it. */
static void drawboard(HDC dc)
{
    RECT r;
    int i;

    sysedge(dc, boardrc.left - FRAME, boardrc.top - FRAME,
            boardrc.right - boardrc.left + 2 * FRAME, boardrc.bottom - boardrc.top + 2 * FRAME);
    fill(dc, boardrc.left, boardrc.top, boardrc.right - boardrc.left,
         boardrc.bottom - boardrc.top, opt.mono ? GREY : GAMEBOARD);
    for (i = 0; i < game.size * game.size; i++) {
        cellrect(i, &r);
        puttile(r.left, r.top, game.cell[i]);
        drawn[i] = game.cell[i];
    }
}

/* A sunken field with a number in it, right-aligned. */
static void field(HDC dc, int x, int y, int w, int h, const WCHAR *s)
{
    RECT r;

    fill(dc, x, y, w, h, WHITE);
    sysedge(dc, x, y, w, h);
    SetRect(&r, x + 2, y + 1, x + w - 5, y + h - 1);
    SelectObject(dc, valuefont);
    SetTextColor(dc, BLACK);
    DrawTextW(dc, s, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}

/* The panel's layout: a margin, the label column, rows, the buttons. */
#define PM 6                    /* margin */
#define PLABEL 46               /* label column */
#define PROW 24                 /* a row of the fields */
#define NFIELDS 3               /* Score, Best, Moves */
#define STATUSLEN 160           /* the text under them, its NUL too */
#define PFIELD 20               /* a field's height */
#define PBUTTON 24              /* a button's height */

static int over(void)
{
    return t89_over(&game);
}

/* What to say about the game, under its numbers on the panel. */
static void about(WCHAR *line)
{
    WCHAR *p = line;

    if (note)
        p = put(p, note);
    else if (over())
        p = put(p, L"No moves left!");
    else if (game.moves == 0)
        p = put(p, L"Use the arrow keys or drag the stylus across the board to play");
    *p = 0;
}

static int buttontop(void);

/*
 * The panel under its command bar: the score, the best score and the moves
 * in sunken fields, then what there is to say about the game.  All of it
 * if all is set; otherwise only the fields and the status text that
 * changed since it was last drawn, each part drawn marked for painting.
 * Text is slow to draw on a device, and a move changes two or three
 * fields.
 */
static void drawpanel(HDC dc, int all)
{
    static const WCHAR *label[NFIELDS] = { L"Score", L"Best", L"Moves" };
    static WCHAR shown[NFIELDS][16], shownline[STATUSLEN];
    WCHAR value[NFIELDS][16], line[STATUSLEN];
    RECT r;
    HFONT was;
    int i, j, x = panelx + PM, w = width - panelx - 2 * PM, top = barh + 4;

    putnum(value[0], game.score, 1);
    putnum(value[1], bestscore[game.size] > game.score ? bestscore[game.size] : game.score, 1);
    putnum(value[2], game.moves, 1);
    about(line);
    was = (HFONT) SelectObject(dc, labelfont);
    SetBkMode(dc, TRANSPARENT);
    if (all)
        syscolor(dc, panelx, barh, width - panelx, height - barh, COLOR_BTNFACE);
    for (i = 0; i < NFIELDS; i++) {
        if (all) {
            SelectObject(dc, labelfont);
            SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
            SetRect(&r, x, top + i * PROW, x + PLABEL, top + i * PROW + PFIELD);
            DrawTextW(dc, label[i], -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else {
            for (j = 0; value[i][j] && value[i][j] == shown[i][j]; j++)
                ;
            if (value[i][j] == shown[i][j])
                continue;
        }
        field(dc, x + PLABEL, top + i * PROW, w - PLABEL, PFIELD, value[i]);
        put(shown[i], value[i]);
        if (!all) {
            SetRect(&r, x + PLABEL, top + i * PROW, x + w, top + i * PROW + PFIELD);
            InvalidateRect(mainwin, &r, FALSE);
        }
    }
    for (j = 0; line[j] && line[j] == shownline[j]; j++)
        ;
    if (all || line[j] != shownline[j]) {
        SetRect(&r, x, top + NFIELDS * PROW + 2, x + w, buttontop() - 4);
        if (!all) {
            syscolor(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, COLOR_BTNFACE);
            InvalidateRect(mainwin, &r, FALSE);
        }
        SelectObject(dc, labelfont);
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        DrawTextW(dc, line, -1, &r, DT_LEFT | DT_WORDBREAK);
        put(shownline, line);
    }
    SelectObject(dc, was);
}

/* The whole client area, into memdc. */
static void render(void)
{
    syscolor(memdc, 0, 0, width, height, COLOR_BTNFACE);
    SetBkMode(memdc, TRANSPARENT);
    drawboard(memdc);
    if (!opt.floating)
        drawpanel(memdc, 1);
    whole = 0;
}

/* The caption: the score in it when floating, where the panel isn't. */
static void caption(void)
{
    static WCHAR last[48];
    static HWND lastwin;
    WCHAR s[48], *p = s;
    int i;

    if (opt.floating) {
        p = put(p, over() ? L"Over: " : justwon ? L"2048! " : L"2048: ");
        putnum(p, game.score, 1);
    } else
        put(p, L"2048");
    /* only when it changes: the taskbar redraws its button each time */
    for (i = 0; s[i] && s[i] == last[i]; i++)
        ;
    if (s[i] == last[i] && lastwin == mainwin)
        return;
    put(last, s);
    lastwin = mainwin;
    SetWindowTextW(mainwin, s);
}

/*
 * Show the game as it now stands: the cells that changed and the panel's
 * changed parts into memdc, and those parts of the window painted.
 */
static void redraw(void)
{
    RECT r;
    int i;

    caption();
    if (whole || memdc == NULL) {
        whole = 1;
        InvalidateRect(mainwin, NULL, FALSE);
        return;
    }
    for (i = 0; i < game.size * game.size; i++)
        if (drawn[i] != game.cell[i]) {
            cellrect(i, &r);
            puttile(r.left, r.top, game.cell[i]);
            drawn[i] = game.cell[i];
            InvalidateRect(mainwin, &r, FALSE);
        }
    if (!opt.floating)
        drawpanel(memdc, 0);
    /*
     * Paint now if the last paint was long enough ago, so that keys
     * pressed in a hurry show as they go, a frame at least every PAINTGAP
     * milliseconds, instead of all at the end; keys faster than that are
     * played meanwhile, and the next paint catches up.
     */
    if (GetTickCount() - lastpaint >= PAINTGAP)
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
 * (W89_UNDO) above them if it's allowed.
 */
static void placebuttons(void)
{
    int x = panelx + PM, w = width - panelx - 2 * PM, half = (w - 4) / 2;
    int y2 = height - PM - PBUTTON, y1 = y2 - PBUTTON - 4;

    if (button[0] == NULL)
        return;
    MoveWindow(button[0], x, y2, half, PBUTTON, TRUE);
    MoveWindow(button[1], x + w - half, y2, half, PBUTTON, TRUE);
#if W89_UNDO
    MoveWindow(button[2], x, y1, w, PBUTTON, TRUE);
    ShowWindow(button[2], opt.undo ? SW_SHOW : SW_HIDE);
#else
    (void) y1;
#endif
}

/* Where the buttons start: the status lines end above them. */
static int buttontop(void)
{
#if W89_UNDO
    if (opt.undo)
        return height - PM - 2 * PBUTTON - 4;
#endif
    return height - PM - PBUTTON;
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
    static const TBBUTTON zero;
    TBBUTTON tb[2];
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
    /* after the menus, a gap, and a button to float the board in a window */
    tb[0] = zero;
    tb[0].fsStyle = TBSTYLE_SEP;
    tb[0].iBitmap = 6;
    tb[1] = zero;
    tb[1].iBitmap = CommandBar_AddBitmap(cmdbar, hinst, IDB_TOOLBAR, 1, 0, 0);
    tb[1].idCommand = C_FLOAT;
    tb[1].fsState = TBSTATE_ENABLED;
    tb[1].fsStyle = TBSTYLE_BUTTON;
    CommandBar_AddButtons(cmdbar, 2, tb);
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
    int n = game.size, ax, ay, aw, ah, bw, bh, pw, i;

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
    whole = 1;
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
    if (memdc && (tiledc == NULL || tilew != cw * NTILES || tileh != ch)) {
        if (tiledc == NULL) {
            tiledc = CreateCompatibleDC(memdc);
            if (tiledc)
                SetBkMode(tiledc, TRANSPARENT);
        }
        if (tilebmp) {
            SelectObject(tiledc, oldtilebmp);
            DeleteObject(tilebmp);
        }
        tilew = cw * NTILES;
        tileh = ch;
        dc = GetDC(hwnd);
        tilebmp = tiledc ? CreateCompatibleBitmap(dc, tilew, tileh) : NULL;
        ReleaseDC(hwnd, dc);
        if (tilebmp)
            oldtilebmp = (HBITMAP) SelectObject(tiledc, tilebmp);
        else if (tiledc) {
            DeleteDC(tiledc);           /* no strip: tiles are drawn each time */
            tiledc = NULL;
        }
    }
    for (i = 0; i < NTILES; i++)
        tileready[i] = 0;
    if (!opt.floating) {
        makebar(hwnd);
        placebuttons();
        sizelabel();
    }
}

/*
 * The screen less the taskbar.  SPI_GETWORKAREA should be that, but on a
 * device (an HP 620LX) the floating window it placed came down over the
 * taskbar, so the taskbar (HHTaskBar, along the bottom on an H/PC) is
 * measured too and the lower of the two edges wins.
 */
static void workarea(RECT *work)
{
    RECT tb;
    HWND bar;

    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, work, 0)) {
        work->left = work->top = 0;
        work->right = GetSystemMetrics(SM_CXSCREEN);
        work->bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    bar = FindWindowW(L"HHTaskBar", NULL);
    if (bar && GetWindowRect(bar, &tb) && tb.top > work->top && tb.top < work->bottom
        && tb.bottom >= work->bottom - 2)
        work->bottom = tb.top;
}

/* The floating window, sized to its board and kept on the screen. */
static void fitfloat(HWND hwnd)
{
    RECT win, cli, work;
    int side = floatside(game.size), w, h, x, y;

    GetWindowRect(hwnd, &win);
    GetClientRect(hwnd, &cli);
    workarea(&work);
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
#if W89_UNDO
    canundo = 0;
#endif
    justwon = 0;
    note = NULL;
    reshape();
}

/*
 * New Game: all right to drop the game being played?  Asks only if it's
 * under way.  Choosing a size, a game number or a pasted game is
 * deliberate enough not to ask.
 */
static int mayend(void)
{
    if (game.moves == 0 || over())
        return 1;
    return MessageBoxW(mainwin, L"Start a new game?", L"2048", MB_YESNO | MB_ICONQUESTION) == IDYES;
}

static void play(int dir)
{
#if W89_UNDO
    struct t89_game was;
#endif
    struct t89_result r;

#if W89_UNDO
    was = game;
#endif
    if (!t89_move(&game, dir, &r))
        return;
#if W89_UNDO
    before = was;
    canundo = 1;
#endif
    justwon = (r.events & T89_EV_WON) != 0;
    note = justwon ? L"2048! Keep going if you like." : NULL;
    noterecord();
    redraw();
}

#if W89_UNDO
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
#endif

#if W89_SHARE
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
    note = L"Game copied";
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
        MessageBoxW(mainwin, L"No valid 2048 game in the clipboard", L"2048",
                    MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    game = g;
    known = 0;
#if W89_UNDO
    canundo = 0;
#endif
    note = L"Loaded copied game";
    noterecord();
    reshape();
}

#endif

/* ------------------------------------------------------------ dialogs */

/* Center a dialog on the screen (DS_CENTER may not be there). */
static void center(HWND dlg)
{
    RECT r, work;
    int w, h;

    GetWindowRect(dlg, &r);
    workarea(&work);
    w = r.right - r.left;
    h = r.bottom - r.top;
    SetWindowPos(dlg, NULL, work.left + (work.right - work.left - w) / 2,
                 work.top + (work.bottom - work.top - h) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

#if W89_SHARE
static unsigned long asked;     /* the number typed in */

/* Game Number: 0 to 4294967295, as 2048 -r takes. */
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
                MessageBoxW(dlg, L"A game number is 0 to 4294967295", L"2048",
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
    if (r == 1)
        deal(game.size, asked);
}
#endif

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
    MessageBoxW(mainwin, s, L"2048", MB_OK);
}

/* Help, from ? (on the command bar), the menu or the ? key. */
static void help(void)
{
    WCHAR s[640], *p = s;      /* in pieces, each within C89's 509 characters */

    p = put(p, L"2048 is simple: slide the tiles in any direction, and matching tiles "
               L"that meet merge into one. Reach 2048 to win, then keep going for a "
               L"higher score.\n\n"
               L"Use the arrow keys, WASD, HJKL, or drag the stylus across the "
               L"board.\n\n");
    put(p, L"Alt+tap the board, or press Space, for the menu.\n"
           L"Other keys: N new game, "
#if W89_UNDO
           L"U undo (with Options > Allow Undo), "
#endif
           L"F toggle floating window, C toggle color, "
#if W89_SHARE
           L"P copy the game to the clipboard, "
#endif
           L"? help, Q quit");
    MessageBoxW(mainwin, s, L"2048 Help", MB_OK);
}

/* The processor the program was built for, for About 2048's build line. */
#if defined(_WIN32_WCE_EMULATION)
#define W89_CPU L" (emulator)"
#elif defined(SH3) || defined(_SH3_)
#define W89_CPU L" (SH3)"
#elif defined(MIPS) || defined(_MIPS_)
#define W89_CPU L" (MIPS)"
#elif defined(ARM) || defined(_ARM_)
#define W89_CPU L" (ARM)"
#else
#define W89_CPU L""
#endif

static HFONT titlefont;         /* About 2048's name, bold and larger */

/*
 * About 2048: the icon and name, then the description, versions, home and
 * credits, as wince.rc lays them out; the versions are filled in here.
 */
static BOOL CALLBACK aboutproc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    WCHAR s[40], *p;
    static const LOGFONTW zero;
    LOGFONTW lf = zero;
    HDC dc;

    (void) lp;
    switch (msg) {
    case WM_INITDIALOG:
        center(dlg);
        p = put(s, L"2089 ");
        widen(p, T89_VERSION);
        SetDlgItemTextW(dlg, IDC_ENGINE, s);
        p = putnum(s, W89_BUILD, 0);
        put(p, W89_CPU);
        SetDlgItemTextW(dlg, IDC_BUILD, s);
        /* 12-point Tahoma, made outright: one copied from the dialog's font didn't take on CE */
        dc = GetDC(dlg);
        lf.lfHeight = -(12 * GetDeviceCaps(dc, LOGPIXELSY) / 72);
        ReleaseDC(dlg, dc);
        lf.lfWeight = FW_BOLD;
        lf.lfCharSet = DEFAULT_CHARSET;
        put(lf.lfFaceName, L"Tahoma");
        titlefont = CreateFontIndirectW(&lf);
        if (titlefont)
            SendMessageW(GetDlgItem(dlg, IDC_TITLE), WM_SETFONT, (WPARAM) titlefont, TRUE);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    case WM_DESTROY:
        if (titlefont) {
            DeleteObject(titlefont);
            titlefont = NULL;
        }
        break;
    }
    return FALSE;
}

static void showabout(void)
{
    DialogBoxParamW(hinst, MAKEINTRESOURCEW(IDD_ABOUT), mainwin, (DLGPROC) aboutproc, 0);
    SetFocus(mainwin);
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
    AppendMenuW(m, MF_STRING, C_NEW, L"New Game\tN");
#if W89_SHARE
    AppendMenuW(m, MF_STRING, C_NUMBER, L"Game Number...");
#endif
    AppendMenuW(m, MF_POPUP, (UINT) sizemenu(), L"Board Size");
#if W89_UNDO
    AppendMenuW(m, MF_STRING, C_UNDO, L"Undo\tU");
#endif
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
#if W89_SHARE
    AppendMenuW(m, MF_STRING, C_COPY, L"Copy Game\tP");
    AppendMenuW(m, MF_STRING, C_PASTE, L"Paste Game");
#endif
    AppendMenuW(m, MF_STRING, C_BEST, L"Best Scores...");
}

static HMENU optionsmenu(void)
{
    HMENU o = CreatePopupMenu();

#if W89_UNDO
    AppendMenuW(o, MF_STRING, C_UNDOOK, L"Allow Undo");
#endif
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
#if W89_UNDO
    enable(m, C_UNDO, opt.undo && canundo);
    check(m, C_UNDOOK, opt.undo);
#endif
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
    AppendMenuW(g, MF_STRING, C_ABOUT, L"About 2048...");
    AppendMenuW(g, MF_STRING, C_EXIT, L"Exit\tQ");
    AppendMenuW(bar, MF_POPUP, (UINT) g, L"Game");
    AppendMenuW(bar, MF_POPUP, (UINT) optionsmenu(), L"Options");
    return bar;
}

/*
 * The menu that Alt+tap or Space brings up, the floating window's only
 * one: all of the menu bar's, kept short enough for a 240-line screen.
 */
static HMENU mainmenu(void)
{
    HMENU m = CreatePopupMenu();

    gameitems(m);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_POPUP, (UINT) optionsmenu(), L"Options");
    AppendMenuW(m, MF_STRING, C_HELP, L"Help\t?");
    AppendMenuW(m, MF_STRING, C_ABOUT, L"About 2048...");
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
    int i;

    switch (c) {
    case C_NEW:
        if (mayend())
            deal(game.size, newseed(game.rng));
        break;
    case C_SIZEBTN:
        if (button[1]) {
            m = sizemenu();
            menustate(m);
            popbutton(m, button[1]);
        }
        break;
#if W89_UNDO
    case C_UNDO:    undo(); break;
#endif
#if W89_SHARE
    case C_NUMBER:  asknumber(); break;
    case C_COPY:    copysave(); break;
    case C_PASTE:   pastesave(); break;
#endif
#if W89_UNDO
    case C_UNDOOK:
        opt.undo = !opt.undo;
        whole = 1;                      /* the status text's room changes */
        if (!opt.floating)
            placebuttons();
        redraw();
        break;
#endif
    case C_FLOAT:   PostMessageW(mainwin, W89_FLOAT, 0, 0); break;
    case C_ONTOP:
        opt.ontop = !opt.ontop;
        if (opt.floating)
            SetWindowPos(mainwin, opt.ontop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE);
        break;
    case C_MONO:
        opt.mono = !opt.mono;
        for (i = 0; i < NTILES; i++)
            tileready[i] = 0;
        whole = 1;
        redraw();
        break;
    case C_BEST:    showbest(); break;
    case C_HELP:    help(); break;
    case C_ABOUT:   showabout(); break;
    case C_EXIT:    PostMessageW(mainwin, WM_CLOSE, 0, 0); break;
    default:
        if (c >= C_SIZE + T89_MINSIZE && c <= C_SIZE + T89_MAXSIZE) {
            if (c - C_SIZE != game.size)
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
#if W89_UNDO
    case L'u': undo(); break;
#endif
    case L'n': command(C_NEW); break;
#if W89_SHARE
    case L'p': copysave(); break;
#endif
    case L'?': help(); break;
    case L'c':
        command(C_MONO);
        break;
    case L'f': command(C_FLOAT); break;
    case L'q': PostMessageW(mainwin, WM_CLOSE, 0, 0); break;
    case L' ': popup(mainmenu(), boardrc.left, boardrc.top); break;
    }
}

static LRESULT CALLBACK winproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static const WCHAR *names[NBUTTONS] = {
        L"New", L"Size"
#if W89_UNDO
        , L"Undo"
#endif
    };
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
            if (whole)
                render();
            lastpaint = GetTickCount();
            BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
                   ps.rcPaint.bottom - ps.rcPaint.top, memdc, ps.rcPaint.left,
                   ps.rcPaint.top, SRCCOPY);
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
                /* at once: a stylus still moving would hold WM_PAINT off */
                UpdateWindow(hwnd);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (dragging) {
            dragging = 0;
            ReleaseCapture();     /* a tap without a drag does nothing */
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {               /* the floating window's OK */
            if (opt.floating)
                command(C_FLOAT);
            return 0;
        }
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
            workarea(&r);
            MoveWindow(hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
        }
        return 0;
    case W89_FLOAT:
        if (hwnd == mainwin)
            setfloating(!opt.floating);
        return 0;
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
 * they open; the ? is help and the X closes 2048.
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
 * taskbar, borderless; or a small window with a caption, OK (back to full
 * screen) and X.
 *
 * Both are overlapped windows (neither popup nor child), as CE programs'
 * main windows are: the taskbar gives a button to those and not to popups.
 * Full screen is made as Palmweaver's main window is, with no style and
 * CW_USEDEFAULT, which has no caption on a device.  The emulator gives an
 * overlapped window a caption whatever it asks for (NT's window manager is
 * underneath), so a caption that turns up anyway is taken off, and the
 * window is then put above the taskbar.
 */
static HWND makewindow(void)
{
    RECT work;
    HWND w;
    HICON icon;
    LONG style;

    workarea(&work);
    if (opt.floating)
        w = CreateWindowExW(WS_EX_CAPTIONOKBTN, CLASSNAME, L"2048", WS_CAPTION | WS_SYSMENU,
                            work.left, work.top, 200, 220, NULL, NULL, hinst, NULL);
    else
        w = CreateWindowExW(0, CLASSNAME, L"2048", 0, CW_USEDEFAULT, CW_USEDEFAULT,
                            CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, hinst, NULL);
    if (w == NULL)
        return NULL;
    if (opt.floating)
        fitfloat(w);
    else {
        style = GetWindowLongW(w, GWL_STYLE);
        if (style & WS_CAPTION)
            SetWindowLongW(w, GWL_STYLE, style & ~(LONG) WS_CAPTION);
        SetWindowPos(w, NULL, work.left, work.top, work.right - work.left,
                     work.bottom - work.top, SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    layout(w);
    icon = (HICON) LoadImageW(hinst, MAKEINTRESOURCEW(IDI_2048), IMAGE_ICON, 16, 16, 0);
    if (icon)
        SendMessageW(w, WM_SETICON, ICON_SMALL, (LPARAM) icon);
    ShowWindow(w, SW_SHOW);
    return w;
}

static void cleanup(void)
{
    if (tiledc) {
        SelectObject(tiledc, oldtilebmp);
        DeleteObject(tilebmp);
        DeleteDC(tiledc);
    }
    dropbrushes();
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

    /* One 2048 at a time, as CE programs go: bring the running one forward. */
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
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_2048));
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
