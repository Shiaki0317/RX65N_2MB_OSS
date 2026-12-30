/* R5F565NE: ROM 2MB (リニアモード), RAM 256KB + 拡張RAM 384KB
 * オプション設定メモリ (0xFE7F5D00-) には意図的に何も配置しない。
 * ID保護やバンク設定を誤って書き換えないため。 */
OUTPUT_ARCH(rx)
ENTRY(_reset_handler)

MEMORY
{
    RAM  (rw) : ORIGIN = 0x00000000, LENGTH = 256K
    RAM2 (rw) : ORIGIN = 0x00800000, LENGTH = 384K
    ROM  (rx) : ORIGIN = 0xFFE00000, LENGTH = 2M - 128
    VECT (r)  : ORIGIN = 0xFFFFFF80, LENGTH = 128
}

SECTIONS
{
    .text : { *(.text.reset) *(.text .text.* P) . = ALIGN(4); } > ROM
    .rvectors : ALIGN(4) { KEEP(*(.rvectors)) } > ROM
    .rodata : ALIGN(4)
    {
        *(.rodata .rodata.* C C_1 C_2)
        . = ALIGN(4);
    } > ROM

    .stack (NOLOAD) :
    {
        . += 0x400;  . = ALIGN(8); __istack_top = .;
        . += 0x2000; . = ALIGN(8); __ustack_top = .;
    } > RAM

    .data : ALIGN(4)
    {
        __data_start = .;
        *(.data .data.* D D_1 D_2)
        . = ALIGN(4);
        __data_end = .;
    } > RAM AT > ROM
    __data_load = LOADADDR(.data);
    __data_size = __data_end - __data_start;

    .bss (NOLOAD) : ALIGN(4)
    {
        __bss_start = .;
        *(.bss .bss.* COMMON B B_1 B_2)
        . = ALIGN(4);
        __bss_end = .;
    } > RAM
    __bss_size = __bss_end - __bss_start;

    .ram2 (NOLOAD) : { *(.ram2 .ram2.*) } > RAM2   /* 拡張RAM (初期化されない) */

    .exvectors : { KEEP(*(.exvectors)) } > VECT
}

ASSERT(SIZEOF(.exvectors) == 128, "exception vector table must be 128 bytes")
