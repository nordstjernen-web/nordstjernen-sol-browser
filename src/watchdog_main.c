/* Nordstjernen — small supervisor process: runs the browser given as its first argument and restarts it on crash or hang. */

#include "watchdog.h"

#include <stdio.h>

int
main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: nordstjernen-watchdog BROWSER [ARGS...]\n");
        return 2;
    }
    return ns_watchdog_run_supervisor(argv[1], argc - 1, argv + 1);
}
