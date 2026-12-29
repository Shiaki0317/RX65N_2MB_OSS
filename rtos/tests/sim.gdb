source tests/sim_setup.gdb
# タスクの根元には呼び出し元がない。GDBがたどろうとすると極端に遅くなるため止める
set backtrace limit 1

# シミュレータには割り込みコントローラがないため、GDBが代わりに割り込みを起こす。
#   SWINT (ベクタ27): カーネルがSWINTRに書く直前で止め、受け付け条件が整えば発生させる
#   CMT0  (ベクタ28): アイドルタスクに入るたびに1回発生させる = 1ms進んだことにする
# ISR、レジスタの退避と復帰、タスクの切り替えは、実機と同じコードがそのまま動く。
set $pending = 0
set $seen = 0

define raise_irq
  set $old_psw = $psw
  set $old_pc = $pc
  # I, U, PMを0、IPLを1にして、割り込みスタックへPSWとPCを積む
  set $psw = ($old_psw & 0xF0ECFFFF) | 0x01000000
  set $sp = $sp - 8
  set *(unsigned int *)$sp = $old_pc
  set *(unsigned int *)($sp + 4) = $old_psw
  set $pc = (unsigned int)interrupt_vectors[$arg0]
end

# SWINT要求中で、割り込み許可 (I=1) かつIPL=0なら受け付ける
define try_swint
  if $pending && (($psw >> 16) & 1) && (($psw >> 24) & 15) == 0
    set $pending = 0
    raise_irq 27
  end
end

# LEDの表示が変わるか、$arg0が真になるまで動かす
define run_until
  set $hit = 0
  while !$hit
    continue
    if $pc == (unsigned int)&prvCheckTasksWaitingTermination
      if $arg0
        set $hit = 2
      else
        if $pending
          try_swint
        else
          raise_irq 28
        end
      end
    else
      if $pc == (unsigned int)&board_led_write
        if ($r1 & 0xff) != $seen
          set $seen = $r1 & 0xff
          set $hit = 1
        end
      else
        if $pc == (unsigned int)&uart_putc
          printf "%c", $r1 & 0xff
        else
          if $pc == (unsigned int)&rtos_fault
            printf "\nFAULT %s:%d\n", (char *)$r1, $r2
            kill
            quit
          end
          # 残りはSWINTRへの書き込み (mov.b #1, [r10], 3バイト)
          set $pending = 1
          set $pc = $pc + 3
          try_swint
        end
      end
    end
  end
end

define next_led
  run_until 0
  printf "CHECK led %x@%u\n", $seen, xTickCount
end

break *&prvCheckTasksWaitingTermination
commands
  silent
end
break *&board_led_write
commands
  silent
end
break *&uart_putc
commands
  silent
end
break *&rtos_fault
commands
  silent
end
# SWINTRへの書き込み箇所 (sim_test.shが逆アセンブルから作る)
source build/sim_yield.gdb

tbreak *&reset_handler
run

echo \nUART_BEGIN\n
# 最初のアイドル = 全タスクが一度ずつ動き、メッセージの送信も終わった時点
run_until 1
echo \nUART_END\n

printf "CHECK magic %x\n", g_boot_magic
printf "CHECK sckcr %x\n", *(unsigned int *)0x80020
printf "CHECK sckcr3 %x\n", *(unsigned short *)0x80026
printf "CHECK romwt %x\n", *(unsigned char *)0x8101C
printf "CHECK cmcor %d\n", *(unsigned short *)0x88006
printf "CHECK brr %d\n", *(unsigned char *)0x8A101
printf "CHECK vec27 %d\n", interrupt_vectors[27] == vSoftwareInterruptISR
printf "CHECK vec28 %d\n", interrupt_vectors[28] == vTickISR
printf "CHECK ien27 %x\n", *(unsigned char *)0x87203 >> 3 & 1
printf "CHECK ien28 %x\n", *(unsigned char *)0x87203 >> 4 & 1
printf "CHECK leddir %x %x\n", *(unsigned char *)0x8C007, *(unsigned char *)0x8C010
printf "CHECK ibit %d\n", ($psw >> 16) & 1
printf "CHECK tick %d\n", xTickCount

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
run_until g_demo.paused==1
printf "CHECK paused %d\n", g_demo.paused
# 離して30ms後にもう一度押すと再開する
set *(unsigned char *)0x8C040 = 0xFF
set $wake = xTickCount + 30
run_until xTickCount>=$wake
set *(unsigned char *)0x8C040 = 0x7F
run_until g_demo.paused==0
printf "CHECK resumed %d\n", !g_demo.paused
printf "CHECK fault %d\n", g_fault_what != 0
kill
quit
