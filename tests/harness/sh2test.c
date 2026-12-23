/* Instruction test runner.
 *
 *   sh2test DIR...            run every DIR/NAME.s in the interpreter, check
 *                             its EXPECT lines, then check that every
 *                             instruction form was run by a passing test
 *   sh2test --asm-errors DIR  every DIR/NAME.s must fail to assemble with the
 *                             message given in its "; ERROR text" line
 *
 * Prints one PASS or FAIL line per check.
 */
#include "testprog.h"
#include "../../runtime/sh2/sh2_isa.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int list_dir(const char *dir, char ***out)
{
    DIR *d = opendir(dir);
    if (!d) return -1;
    int n = 0, cap = 64;
    char **v = malloc((size_t)cap * sizeof *v);
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < 3 || strcmp(e->d_name + l - 2, ".s")) continue;
        if (n == cap) { cap *= 2; v = realloc(v, (size_t)cap * sizeof *v); }
        size_t pl = strlen(dir) + l + 2;
        v[n] = malloc(pl);
        snprintf(v[n], pl, "%s/%s", dir, e->d_name);
        n++;
    }
    closedir(d);
    qsort(v, (size_t)n, sizeof *v, cmp_str);
    *out = v;
    return n;
}

static int run_asm_errors(const char *dir)
{
    char **files;
    int n = list_dir(dir, &files), fails = 0;
    if (n <= 0) { printf("FAIL asm-errors: no test files in %s\n", dir); return 1; }
    for (int i = 0; i < n; i++) {
        char *src = read_text_file(files[i]);
        const char *name = strrchr(files[i], '/') + 1;
        char want[200] = "";
        const char *e = src ? strstr(src, "; ERROR ") : NULL;
        if (e) {
            e += 8;
            int l = 0;
            while (e[l] && e[l] != '\n' && l < 199) l++;
            snprintf(want, sizeof want, "%.*s", l, e);
        }
        SH2AsmOut out;
        if (!src || !want[0]) { printf("FAIL asm-errors/%s: missing file or ERROR line\n", name); fails++; }
        else if (sh2asm_assemble(src, &out) == 0) {
            printf("FAIL asm-errors/%s: assembled without error (expected \"%s\")\n", name, want);
            sh2asm_free(&out);
            fails++;
        } else if (!strstr(out.error, want)) {
            printf("FAIL asm-errors/%s: error \"%s\" does not mention \"%s\"\n", name, out.error, want);
            fails++;
        } else {
            printf("PASS asm-errors/%s: rejected (%s)\n", name, out.error);
        }
        free(src);
        free(files[i]);
    }
    free(files);
    return fails;
}

int main(int argc, char **argv)
{
    sh2_isa_init();
    if (argc == 3 && !strcmp(argv[1], "--asm-errors")) return run_asm_errors(argv[2]) ? 1 : 0;
    if (argc == 3 && !strcmp(argv[1], "--entries")) {
        /* print the recompiler's entry arguments for one test program */
        TestProg t;
        char err[512];
        if (testprog_load(&t, argv[2], err, sizeof err)) { fprintf(stderr, "%s: %s\n", argv[2], err); return 1; }
        if (t.asmout.base) printf("-b 0x%08x ", t.asmout.base);
        printf("-e 0x%08x", t.start);
        for (int i = 0; i < t.nentries; i++) printf(" -e 0x%08x", t.entries[i]);
        if (t.has_slave) printf(" -e 0x%08x", t.slave_start);
        printf("\n");
        testprog_free(&t);
        return 0;
    }

    if (argc == 4 && !strcmp(argv[1], "--disc-args")) {
        /* print the mkdisc arguments for a DISC test program whose image
         * was assembled to argv[3] */
        TestProg t;
        char err[512];
        if (testprog_load(&t, argv[2], err, sizeof err)) { fprintf(stderr, "%s: %s\n", argv[2], err); return 1; }
        if (!t.is_disc) { fprintf(stderr, "%s: no DISC line\n", argv[2]); return 1; }
        char name[64] = "0.BIN", buf[256];
        printf("--first 0x%08x", t.asmout.base);
        snprintf(buf, sizeof buf, "%s", t.disc_opts);
        for (char *tok = strtok(buf, " \t\r"); tok; tok = strtok(NULL, " \t\r")) {
            if (!strncmp(tok, "stackm=", 7)) printf(" --stackm %s", tok + 7);
            else if (!strncmp(tok, "stacks=", 7)) printf(" --stacks %s", tok + 7);
            else if (!strncmp(tok, "fill=", 5)) printf(" --fill %s", tok + 5);
            else if (!strcmp(tok, "mode2")) printf(" --mode2");
            else if (!strncmp(tok, "audio=", 6)) printf(" --audio %s", tok + 6);
            else if (!strncmp(tok, "stream=", 7)) printf(" --stream %s", tok + 7);
            else if (!strncmp(tok, "name=", 5)) snprintf(name, sizeof name, "%s", tok + 5);
            else { fprintf(stderr, "%s: bad DISC option '%s'\n", argv[2], tok); return 1; }
        }
        printf(" %s=%s\n", argv[3], name);
        testprog_free(&t);
        return 0;
    }

    uint32_t *total = calloc((size_t)sh2_isa_count + 1, sizeof *total);
    uint32_t *one = calloc((size_t)sh2_isa_count + 1, sizeof *one);
    TestRam *ram = malloc(sizeof *ram);
    SH2Bus bus;
    test_bus_init(&bus, ram);
    int fails = 0, ntests = 0;

    for (int a = 1; a < argc; a++) {
        char **files;
        int n = list_dir(argv[a], &files);
        if (n <= 0) { printf("FAIL %s: no test files\n", argv[a]); fails++; continue; }
        for (int i = 0; i < n; i++) {
            TestProg t;
            char err[512];
            const char *dir = strrchr(argv[a], '/') ? strrchr(argv[a], '/') + 1 : argv[a];
            ntests++;
            if (testprog_load(&t, files[i], err, sizeof err)) {
                printf("FAIL %s/%s: %s\n", dir, t.name, err);
                fails++;
                testprog_free(&t);
                free(files[i]);
                continue;
            }
            SH2 c;
            testprog_setup(&t, &c, &bus, ram);
            memset(one, 0, ((size_t)sh2_isa_count + 1) * sizeof *one);
            sh2_coverage = one;
            int steps = 0;
            while (!c.sleeping && steps < TEST_STEP_LIMIT) { sh2_step(&c); steps++; }
            sh2_coverage = NULL;

            char msg[2048];
            if (!c.sleeping) {
                printf("FAIL %s/%s: did not reach sleep within %d instructions (pc=0x%08x)\n", dir, t.name, TEST_STEP_LIMIT, c.pc);
                fails++;
            } else if (!t.expect[0]) {
                printf("FAIL %s/%s: no EXPECT lines\n", dir, t.name);
                fails++;
            } else if (testprog_check(&t, &c, NULL, ram->mem, msg, sizeof msg)) {
                printf("FAIL %s/%s:%s\n", dir, t.name, msg);
                fails++;
            } else {
                printf("PASS %s/%s: %s\n", dir, t.name, t.desc);
                for (int k = 0; k <= sh2_isa_count; k++) total[k] += one[k];
            }
            testprog_free(&t);
            free(files[i]);
        }
        free(files);
    }

    int missing = 0;
    for (int k = 0; k < sh2_isa_count; k++)
        if (!total[k]) {
            printf("FAIL coverage: %s %s is not run by any passing test\n", sh2_isa_table[k].mnem, sh2_isa_table[k].syntax);
            missing++;
        }
    if (!total[sh2_isa_count]) { printf("FAIL coverage: the illegal-opcode path is not run by any passing test\n"); missing++; }
    if (!missing) printf("PASS coverage: all %d instruction forms and the illegal-opcode path run in %d tests\n", sh2_isa_count, ntests);
    fails += missing;
    free(total); free(one); free(ram);
    return fails ? 1 : 0;
}
