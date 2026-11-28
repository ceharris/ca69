* LIB: another file's lines, read where LIB names it (FLEX's default
* extension, .TXT, if none is given), nested, and with END ignored in
* the file LIB reads.
        ORG     $7000
START   FCB     1
        LIB     LIBDEFS
        FDB     DEF1,DEF2,NEST
        LIB     1.LIBNEST.TXT
        FCB     2
        END     START
