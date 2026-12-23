/* Building a game from a dropped disc (build.h, plans/13-gui.md). */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include "build.h"
#include "../runtime/disc/disc.h"
#include "../runtime/disc/ip.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

static int run_quiet(char *const argv[])
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
        execv(argv[0], argv);
        _exit(127);
    }
    int st;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int build_tools(const char *kit)
{
    const char *cc = getenv("SATURN_RECOMP_CC");
    if (cc) {
        if (!*cc || !exists(cc)) return BUILD_NO_CC;
    } else {
#ifdef __APPLE__
        /* /usr/bin/cc is there even without the Command Line Tools (it
         * offers to install them): ask xcode-select where they are */
        char *argv[] = { "/usr/bin/xcode-select", "-p", NULL };
        if (run_quiet(argv) != 0) return BUILD_NO_CC;
#else
        if (!exists("/usr/bin/cc")) return BUILD_NO_CC;
#endif
    }
    const char *pre = getenv("SDL3_PREFIX");
    char p[1100];
    if (pre && *pre) {
        snprintf(p, sizeof p, "%s/include/SDL3/SDL.h", pre);
        return exists(p) ? BUILD_OK : BUILD_NO_SDL;
    }
    snprintf(p, sizeof p, "%s/sdl3/include/SDL3/SDL.h", kit);
    if (exists(p)) return BUILD_OK;
    if (exists("/opt/homebrew/include/SDL3/SDL.h") || exists("/usr/local/include/SDL3/SDL.h")) return BUILD_OK;
    return BUILD_NO_SDL;
}

static void upper(char *s)
{
    for (; *s; s++) *s = (char)toupper((unsigned char)*s);
}

static int make_dirs(const char *p)
{
    char buf[1100];
    snprintf(buf, sizeof buf, "%s", p);
    for (char *q = buf + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(buf, 0755); *q = '/'; }
    mkdir(buf, 0755);
    return exists(buf) ? 0 : -1;
}

int build_start(Build *b, const Library *l, const char *kit, const char *disc, unsigned frames)
{
    memset(b, 0, sizeof *b);
    b->fd = -1;
    b->steps = 6;
    /* the disc: its IP.BIN gives the name */
    Disc d;
    char err[256];
    uint8_t sec[DISC_SECTOR];
    IpInfo ip;
    if (disc_open(&d, disc, err, sizeof err)) {
        snprintf(b->err, sizeof b->err, "NOT A SATURN DISC: %.150s", err);
        upper(b->err);
        b->state = BUILD_FAILED;
        return BUILD_NO_DISC;
    }
    int bad = disc_read(&d, 0, sec, err, sizeof err) || ip_parse(sec, &ip, err, sizeof err);
    disc_close(&d);
    if (bad) {
        snprintf(b->err, sizeof b->err, "NOT A SATURN DISC: %.150s", err);
        upper(b->err);
        b->state = BUILD_FAILED;
        return BUILD_NO_DISC;
    }
    int t = build_tools(kit);
    if (t != BUILD_OK) {
        snprintf(b->err, sizeof b->err, "%s", t == BUILD_NO_CC ? "NEEDS APPLE'S C COMPILER" : "NEEDS SDL3 (BREW INSTALL SDL3)");
        b->state = BUILD_FAILED;
        return t;
    }
    char script[1200];
    snprintf(script, sizeof script, "%s/scripts/mkapp.sh", kit);
    if (!exists(script)) {
        snprintf(b->err, sizeof b->err, "THE BUILD KIT IS MISSING");
        b->state = BUILD_FAILED;
        return BUILD_NO_KIT;
    }

    /* the game's name and its entry */
    char base[64], name[64];
    char title[120];
    snprintf(title, sizeof title, "%s", ip.title);
    lib_name_from_title(title, base, sizeof base);
    /* the disc as an absolute path, so the game remembers where it came from */
    char absdisc[1024];
    if (disc[0] != '/' && getcwd(absdisc, sizeof absdisc)) {
        size_t n = strlen(absdisc);
        snprintf(absdisc + n, sizeof absdisc - n, "/%s", disc);
    } else {
        snprintf(absdisc, sizeof absdisc, "%s", disc);
    }
    lib_unique_name(l, base, absdisc, name, sizeof name);
    snprintf(b->g.name, sizeof b->g.name, "%s", name);
    snprintf(b->g.title, sizeof b->g.title, "%s", title);
    snprintf(b->g.product, sizeof b->g.product, "%s", ip.product);
    snprintf(b->g.version, sizeof b->g.version, "%s", ip.version);
    snprintf(b->g.disc, sizeof b->g.disc, "%s", absdisc);
    snprintf(b->g.dir, sizeof b->g.dir, "%s/Games/%s", l->root, name);
    snprintf(b->out, sizeof b->out, "%s/Build", l->root);
    if (make_dirs(b->out)) {
        snprintf(b->err, sizeof b->err, "CANNOT MAKE THE BUILD FOLDER");
        b->state = BUILD_FAILED;
        return BUILD_ERROR;
    }
    snprintf(b->log_path, sizeof b->log_path, "%s/%s.log", b->out, name);
    b->log = fopen(b->log_path, "w");

    int pfd[2];
    if (pipe(pfd)) { snprintf(b->err, sizeof b->err, "CANNOT START THE BUILD"); b->state = BUILD_FAILED; return BUILD_ERROR; }
    char cover[1200], fr[16];
    snprintf(cover, sizeof cover, "%s/%s.cover.png", b->out, name);
    snprintf(fr, sizeof fr, "%u", frames ? frames : 600);
    remove(cover);
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); snprintf(b->err, sizeof b->err, "CANNOT START THE BUILD"); b->state = BUILD_FAILED; return BUILD_ERROR; }
    if (pid == 0) {
        setpgid(0, 0);                       /* its own group: cancel stops cc too */
        dup2(pfd[1], 1);
        dup2(pfd[1], 2);
        close(pfd[0]);
        close(pfd[1]);
        const char *cc = getenv("SATURN_RECOMP_CC");
        if (cc) setenv("CC", cc, 1);
        char *argv[] = { "/bin/bash", script, "--frames", fr, "--out", b->out, "--cover", cover,
                         absdisc, name, NULL };
        execv(argv[0], argv);
        _exit(127);
    }
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, fcntl(pfd[0], F_GETFL) | O_NONBLOCK);
    b->pid = pid;
    b->fd = pfd[0];
    b->state = BUILD_RUNNING;
    snprintf(b->what, sizeof b->what, "STARTING");
    return BUILD_OK;
}

static void got_line(Build *b, const char *line)
{
    if (b->log) { fputs(line, b->log); fputc('\n', b->log); fflush(b->log); }
    int n, m;
    char what[64];
    if (sscanf(line, "STEP %d/%d %63[^\n]", &n, &m, what) == 3 && m > 0) {
        b->step = n;
        b->steps = m;
        snprintf(b->what, sizeof b->what, "%s", what);
    } else if (!strncmp(line, "mkapp: ", 7)) {
        snprintf(b->err, sizeof b->err, "%.190s", line + 7);
        upper(b->err);
    }
}

static int move_or_copy(const char *from, const char *to)
{
    if (!rename(from, to)) return 0;
    /* another disk: copy with ditto (keeps the bundle as it is) */
    char *argv[] = { "/usr/bin/ditto", (char *)from, (char *)to, NULL };
    return run_quiet(argv);
}

static int rm_tree(const char *p)
{
    if (!exists(p)) return 0;
    char *argv[] = { "/bin/rm", "-rf", (char *)p, NULL };
    return run_quiet(argv);
}

static void install(Build *b)
{
    char app_from[1200], app_to[1200], cover_from[1200], cover_to[1200], info[1200], log_to[1200];
    snprintf(app_from, sizeof app_from, "%s/%s.app", b->out, b->g.name);
    if (make_dirs(b->g.dir)) { snprintf(b->err, sizeof b->err, "CANNOT MAKE THE GAME'S FOLDER"); b->state = BUILD_FAILED; return; }
    snprintf(app_to, sizeof app_to, "%s/%s.app", b->g.dir, b->g.name);
    rm_tree(app_to);
    if (move_or_copy(app_from, app_to)) { snprintf(b->err, sizeof b->err, "CANNOT MOVE THE APP INTO THE LIBRARY"); b->state = BUILD_FAILED; return; }
    snprintf(cover_from, sizeof cover_from, "%s/%s.cover.png", b->out, b->g.name);
    snprintf(cover_to, sizeof cover_to, "%s/cover.png", b->g.dir);
    remove(cover_to);
    rename(cover_from, cover_to);
    b->g.built = (long long)time(NULL);
    b->g.played = 0;
    snprintf(info, sizeof info, "%s/game.txt", b->g.dir);
    if (lib_write_info(info, &b->g)) { snprintf(b->err, sizeof b->err, "CANNOT WRITE GAME.TXT"); b->state = BUILD_FAILED; return; }
    if (b->log) { fclose(b->log); b->log = NULL; }
    snprintf(log_to, sizeof log_to, "%s/build.log", b->g.dir);
    rename(b->log_path, log_to);
    snprintf(b->log_path, sizeof b->log_path, "%s", log_to);
    b->g.app_ok = 1;
    b->state = BUILD_DONE;
}

int build_poll(Build *b, long long now_ms)
{
    (void)now_ms;
    if (b->state != BUILD_RUNNING) return b->state;
    char buf[1024];
    for (;;) {
        ssize_t n = read(b->fd, buf, sizeof buf);
        if (n <= 0) break;
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n' || b->npart == sizeof b->part - 1) {
                b->part[b->npart] = 0;
                got_line(b, b->part);
                b->npart = 0;
            } else {
                b->part[b->npart++] = buf[i];
            }
        }
    }
    int st;
    pid_t r = waitpid(b->pid, &st, WNOHANG);
    if (r == 0) return b->state;
    /* the child ended: the rest of its output first */
    ssize_t n;
    while ((n = read(b->fd, buf, sizeof buf)) > 0)
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n' || b->npart == sizeof b->part - 1) { b->part[b->npart] = 0; got_line(b, b->part); b->npart = 0; }
            else b->part[b->npart++] = buf[i];
        }
    if (b->npart) { b->part[b->npart] = 0; got_line(b, b->part); b->npart = 0; }
    close(b->fd);
    b->fd = -1;
    b->pid = 0;
    if (r < 0 || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
        if (!b->err[0]) snprintf(b->err, sizeof b->err, "THE BUILD FAILED");
        if (b->log) { fclose(b->log); b->log = NULL; }
        b->state = BUILD_FAILED;
        return b->state;
    }
    install(b);
    if (b->log) { fclose(b->log); b->log = NULL; }
    return b->state;
}

void build_cancel(Build *b)
{
    if (b->state != BUILD_RUNNING) return;
    kill(-b->pid, SIGTERM);
    int st;
    waitpid(b->pid, &st, 0);
    if (b->fd >= 0) close(b->fd);
    b->fd = -1;
    if (b->log) { fclose(b->log); b->log = NULL; }
    b->state = BUILD_FAILED;
    snprintf(b->err, sizeof b->err, "STOPPED");
}
