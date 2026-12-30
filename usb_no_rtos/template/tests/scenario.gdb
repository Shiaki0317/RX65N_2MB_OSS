# スイッチ操作の筋書き。1msごとに呼ばれる。時刻や操作は自由に変えてよい
set $end_ms = 3000

define scenario
  if $ms == 1200
    sw_down 1
  end
  if $ms == 1300
    sw_up 1
  end
  if $ms == 1700
    sw_down 2
  end
  if $ms == 1800
    sw_up 2
  end
  if $ms == 2200
    sw_down 3
  end
  if $ms == 2300
    sw_up 3
  end
  if $ms == 2700
    sw_down 1
  end
  if $ms == 2800
    sw_up 1
  end
end
