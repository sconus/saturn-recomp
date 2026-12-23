/* satview: run a Saturn disc image in a window, in the interpreter.
 * See frontend.c for the options, plans/06-vdp2-display.md and
 * plans/11-macos-app.md. */
#include "frontend.h"

int main(int argc, char **argv)
{
    static const FeHooks hooks = { .name = "satview" };
    return fe_main(argc, argv, &hooks);
}
