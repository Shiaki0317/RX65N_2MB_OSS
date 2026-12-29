# 内蔵シミュレータの準備。シミュレータに周辺回路はないため、I/O領域は単なるメモリとして扱い、
# ファームウェアが待つ「準備完了」ビットだけを先に立てておく
set pagination off
set confirm off
set width 0
target sim
load
set $p = 0x80000
while $p < 0x90000
  set *(unsigned char *)$p = 0
  set $p = $p + 0x100
end
# USB0 (0xA0000-)
set $p = 0xA0000
while $p < 0xA0500
  set *(unsigned char *)$p = 0
  set $p = $p + 0x100
end
# OSCOVFSR: 発振安定 / SCI8.SSR: 送信可 / PORT0.PIDR: スイッチ未押下
set *(unsigned char *)0x8003C = 0xFF
set *(unsigned char *)0x8A104 = 0x84
set *(unsigned char *)0x8C040 = 0xFF
# PORT1.PIDR: P16 = Low (J16は2-3)、P14 = High (過電流なし)
set *(unsigned char *)0x8C041 = 0x10
