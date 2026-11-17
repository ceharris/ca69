		.ifndef ANSI_H
ANSI_H		= 1

		.include "ascii.h.s"

.macro ansi_home
		.byte ESC
		.byte "[H"
		.endmacro

.macro ansi_erase_display
		.byte ESC
		.byte "[J"
		.endmacro

		.endif