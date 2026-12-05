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
#define W89_BUILD 23

/* The icon is 1, as in SQLite/CE and Palmweaver, which CE 2.0 shows well. */
#define IDI_2048    1
#define IDD_NUMBER  102
#define IDB_TOOLBAR 103             /* the command bar's button */
#define IDC_NUMBER  1001

#endif
