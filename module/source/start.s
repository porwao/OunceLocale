// SPDX-License-Identifier: GPL-3.0-or-later
//
// The start of a module that the game's rtld loads. rtld reads the word at
// offset 4 to find MOD0; nothing ever runs the first instruction.

.section ".text.start", "ax"
.global __module_start
.hidden __module_start
__module_start:
    b .
    .word __mod0 - __module_start

.section ".rodata.mod0", "a"
.balign 4
.global __mod0
.hidden __mod0
__mod0:
    .ascii "MOD0"
    .word __dynamic_start    - __mod0
    .word __bss_start        - __mod0
    .word __bss_end          - __mod0
    .word __eh_frame_hdr_start - __mod0
    .word __eh_frame_hdr_end - __mod0
    .word g_module_object    - __mod0
    // Newer rtlds have more fields here (RELRO and others). Zero: none.
    .space 0x40
