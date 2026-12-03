#ifndef LD69_DRIVER_H
#define LD69_DRIVER_H

/*
 * The ld69 command as a function: it links object files and libraries as its command
 * line says (argv[0] is the program's name), and returns its exit
 * status, 0 or 1. The ld69 command's main() calls it, and so does cl69
 * for each step it runs. Diagnostics name the program "ld69".
 */
int ld69_main(int argc, char **argv);

#endif
