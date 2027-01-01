source tests/sim_setup.gdb
# メインループに割り込みを起こすとき、GDBが呼び出し元をたどって割り込みスタックを見誤るのを防ぐ
set backtrace limit 1

# シミュレータには割り込みコントローラがないため、GDBが代わりに割り込みを起こす。
#   CMT0 (ベクタ28): メインループが1周し、記録を送り終えるたびに1回発生させる = 1ms進んだことにする
set $led = 0
set $line_start = 1
set $ticked = 0
set $done = 0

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

# シリアルの行が途中なら改行して、記録の行頭をそろえる
define end_line
  if !$line_start
    printf "\n"
    set $line_start = 1
  end
end

# SW1=P03, SW2=P05, SW3=P07。押すとLow
define sw_down
  set *(unsigned char *)0x8C040 = *(unsigned char *)0x8C040 & ~(1 << ($arg0 * 2 + 1))
  end_line
  printf "[%5dms] SW%d down\n", $ms, $arg0
end
define sw_up
  set *(unsigned char *)0x8C040 = *(unsigned char *)0x8C040 | (1 << ($arg0 * 2 + 1))
  end_line
  printf "[%5dms] SW%d up\n", $ms, $arg0
end

source tests/scenario.gdb

define show_led
  set $p7 = *(unsigned char *)0x8C027
  set $pg = *(unsigned char *)0x8C030
  set $now = (~$p7 >> 3 & 1) | (~$pg >> 6 & 2) | (~$pg >> 4 & 4) | (~$pg >> 2 & 8)
  if $now != $led
    set $led = $now
    end_line
    printf "[%5dms] LED  %c%c%c%c\n", $ms, $led & 1 ? '*' : '-', $led & 2 ? '*' : '-', $led & 4 ? '*' : '-', $led & 8 ? '*' : '-'
  end
end

define show_char
  set $c = $r1 & 0xff
  if $c == 10
    if !$line_start
      printf "\n"
    end
    set $line_start = 1
  else
    if $c != 13
      if $line_start
        printf "[%5dms] UART ", s_millis
        set $line_start = 0
      end
      printf "%c", $c
    end
  end
end

break *&app_loop
commands
  silent
end
break *&board_uart_putc
commands
  silent
end
break *&app_fault
commands
  silent
end

tbreak *&reset_handler
run

# シミュレータには拡張RAMがなく、書くと例外になる。disk_formatの先頭をRTS命令に替えて飛ばす
set *(unsigned char *)&disk_format = 0x02

while !$done
  continue
  if $pc == (unsigned int)&app_loop
    if $ticked
      # 割り込みから戻った所。これから1周する
      set $ticked = 0
    else
      if s_log_count == 0
        # この1msの処理がすべて終わった
        set $ms = s_millis
        show_led
        if $ms >= $end_ms
          set $done = 1
        else
          scenario
          raise_irq 28
          set $ticked = 1
        end
      end
    end
  else
    if $pc == (unsigned int)&board_uart_putc
      show_char
    else
      printf "\nFAULT %s:%d\n", (char *)$r1, $r2
      kill
      quit
    end
  end
end
printf "\nSIM_END\n"
kill
quit
