/* The launcher's games (plans/13-gui.md). Plain C, no SDL.
 *
 * Every game built lives in its own folder under the library root:
 *   ROOT/Games/NAME/NAME.app     the game (made by scripts/mkapp.sh)
 *   ROOT/Games/NAME/cover.png    its picture, for the case and the TV
 *   ROOT/Games/NAME/game.txt     key=value lines (below)
 *   ROOT/Games/NAME/build.log    what the build printed
 * game.txt: name, title (from the disc), product, version, disc (the
 * file it was built from), built and played (seconds since 1970).
 */
#ifndef LIBRARY_H
#define LIBRARY_H

#include <stddef.h>
#include <stdint.h>

#define LIB_MAX 512

typedef struct {
    char name[64];
    char title[120];
    char product[16], version[8];
    char disc[1024];
    long long built, played;
    char dir[1100];               /* ROOT/Games/NAME */
    int  app_ok;                  /* NAME.app is there */
} Game;

typedef struct {
    char root[1024];
    Game games[LIB_MAX];
    int  count;
} Library;

/* Read every game under root (made if missing), last played first, then
 * last built. Returns 0, or -1 if the folder cannot be made. */
int  lib_scan(Library *l, const char *root);

/* game.txt */
int  lib_read_info(const char *path, Game *g);
int  lib_write_info(const char *path, const Game *g);

/* Mark a game as played now (or at `when`) and write its game.txt. */
int  lib_played(Game *g, long long when);

/* A name for an app from a disc's title: letters, digits, spaces, - _ .
 * kept, runs of spaces made one, words in title case, at most 40
 * characters; "Saturn Game" if nothing is left. */
void lib_name_from_title(const char *title, char *out, size_t len);

/* The name made unique in the library: "Name", "Name 2", "Name 3", ...
 * A game built from the same disc file keeps its name (rebuilt). */
void lib_unique_name(const Library *l, const char *base, const char *disc, char *out, size_t len);

/* Take a game off the shelf: its folder is deleted (the disc file it was
 * built from is not touched). 0 or -1. */
int  lib_remove(const Game *g);

/* Paths inside a game's folder */
void lib_app_path(const Game *g, char *out, size_t len);
void lib_cover_path(const Game *g, char *out, size_t len);

/* Shelf pages: SHELF_PER_PAGE cases a page */
#define SHELF_ROWS 2
#define SHELF_COLS 16
#define SHELF_PER_PAGE (SHELF_ROWS * SHELF_COLS)
int  lib_pages(const Library *l);

#endif
