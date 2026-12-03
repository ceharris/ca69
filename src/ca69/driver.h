#ifndef CA69_DRIVER_H
#define CA69_DRIVER_H

/*
 * The ca69 command as a function: it assembles one source as its command
 * line says (argv[0] is the program's name), and returns its exit
 * status, 0 or 1. The ca69 command's main() calls it, and so does cl69
 * for each step it runs. Diagnostics name the program "ca69".
 */
int ca69_main(int argc, char **argv);

#endif
