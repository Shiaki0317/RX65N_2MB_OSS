"""E2 Lite用GDBサーバーとrx-elf-gdb (MI) を動かす最小限のドライバ。

ルネサスのGDBサーバーはnon-stopモードを前提としており、停止通知が非同期に届く。
GDBのバッチスクリプトでは通知を待てないため、MI経由で制御する。
"""
import queue
import re
import subprocess
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


class Error(Exception):
    pass


class Board:
    def __init__(self, gdb, elf, verbose=False):
        self.verbose = verbose
        self.gdb = self.server = None
        self.token = 0
        self.events = queue.Queue()
        self.log = open(ROOT / "build/gdbserver.log", "w+")
        self.server = subprocess.Popen([ROOT / "scripts/gdbserver.sh"], stdout=self.log,
                                       stderr=subprocess.STDOUT, start_new_session=True)
        try:
            self._wait_server()
            self.gdb = subprocess.Popen([gdb, "-nx", "-q", "--interpreter=mi", str(elf)], cwd=ROOT,
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT, text=True, start_new_session=True)
            threading.Thread(target=self._reader, daemon=True).start()
            for c in ("set confirm off", "set pagination off", "set remotetimeout 10", "set backtrace limit 20",
                      "set tcp connect-timeout 30", "-gdb-set mi-async on", "-gdb-set non-stop on",
                      "target extended-remote localhost:61234"):
                self.cmd(c)
            for c in ("do_nothing", "is_target_connected", "set_target,R5F565NE", "force_rtos_off",
                      "configuration_complete"):
                self.cmd("monitor " + c)
        except BaseException:
            self.close()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def _wait_server(self):
        end = time.time() + 40
        while time.time() < end:
            text = Path(self.log.name).read_text(errors="replace")
            if re.search(r"^GDB: \d+", text, re.M):
                return
            if self.server.poll() is not None:
                raise Error("GDBサーバーを起動できません\n" + text.strip())
            time.sleep(0.2)
        raise Error("GDBサーバーの起動がタイムアウトしました")

    def _reader(self):
        for line in self.gdb.stdout:
            if self.verbose:
                print("   ", line.rstrip()[:220])
            self.events.put(line.rstrip("\n"))
        self.events.put(None)

    def _next(self, end):
        try:
            line = self.events.get(timeout=max(0.01, end - time.time()))
        except queue.Empty:
            raise Error("GDBの応答がタイムアウトしました")
        if line is None:
            raise Error("GDBが終了しました")
        return line

    def cmd(self, text, timeout=20):
        """コマンドを実行し、コンソール出力と結果行を返す。"""
        self.token += 1
        self.gdb.stdin.write(f"{self.token}{text}\n" if text[0] == "-" else
                             f'{self.token}-interpreter-exec console "{text}"\n')
        self.gdb.stdin.flush()
        out, held, end = [], [], time.time() + timeout
        while True:
            line = self._next(end)
            if line.startswith(f"{self.token}^"):
                break
            if line[:1] in "~@":
                out.append(line[2:-1].encode().decode("unicode_escape"))
            elif line.startswith("*stopped"):
                held.append(line)      # wait_stop() で受け取れるよう残す
        for h in held:
            self.events.put(h)
        if "^error" in line:
            raise Error(f"{text}: {line}")
        return "".join(out) + (line.split("^", 1)[1] if text[0] == "-" else "")

    def wait_stop(self, timeout=10):
        end = time.time() + timeout
        while True:
            line = self._next(end)
            if line.startswith("*stopped"):
                return line

    def flash(self):
        """プログラムを書き込み、リセット直後で停止させる (公式VS Code拡張と同じ手順)。"""
        self.cmd("monitor prg_download_start_on_connect")
        out = self.cmd("load", 60)
        for c in ("prg_download_end", "reset", "enable_stopped_notify_on_connect",
                  "enable_execute_on_connect"):
            self.cmd("monitor " + c)
        self.wait_stop()
        return out

    def run(self):
        self.cmd("-exec-continue")

    def halt(self):
        self.cmd("-exec-interrupt")
        return self.wait_stop()

    def value(self, expr):
        m = re.search(r'value="(-?\w+)', self.cmd(f'-data-evaluate-expression "{expr}"'))
        if not m:
            raise Error(f"{expr} を読めません")
        return int(m.group(1), 0)

    def close(self):
        if self.gdb and self.gdb.poll() is None:
            try:
                self.gdb.stdin.write("-gdb-exit\n")
                self.gdb.stdin.flush()
                self.gdb.wait(5)
            except (OSError, subprocess.TimeoutExpired):
                self.gdb.kill()
        if self.server and self.server.poll() is None:
            # 自分で終了するのを待つ。強制終了するとE2 Liteの排他ロックが残る
            for stop in (lambda: None, self.server.terminate, self.server.kill):
                stop()
                try:
                    self.server.wait(5)
                    break
                except subprocess.TimeoutExpired:
                    pass
        self.log.close()
