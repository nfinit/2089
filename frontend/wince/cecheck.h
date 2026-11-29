/*
 * cecheck.h - force-included by make wince-check, which compiles the
 * Windows CE frontend against desktop Win32 headers (mingw-w64) to catch
 * C89 slips and type errors without the CE toolkit.  Nothing built with it
 * is linked or run: it says nothing about whether CE 2.0 has a function.
 *
 * Author: Claude Opus 5.5 (claude-opus-5-5), November 2026.
 * MIT License; see LICENSE.
 */

#ifndef W89_CECHECK_H
#define W89_CECHECK_H

#include <windows.h>
#include <commctrl.h>

/* CE's WinMain takes an LPWSTR command line; the desktop's, an LPSTR. */
#define WinMain w89_winmain
int WINAPI w89_winmain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmdline, int show);

/* The command bar, CE's alone (commctrl.h there), as the CE SDK has it. */
#define CMDBAR_HELP 0x0001
#define CMDBAR_OK   0x0002
HWND WINAPI CommandBar_Create(HINSTANCE hInst, HWND hwndParent, int idCmdBar);
BOOL WINAPI CommandBar_InsertMenubarEx(HWND hwndCB, HINSTANCE hInst, LPTSTR pszMenu, WORD iButton);
BOOL WINAPI CommandBar_AddAdornments(HWND hwndCB, DWORD dwFlags, DWORD dwReserved);
int WINAPI CommandBar_Height(HWND hwndCB);
HMENU WINAPI CommandBar_GetMenu(HWND hwndCB, WORD iButton);
int WINAPI CommandBar_AddBitmap(HWND hwndCB, HINSTANCE hInst, int idBitmap, int iNumImages,
                                int iImageWidth, int iImageHeight);
BOOL WINAPI CommandBar_AddButtons(HWND hwndCB, UINT uNumButtons, LPTBBUTTON lpButtons);

/*
 * Words Microsoft's own headers (rpcndr.h, by way of windows.h) make
 * macros and mingw-w64's don't: a variable named small is a char
 * declaration to VC++.  Defined here so that using one fails here too.
 */
#ifndef small
#define small char
#endif
#ifndef hyper
#define hyper __int64
#endif
#ifndef near
#define near
#endif
#ifndef far
#define far
#endif
#ifndef interface
#define interface struct
#endif

#endif
