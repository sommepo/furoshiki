/* SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 * The PC-98's font (tools/reader/font.py), READER_FONT_FILE, as data of the core. */
#if defined(_WIN32)
	.section .rdata,"dr"
#else
	.section .rodata
#endif
	.globl reader_font_data
	.globl reader_font_end
	.balign 16
#if !defined(_WIN32)
	.hidden reader_font_data
	.hidden reader_font_end
#endif
reader_font_data:
	.incbin READER_FONT_FILE
reader_font_end:
	.byte 0
#if defined(__linux__) && defined(__ELF__)
	.section .note.GNU-stack,"",%progbits
#endif
