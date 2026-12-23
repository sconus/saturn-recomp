/* The launcher's games (library.h, plans/13-gui.md). */
#define _XOPEN_SOURCE 700
#include "library.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

static int make_dirs(const char *p)
{
    char buf[1100];
    snprintf(buf, sizeof buf, "%s", p);
    for (char *q = buf + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(buf, 0755); *q = '/'; }
    mkdir(buf, 0755);
    struct stat st;
    return stat(buf, &st) == 0 && S_ISDIR(st.st_mode) ? 0 : -1;
}

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = 0;
}

int lib_read_info(const char *path, Game *g)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[1200];
    while (fgets(line, sizeof line, f)) {
        trim(line);
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (!strcmp(k, "name")) snprintf(g->name, sizeof g->name, "%s", v);
        else if (!strcmp(k, "title")) snprintf(g->title, sizeof g->title, "%s", v);
        else if (!strcmp(k, "product")) snprintf(g->product, sizeof g->product, "%s", v);
        else if (!strcmp(k, "version")) snprintf(g->version, sizeof g->version, "%s", v);
        else if (!strcmp(k, "disc")) snprintf(g->disc, sizeof g->disc, "%s", v);
        else if (!strcmp(k, "built")) g->built = atoll(v);
        else if (!strcmp(k, "played")) g->played = atoll(v);
    }
    fclose(f);
    return g->name[0] ? 0 : -1;
}

int lib_write_info(const char *path, const Game *g)
{
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fprintf(f, "name=%s\ntitle=%s\nproduct=%s\nversion=%s\ndisc=%s\nbuilt=%lld\nplayed=%lld\n",
            g->name, g->title, g->product, g->version, g->disc, g->built, g->played);
    if (fclose(f) || rename(tmp, path)) { remove(tmp); return -1; }
    return 0;
}

void lib_app_path(const Game *g, char *out, size_t len) { snprintf(out, len, "%s/%s.app", g->dir, g->name); }
void lib_cover_path(const Game *g, char *out, size_t len) { snprintf(out, len, "%s/cover.png", g->dir); }

static int by_recent(const void *a, const void *b)
{
    const Game *x = a, *y = b;
    long long kx = x->played > x->built ? x->played : x->built;
    long long ky = y->played > y->built ? y->played : y->built;
    if (kx != ky) return kx > ky ? -1 : 1;
    return strcmp(x->name, y->name);
}

int lib_scan(Library *l, const char *root)
{
    if (root != l->root) snprintf(l->root, sizeof l->root, "%s", root);
    l->count = 0;
    char games[1100];
    snprintf(games, sizeof games, "%s/Games", root);
    if (make_dirs(games)) return -1;
    DIR *d = opendir(games);
    if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d)) && l->count < LIB_MAX) {
        if (e->d_name[0] == '.') continue;
        Game *g = &l->games[l->count];
        memset(g, 0, sizeof *g);
        snprintf(g->dir, sizeof g->dir, "%s/%s", games, e->d_name);
        char info[1200];
        snprintf(info, sizeof info, "%s/game.txt", g->dir);
        if (lib_read_info(info, g)) continue;
        char app[1200];
        lib_app_path(g, app, sizeof app);
        struct stat st;
        g->app_ok = stat(app, &st) == 0;
        l->count++;
    }
    closedir(d);
    qsort(l->games, (size_t)l->count, sizeof l->games[0], by_recent);
    return 0;
}

int lib_played(Game *g, long long when)
{
    g->played = when ? when : (long long)time(NULL);
    char info[1200];
    snprintf(info, sizeof info, "%s/game.txt", g->dir);
    return lib_write_info(info, g);
}

void lib_name_from_title(const char *title, char *out, size_t len)
{
    /* words: runs of letters, digits, - _ . with - _ . trimmed off their
     * ends (so no name starts with '.' or '-': a hidden file, an option) */
    char buf[64];
    size_t n = 0;
    const char *p = title;
    while (*p && n < 40) {
        while (*p && !(isalnum((unsigned char)*p) || *p == '-' || *p == '_' || *p == '.')) p++;
        const char *w = p;
        while (*p && (isalnum((unsigned char)*p) || *p == '-' || *p == '_' || *p == '.')) p++;
        const char *e = p;
        while (w < e && (*w == '-' || *w == '_' || *w == '.')) w++;
        while (e > w && (e[-1] == '-' || e[-1] == '_' || e[-1] == '.')) e--;
        if (w == e) continue;
        if (n && n + 1 + (size_t)(e - w) > 40) break;      /* whole words only */
        if (n) buf[n++] = ' ';
        for (const char *c = w; c < e && n < 40; c++)
            buf[n++] = (char)(c == w ? toupper((unsigned char)*c) : tolower((unsigned char)*c));
    }
    while (n && buf[n - 1] == ' ') n--;
    buf[n] = 0;
    snprintf(out, len, "%s", n ? buf : "Saturn Game");
}

void lib_unique_name(const Library *l, const char *base, const char *disc, char *out, size_t len)
{
    for (int k = 1; k < 1000; k++) {
        char cand[80];
        if (k == 1) snprintf(cand, sizeof cand, "%s", base);
        else snprintf(cand, sizeof cand, "%.70s %d", base, k);
        int clash = 0;
        for (int i = 0; i < l->count; i++)
            if (!strcasecmp(l->games[i].name, cand)) {
                if (disc && !strcmp(l->games[i].disc, disc)) { snprintf(out, len, "%s", cand); return; }
                clash = 1;
            }
        if (!clash) { snprintf(out, len, "%s", cand); return; }
    }
    snprintf(out, len, "%s", base);
}

static int rm_one(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st; (void)flag; (void)ftw;
    return remove(path);
}

int lib_remove(const Game *g)
{
    /* only ever a folder in the library's Games folder */
    if (!strstr(g->dir, "/Games/") || strstr(g->dir, "/../")) return -1;
    return nftw(g->dir, rm_one, 16, FTW_DEPTH | FTW_PHYS);
}

int lib_pages(const Library *l)
{
    return l->count ? (l->count + SHELF_PER_PAGE - 1) / SHELF_PER_PAGE : 1;
}
