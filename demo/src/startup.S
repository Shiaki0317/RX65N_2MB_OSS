/* リセット処理。スーパバイザモードのまま、mainはUSP、割り込みはISPを使う */
    .section .text.reset, "ax", @progbits
    .global _reset_handler
    .type   _reset_handler, @function
_reset_handler:
    mvtc    #__ustack_top, usp
    mvtc    #__istack_top, isp
    mvtc    #_exception_vectors, extb
    mvtc    #_interrupt_vectors, intb
    mvtc    #0x100, fpsw                /* 丸め=最近接, DN=1 */

    mov     #__data_load, r2            /* .data を ROM から RAM へ */
    mov     #__data_start, r1
    mov     #__data_size, r3
    smovf

    mov     #0, r2                      /* .bss をゼロクリア */
    mov     #__bss_start, r1
    mov     #__bss_size, r3
    sstr.b

    setpsw  u                           /* USPへ切り替え。割り込みはboard_initで許可 */
    mov     #_main, r7
    jsr     r7
1:  bra     1b
    .size   _reset_handler, . - _reset_handler
    .end
