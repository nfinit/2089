/*
 * resource.h - resource IDs for the Windows CE frontend (wince.c, wince.rc).
 *
 * Author: Claude Opus 5.5 (claude-opus-5-5), November 2026.
 * MIT License; see LICENSE.
 */

#ifndef W89_RESOURCE_H
#define W89_RESOURCE_H

/*
 * The build, shown in About 2048 after the core's version.  Raise it for
 * every copy taken to the build machine, so that the program on the
 * device says which source it came from.
 */
#define W89_BUILD 31

/*
 * 1 for Game Number..., Copy Game and Paste Game in the Game menu: game
 * numbers (the same number deals the same tiles) and save strings through
 * the clipboard.  0, the default, leaves them out; the registry keeps the
 * game between sessions either way.
 */
#ifndef W89_SHARE
#define W89_SHARE 0
#endif

/*
 * 1 for undo: Options > Allow Undo, then Game > Undo, the panel's Undo
 * button and the U key take back the last move.  0, the default, leaves
 * it out; starting over is part of 2048.
 */
#ifndef W89_UNDO
#define W89_UNDO 0
#endif

/* The icon is 1, as in SQLite/CE and Palmweaver, which CE 2.0 shows well. */
#define IDI_2048    1
#define IDD_NUMBER  102
#define IDB_TOOLBAR 103             /* the command bar's button */
#define IDD_ABOUT   104
#define IDC_NUMBER  1001
#define IDC_TITLE   1002            /* About 2048's name, set in bold */
#define IDC_ENGINE  1003
#define IDC_BUILD   1004

#endif
