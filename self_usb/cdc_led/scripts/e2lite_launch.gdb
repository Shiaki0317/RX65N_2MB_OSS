# VS Code (cppdbg) 用: 接続と書き込み。cppdbgは「実行中」の間に個別コマンドを送れないため、
# 1つのスクリプトにまとめている。手順はe2lite.pyと同じ
# タスクの根元より先をたどるとGDBが固まることがあるため、上限を付ける
set backtrace limit 20
set remotetimeout 30
set tcp connect-timeout 30
target extended-remote localhost:61234
monitor do_nothing
monitor is_target_connected
monitor set_target,R5F565NE
monitor force_rtos_off
monitor configuration_complete
monitor prg_download_start_on_connect
load
monitor prg_download_end
monitor reset
monitor enable_stopped_notify_on_connect
monitor enable_execute_on_connect
