/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A shared object laid out as an NSO: text, read-only data and data, each on
 * its own pages, with everything rtld needs reachable from MOD0. */
OUTPUT_FORMAT(elf64-littleaarch64)
OUTPUT_ARCH(aarch64)
ENTRY(__module_start)

PHDRS
{
    code   PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data   PT_LOAD FLAGS(6);
    dyn    PT_DYNAMIC;
}

SECTIONS
{
    . = 0;
    .text : { KEEP(*(.text.start)) *(.text .text.*) } :code
    .plt  : { *(.plt .plt.* .iplt) } :code

    . = ALIGN(0x1000);
    .rodata   : { KEEP(*(.rodata.mod0)) *(.rodata .rodata.*) } :rodata
    .hash     : { *(.hash) } :rodata
    .gnu.hash : { *(.gnu.hash) } :rodata
    .dynsym   : { *(.dynsym) } :rodata
    .dynstr   : { *(.dynstr) } :rodata
    .rela.plt : { *(.rela.plt .rela.iplt) } :rodata
    .rela.dyn : { *(.rela .rela.*) } :rodata
    .eh_frame_hdr : {
        HIDDEN(__eh_frame_hdr_start = .);
        *(.eh_frame_hdr)
        HIDDEN(__eh_frame_hdr_end = .);
    } :rodata
    .eh_frame : { KEEP(*(.eh_frame)) } :rodata
    .note     : { *(.note.*) } :rodata

    . = ALIGN(0x1000);
    .data : { KEEP(*(.data.locale_config)) *(.data .data.*) } :data
    .dynamic : { HIDDEN(__dynamic_start = .); *(.dynamic) } :data :dyn
    .got : { *(.got.plt) *(.got) } :data

    . = ALIGN(16);
    .bss (NOLOAD) : {
        HIDDEN(__bss_start = .);
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(16);
        HIDDEN(__bss_end = .);
    } :data

    /DISCARD/ : { *(.interp) *(.comment) }
}
