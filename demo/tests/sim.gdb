source tests/sim_setup.gdb

# UARTに送る文字を集める
break uart_putc
commands
  silent
  printf "%c", c
  continue
end
# 2回目のboard_millis()はメインループの中
tbreak board_millis
ignore $bpnum 1
echo \nUART_BEGIN\n
run
echo \nUART_END\n

printf "CHECK magic %x\n", g_boot_magic
printf "CHECK sckcr %x\n", *(unsigned int *)0x80020
printf "CHECK sckcr3 %x\n", *(unsigned short *)0x80026
printf "CHECK romwt %x\n", *(unsigned char *)0x8101C
printf "CHECK cmcor %d\n", *(unsigned short *)0x88006
printf "CHECK brr %d\n", *(unsigned char *)0x8A101
printf "CHECK vec28 %d\n", interrupt_vectors[28] == cmt0_cmi0_isr
printf "CHECK ien28 %x\n", *(unsigned char *)0x87203 >> 4 & 1
printf "CHECK leddir %x %x\n", *(unsigned char *)0x8C007, *(unsigned char *)0x8C010
printf "CHECK ibit %d\n", ($psw >> 16) & 1

delete breakpoints

# ISRの代わりに時刻を進め、メインループに1msずつ処理させる
break board_led_write if mask != $seen
set var $seen = 0
set var s_millis = 1000000
define next_led
  continue
  set var $seen = mask
  up
  printf "CHECK led %x@%u\n", $seen, last
  down
end
echo CHASE\n
next_led
next_led
next_led
next_led
next_led
# 直前の書き込みがポート出力に反映されているか (LED3の書き込み後 -> LED0へ戻る瞬間)
printf "CHECK podr %x %x\n", *(unsigned char *)0x8C027 & 0x08, *(unsigned char *)0x8C030 & 0xE0

echo SW1\n
set *(unsigned char *)0x8C040 = 0xF7
next_led
printf "CHECK mode %d\n", g_demo.mode
set *(unsigned char *)0x8C040 = 0xFF
next_led
next_led

echo SW2\n
set *(unsigned char *)0x8C040 = 0xDF
next_led
next_led
next_led
printf "CHECK period %d\n", g_demo.period_ms

echo SW3\n
set *(unsigned char *)0x8C040 = 0x7F
delete breakpoints
watch g_demo.paused
continue
printf "CHECK paused %d\n", g_demo.paused
# 離して30ms後にもう一度押すと再開する
set *(unsigned char *)0x8C040 = 0xFF
tbreak board_sw_read
ignore $bpnum 30
continue
set *(unsigned char *)0x8C040 = 0x7F
continue
printf "CHECK resumed %d\n", !g_demo.paused
kill
quit
