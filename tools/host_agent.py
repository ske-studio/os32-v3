#!/usr/bin/env python3
"""OS32 Host Agent v2 — ワイヤ v2 (docs/archive/network/TASK_N0.md §1b / §2d)。

OS32 リンクプロトコル (raw Ethernet, EtherType 0x88B5) を話すホスト側常駐。
v1 (16B ヘッダ・Stop-and-Wait・セッション無し) を置き換える。

  20B ヘッダ (LE 明示直列化): op u8 @0, flags u8 @1, epoch u16 @2, seq u32 @4,
                              ack u32 @8, length u16 @12, rid u32 @14, sess u16 @18
  3 way HELLO (SYN / SYN-ACK / CONFIRM / ESTABLISHED)、sess は **Agent が採番**
  (永続カウンタ sess.txt、再使用せず 65535 で枯渇停止)
  rid 台帳 (ACTIVE ≤ 2 / RELEASED 墓標 / HOLE、high_water、規則 (1)〜(5))
  RESPONSE flags bit0 = 制御結果 (PROCESSING / TOMBSTONE / NO_SLOT)、
  flags 0 = 業務結果 (HTTP ステータスをそのまま載せる)
  RELEASE → flags bit0 の ACK、WINDOW を受けた rid だけ DATA を流す

トランスポートは 3 つ。TCP と UNIX は QEMU socket と同じ枠 (4B BE 長 + フレーム):
  - TCP   : ai-debug のソケットバックエンド (NP2NETSOCK=127.0.0.1:8026)
  - UNIX  : --unix <path> (ホスト TDD が実 Agent を子プロセスで結ぶ)
  - NIC   : --iface <name> (実機。物理 NIC を AF_PACKET で直に持つ。常駐のサービスの形)

  python3 tools/host_agent.py                            # listen 127.0.0.1:8026
  python3 tools/host_agent.py --connect 127.0.0.1:8026   # NP2NETSOCK=listen:8026
  python3 tools/host_agent.py --unix /tmp/os32.sock --state-dir /tmp/st --quiet
  sudo python3 tools/host_agent.py --iface enp3s0 --mac "$(cat /sys/class/net/enp3s0/address)"
"""
import argparse
import base64
import binascii
import os
import random
import re
import queue
import select
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

import host_bulk as bulk
from host_bulk_io import BulkIO
import host_linux
import host_midi
from host_image import open_image
from host_sfs_link import SfsLink, MAX_FRAME as SFS_MAX_FRAME
from host_sfs_link import MARK as SFS_MARK
from host_notify import Notify, new_generation
from host_services import Registry
from host_rshell import Operator, RSHELL, GSERIAL, RESULT_MAX
from host_operator_socket import OperatorSocket

# ---------------------------------------------------------------- ワイヤ定数
LINK_ETHERTYPE = 0x88B5
ETH_HDR = 14
ETH_MIN_FRAME = 60          # Ethernet の最小フレーム (NIC へ直に送る時の詰めの下限)
NIC_TURN_FRAMES = 32        # NIC の口から 1 周で読む枠の上限 (操作口と tick を待たせない)
LINK_HDR = 20
LINK_MAX_PAYLOAD = 1400
LINK_MIN_FRAME = 60

OP_HELLO = 1
OP_REQUEST = 2
OP_RESPONSE = 3
OP_DATA = 4
OP_EOF = 5
OP_ACK = 6
OP_WINDOW = 7
OP_WDATA = 8
OP_STATUS = 9
OP_RELEASE = 10
OP_NOTIFY = 11
OPNAME = {1: "HELLO", 2: "REQUEST", 3: "RESPONSE", 4: "DATA", 5: "EOF",
          6: "ACK", 7: "WINDOW", 8: "WDATA", 9: "STATUS", 10: "RELEASE", 11: "NOTIFY"}

# HELLO の段階 (flags)
HS_SYN = 0
HS_SYNACK = 1
HS_CONFIRM = 2
HS_ESTAB = 3

# flags bit0
F_CTRL = 0x01      # RESPONSE: 制御結果 (業務結果ではない)
F_RELACK = 0x01    # ACK: RELEASE への ACK

# 制御 RESPONSE の status (リンク符号。業務の HTTP ステータスとは別空間)
CTL_PROCESSING = 1
CTL_TOMBSTONE = 2
CTL_NO_SLOT = 3

SESS_MAX = 0xFFFF
RID_MAX = 0xFFFFFFFF
EPOCH_MAX = 0xFFFF
ACTIVE_MAX = 2          # 同時受付。OS32 のハンドルは 8 本 (sys/net/link.h の LINK_HANDLES) で、
                        # 3 本目からは NO_SLOT を返し、OS32 が枠が空くまで REQUEST を送り直す
TOMB_WINDOW = 8         # 墓標を落としてよい高さ (high_water - 8)
HOLE_FILL_MAX = 64      # 一度に作る HOLE の上限 (異常な rid 跳躍への歯止め)
FRAME_PAGES = 6         # guest の 1 frame admission 閾値
LINK_PAGE_BYTES = 256
RX_OVERHEAD = 8         # NE2000 receive header + FCS
RX_DATA_FRAMES = 3      # 通常の DATA の未確認枚数。EOF は別枠
STREAM_PLEN = 512       # 本文ストリームの 1 フレームあたりのバイト数

# op ごとの payload 長 (min, max)。一致しないフレームは捨てる (v2 パーサの検査)
BULK_PAYLEN = {
    bulk.S_OPEN: (3, 265),
    bulk.S_DATA: (0, bulk.BLOCK),
    bulk.S_WANT: (4, 4),
}
PAYLEN = {
    **BULK_PAYLEN,
    OP_REQUEST: (1, LINK_MAX_PAYLOAD),
    OP_WDATA: (1, LINK_MAX_PAYLOAD),
    OP_RESPONSE: (6, 6),
    OP_ACK: (0, 0),
    OP_STATUS: (0, 0),
    OP_RELEASE: (0, 0),
    OP_DATA: (1, LINK_MAX_PAYLOAD),
    OP_EOF: (0, 0),
    OP_WINDOW: (2, 2),
}
# HELLO は段階ごとに長さが違う
HELLO_PAYLEN = {HS_SYN: (0,), HS_SYNACK: (6, 12),
                HS_CONFIRM: (0,), HS_ESTAB: (2, 8)}

# ------------------------------------------------- N2 サービス定数 (PRINT / CLIP)
# 業務結果の HTTP 風ステータス (RESPONSE flags 0)。制御符号 (CTL_*) とは別空間。
HTTP_OK = 200
HTTP_BAD = 400            # 要求行が不正 (宣言長の範囲外、未知 kind 等)
HTTP_CONFLICT = 409       # 未知 / 閉じ済み job、同一 job の並行本文
HTTP_ISE = 500            # スプール追記・出力の失敗
HTTP_NOT_IMPL = 501       # 先送りの要求 (raw kind、PUT /file/)
HTTP_UNAVAIL = 503        # クリップボード backend 無し / 子プロセス失敗・期限超過

DECL_MAX_BYTES = 65536    # ECHO / PRINT DATA の 1 要求あたり宣言長上限
CLIP_PUT_MAX = 4096       # CLIP PUT の宣言長上限
CLIP_GET_MAX = 65536      # CLIP GET は 64KB を UTF-8 境界で切って返す
DEFAULT_LINES_PER_PAGE = 60
FORMFEED = b"\f"
UTF16_BOM = b"\xff\xfe"   # clip.exe へ渡す UTF-16LE のバイト順マーク
SFS_CALL_TIMEOUT = 3.0    # TCG 負荷でゲストの TB が遅れても、ホストの壁時計で先に CALL を打ち切らないため。
SUBPROC_TIMEOUT = 4.0     # CLIP の子プロセスの期限 (秒)。超過で kill + 503
GET_TIMEOUT = 25.0        # GET http(s) の子プロセスの期限 (秒、§7 B4)。
                          # ライブラリの無進捗期限 30 秒より短くして、利用者が
                          # ETIMEOUT でなく業務 503 (error timeout) を見るようにする。
TICK_INTERVAL = 0.05      # 常駐ループの select タイムアウト (子の巡回間隔)
BULK_TURN_FRAMES = 8      # 1 周で出す一括転送の枚数の上限。周の間に受信と操作口を見る
DECL_RE = re.compile(r"^[0-9]+$")   # 宣言長は 10 進のみ (+5 / -5 / 5_0 を弾く)

# GET http(s) を回す子プロセスの本体 (§7 B4)。urllib を主ループの外で回す。
# r.read() で本文を読み切ってから status 行 + 本文を stdout へ書く (途中断を
# 「200 + 短い本文」にしない)。urllib.error.HTTPError は e.code + e.read() を
# 載せて **rc 0 で** 終える (404 を 502 にしない)。それ以外の例外 (URLError・
# タイムアウト等) は捕まえず rc≠0 で死ぬ → Agent 側で 502。
GET_CHILD = (
    "import sys, urllib.request, urllib.error\n"
    "u = sys.argv[1]\n"
    "try:\n"
    "    r = urllib.request.urlopen(u, timeout=%d)\n"
    "    body = r.read()\n"
    "    status = getattr(r, 'status', 200) or 200\n"
    "    r.close()\n"
    "except urllib.error.HTTPError as e:\n"
    "    body = e.read()\n"
    "    status = e.code\n"
    "sys.stdout.buffer.write(('%%d\\n' %% status).encode())\n"
    "sys.stdout.buffer.write(body)\n"
) % int(GET_TIMEOUT)

# 子プロセス経路で 503 + 本文に落とす例外種 (往復 3 B-1 / nb2)。
SUBPROC_ERRORS = (OSError, subprocess.TimeoutExpired,
                  subprocess.CalledProcessError, UnicodeDecodeError,
                  ValueError, binascii.Error)


CLIP_BACKENDS = ("auto", "win32", "wsl", "wayland", "xclip", "none")   # file:<path> は接頭辞で別扱い


def valid_clip_arg(value):
    """--clip の値が既知の backend か file:<非空パス> か (nb(b))。"""
    if value in CLIP_BACKENDS:
        return True
    return value.startswith("file:") and len(value) > len("file:")


def write_int_atomic(path, value):
    """tmp へ書いて fsync → os.replace で原子的に整数を書き出す (sess.txt / job.txt)。"""
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        f.write("%d\n" % value)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def hdr_pack(op, flags, epoch, seq, ack, length, rid, sess):
    """20B リンクヘッダを LE で明示的に直列化する ("<" で詰め物を作らない)。"""
    return struct.pack("<BBHIIHIH", op & 0xFF, flags & 0xFF, epoch & 0xFFFF,
                       seq & 0xFFFFFFFF, ack & 0xFFFFFFFF, length & 0xFFFF,
                       rid & 0xFFFFFFFF, sess & 0xFFFF)


def hdr_unpack(buf):
    return struct.unpack("<BBHIIHIH", buf[:LINK_HDR])


def mac_str(b):
    return ":".join("%02x" % x for x in b)


def parse_mac(s):
    return bytes(int(x, 16) for x in s.split(":"))


# ------------------------------------------------------------ トランスポート
class FrameStream:
    """4B BE 長 + raw Ethernet フレーム (QEMU socket と同じ枠)。"""

    def __init__(self, sock):
        self.sock = sock
        self.buf = b""

    midi_enabled = False

    def send(self, frame):
        try:
            if self.midi_enabled:
                self.sock.settimeout(.250)
            self.sock.sendall(struct.pack(">I", len(frame)) + frame)
        except OSError as exc:
            raise ConnectionError(str(exc)) from exc

    def recv_frames(self):
        try:
            data = self.sock.recv(65536)
        except OSError as exc:
            raise ConnectionError(str(exc)) from exc
        if not data:
            raise ConnectionError("peer closed")
        self.buf += data
        out = []
        while len(self.buf) >= 4:
            n = struct.unpack(">I", self.buf[:4])[0]
            if n == 0 or n > 65536:
                raise ConnectionError("bad frame length %d" % n)
            if len(self.buf) < 4 + n:
                break
            out.append(self.buf[4:4 + n])
            self.buf = self.buf[4 + n:]
        return out


class NicStream:
    """物理 NIC を直に持つ口 (--iface)。1 回の recv が 1 枠の口 (AF_PACKET) を包む。

    lan_bridge の Bridge が間でしていた事のうち、送る側の 2 つをここで行う: 60 B への
    詰めと、送信に失敗しても続ける事。受ける側のふるい (長さ・EtherType・相手 MAC) は
    HostAgent.handle、EtherType は口の bind が行う。口の異常は切断として上げ、serve が
    セッションを畳んで口を開き直す。
    """

    def __init__(self, port):
        self.port = port
        self.sock = port.sock           # serve が select と close に使う
        self.sock.setblocking(False)    # 送信が詰まっても操作口と tick を止めない

    def send(self, frame):
        if len(frame) < ETH_MIN_FRAME:
            frame += b"\x00" * (ETH_MIN_FRAME - len(frame))
        try:
            self.port.send(frame)
        except ConnectionError:
            raise
        except OSError as exc:          # 線が落ちた・送信バッファが一杯: 止めずに次へ
            print("NIC への送信に失敗: %s" % exc, flush=True)

    def recv_frames(self):
        """溜まっている枠を 1 周の上限まで読む。残りは次の select で読む。"""
        out = []
        try:
            while len(out) < NIC_TURN_FRAMES:
                frame = self.sock.recv(65536)
                if not frame:
                    raise ConnectionError("NIC closed")
                out.append(frame)
        except BlockingIOError:
            pass
        except OSError as exc:
            raise ConnectionError(str(exc)) from exc
        return out


class ListSink:
    """試験用: 送ったフレームを溜めるだけの出口。"""

    def __init__(self):
        self.frames = []

    def send(self, frame):
        self.frames.append(frame)


class Pcap:
    def __init__(self, path):
        self.f = open(path, "wb")
        self.f.write(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 1))

    def write(self, frame):
        t = time.time()
        self.f.write(struct.pack("<IIII", int(t), int((t % 1) * 1e6), len(frame), len(frame)))
        self.f.write(frame)
        self.f.flush()


# ------------------------------------------------------------------ sess 採番
class SessCounter:
    """セッション ID の**永続**採番 (TASK_N0 §1b、往復 4 の R3)。

    Agent 再起動をまたいでも再使用しない。65535 に達したら新セッションの SYN に
    応答せず、ログに枯渇を出して止まる (運用者が全 OS32 を止めて sess.txt を
    消して再開する)。state_dir が None のときはメモリ内だけ (試験の既定)。
    """

    def __init__(self, state_dir=None, start=0):
        self.path = os.path.join(state_dir, "sess.txt") if state_dir else None
        self.value = start
        if self.path and os.path.exists(self.path):
            try:
                with open(self.path) as f:
                    self.value = int(f.read().strip() or "0")
            except (OSError, ValueError):
                self.value = start

    def exhausted(self):
        return self.value >= SESS_MAX

    def alloc(self):
        if self.exhausted():
            return None
        self.value += 1
        if self.path:
            write_int_atomic(self.path, self.value)
        return self.value


# ---------------------------------------------------------------- job 採番
class MonotonicCounter:
    """job.txt に永続する単調カウンタ (sess.txt と同じ原子的書き込み)。

    枯渇の概念は無い (印刷ジョブ id は使い回さないだけでよい)。path が None の
    ときはメモリ内 (試験の既定)。Agent 再起動をまたいで最後の値から続ける。
    """

    def __init__(self, path=None, start=0):
        self.path = path
        self.value = start
        if path and os.path.exists(path):
            try:
                with open(path) as f:
                    self.value = int(f.read().strip() or "0")
            except (OSError, ValueError):
                self.value = start

    def alloc(self):
        self.value += 1
        if self.path:
            write_int_atomic(self.path, self.value)
        return self.value


# --------------------------------------------------------- 非同期子プロセス
class _RealProc:
    """subprocess.Popen を Agent の巡回に載せる薄い包み。

    stdin_bytes があれば起動直後に書き込んで閉じる (CLIP は ≤4KB でパイプに収まる)。
    poll() は None で実行中。output() は完了後に stdout を返す。kill() は冪等。

    stdout は **パイプでなく一時ファイル**にする (blocker B7): パイプだと Agent が
    poll() 非 None まで読まないため、base64 後 >64KB (≒クリップボード 49KB 超) で
    子が書き込みブロック → 4 秒で kill → 503 になる。一時ファイルなら容量非依存。
    """

    def __init__(self, cmd, stdin_bytes=None):
        stdin = subprocess.PIPE if stdin_bytes is not None else subprocess.DEVNULL
        self._outfile = tempfile.TemporaryFile()
        self._errfile = tempfile.TemporaryFile()   # nb6: 失敗時に stderr を診断へ
        self.p = subprocess.Popen(cmd, stdin=stdin, stdout=self._outfile,
                                  stderr=self._errfile)
        if stdin_bytes is not None:
            try:
                self.p.stdin.write(stdin_bytes)
            finally:
                self.p.stdin.close()
        self._out = None
        self._err = None
        self._closed = False

    def poll(self):
        return self.p.poll()

    def output(self):
        # tick は poll() が非 None になってから呼ぶので、子は終了済み =
        # stdout は一時ファイルに出揃っている。先頭から読み切る (close は
        # 別建て — 完了経路が必ず close() する、nb1)。
        if self._out is None:
            self._outfile.seek(0)
            self._out = self._outfile.read()
        return self._out

    def stderr(self):
        if self._err is None:
            self._errfile.seek(0)
            self._err = self._errfile.read()
        return self._err

    def close(self):
        """一時ファイル (stdout/stderr) の fd を閉じる。冪等 (nb1)。"""
        if self._closed:
            return
        self._closed = True
        for f in (self._outfile, self._errfile):
            try:
                f.close()
            except OSError:
                pass

    def kill(self):
        try:
            self.p.kill()
        except OSError:
            pass
        self.close()                                 # kill 経路でも fd を閉じる (nb1)


def spawn(cmd, stdin_bytes=None):
    """子プロセスを起こす唯一の口 (試験はこの名前を差し替えてスタブにする)。"""
    return _RealProc(cmd, stdin_bytes)


# -------------------------------------------------------------------- Agent
class HostAgent:
    def __init__(self, mac, state_dir=None, agent_gen=None, quiet=False,
                 rng=None, sess_start=0, allow_net=True, file_root=None,
                 spool_dir=None, print_dir=None, clip="none", printer=False,
                 lines_per_page=DEFAULT_LINES_PER_PAGE, peer=None, allow_write=(), iso=None):
        self.mac = mac
        self.configured_peer = peer
        self.quiet = quiet
        self.rng = rng or random.Random()
        self.agent_gen = agent_gen if agent_gen is not None else self.rng.randint(1, 0xFFFF)
        self.host_generation = new_generation()
        self.registry = Registry(self.host_generation)
        self.stopping = False
        self.midi = host_midi.Midi(self)
        self.notifier = Notify(self.registry, self.host_generation)
        self.operator = Operator(self.notifier)
        self.operator_socket = None
        self.sessions = SessCounter(state_dir, sess_start)
        self.allow_net = allow_net
        self.file_root = file_root
        self.iso = iso
        self.allow_write = allow_write
        self.bulk = None
        self.bulk_tx = []
        self.sfs_link = None
        self._sfs_generation = None
        # ---- N2: PRINT / CLIP サービスの設定 ----
        # ジョブ保存 (job.txt + スプール) は最初の PRINT OPEN で用意する (印刷を
        # 使わない試験に空の一時ディレクトリを撒かない)。clip の既定は none で、
        # auto は解決する (win32 が import できれば win32、WSL 道具があれば wsl)。
        self._cfg_state_dir = state_dir
        self._cfg_spool_dir = spool_dir
        self.print_dir = print_dir
        self.printer = printer
        self.lines_per_page = lines_per_page or DEFAULT_LINES_PER_PAGE
        self.clip = self._resolve_auto_clip() if clip == "auto" else clip
        self.spool_dir = None
        self.jobs_counter = None
        self.jobs = {}              # job_id -> dict(kind, state, spool, pages, error)
        # ---- 非同期の子プロセス (CLIP wsl backend、往復 3 B-1) ----
        self.pending = {}           # rid -> dict(proc, ent, finish, deadline, sess, epoch)
        self.now = time.monotonic   # 期限判定の時計 (NTP ジャンプ耐性。試験は差し替える)
        self.subproc_timeout = SUBPROC_TIMEOUT
        # ---- 現行セッション (CONFIRM で切り替わる) ----
        self.sess = 0
        self.epoch = 0
        self.peer = None            # OS32 の MAC
        self.established = False
        # ---- 候補 (SYN-ACK で 1 件だけ保持。新しい SYN で上書き) ----
        self.cand = None
        # ---- rid 台帳 ----
        self.ledger = {}            # rid -> dict(st=ACTIVE/RELEASED/HOLE, ...)
        self.high_water = 0
        # ---- 観測 ----
        self.stopped = False        # sess 枯渇で停止した
        self.counts = {"hello": 0, "request": 0, "wdata": 0, "ack": 0,
                       "window": 0, "status": 0, "release": 0, "dropped": 0,
                       "no_slot": 0, "tombstone": 0, "processing": 0}

    def notify(self, name, kind, data):
        self.notifier.notify(name, kind, data)

    # ------------------------------------------------------------ ログ
    def log(self, *a):
        if not self.quiet:
            print(*a, flush=True)

    # ------------------------------------------------------ フレーム組み立て
    def build(self, dst, op, flags=0, seq=0, ack=0, rid=0, payload=b"",
              sess=None, epoch=None):
        hdr = hdr_pack(op, flags,
                       self.epoch if epoch is None else epoch,
                       seq, ack, len(payload), rid,
                       self.sess if sess is None else sess)
        frame = dst + self.mac + struct.pack(">H", LINK_ETHERTYPE) + hdr + payload
        if len(frame) < LINK_MIN_FRAME:
            frame += b"\x00" * (LINK_MIN_FRAME - len(frame))
        return frame

    # ------------------------------------------------------------- 入口
    def handle(self, frame, out, pcap=None):
        self.check()
        if pcap:
            pcap.write(frame)
        if (len(frame) >= ETH_HDR + 3 and frame[12:14] == struct.pack(">H", LINK_ETHERTYPE)
                and frame[14:17] == SFS_MARK):
            if self.file_root is not None:
                try:
                    raw = self._sfs_backend().raw
                    raw.mac = self.mac
                    reply = raw.handle(frame)
                except (ValueError, OSError) as exc:
                    print("raw SFS: %s" % exc, file=sys.stderr, flush=True)
                    return
                if reply:
                    self._send(out, reply)
            return
        if len(frame) < ETH_HDR + LINK_HDR:
            self.counts["dropped"] += 1
            return
        dst, src = frame[:6], frame[6:12]
        et = struct.unpack(">H", frame[12:14])[0]
        if et != LINK_ETHERTYPE:
            self.counts["dropped"] += 1
            return
        op, flags, epoch, seq, ack, plen, rid, sess = hdr_unpack(frame[ETH_HDR:])
        payload = frame[ETH_HDR + LINK_HDR:ETH_HDR + LINK_HDR + plen]
        if len(payload) != plen:
            self.counts["dropped"] += 1        # 宣言長がフレームに収まらない
            return
        if not self._paylen_ok(op, flags, payload):
            self.counts["dropped"] += 1
            return

        if op == OP_HELLO:
            self._on_hello(src, flags, epoch, seq, ack, sess, payload, out)
            return
        # HELLO 以外は sess / epoch が現行と一致するものだけ
        if not self.established or sess != self.sess or epoch != self.epoch:
            self.counts["dropped"] += 1
            return
        if src != self.peer:
            self.counts["dropped"] += 1
            return

        if rid == 0 and op in (OP_ACK, OP_WINDOW):
            window = struct.unpack("<H", payload)[0] if op == OP_WINDOW else self.notifier.window
            self.notifier.ack(sess, epoch, ack, window, self.now())
            self.check()
            return

        if op in BULK_PAYLEN:
            if not rid:
                self.counts["dropped"] += 1
                return
            self._on_bulk(op, flags, rid, seq, ack, payload)
        elif op == OP_REQUEST:
            self.counts["request"] += 1
            self._on_request(rid, seq, payload, out)
        elif op == OP_WDATA:
            self.counts["wdata"] += 1
            self._on_wdata(rid, seq, payload, out)
        elif op == OP_STATUS:
            self.counts["status"] += 1
            self._on_status(rid, out)
        elif op == OP_RELEASE:
            self.counts["release"] += 1
            self._on_release(rid, out)
        elif op == OP_WINDOW:
            self.counts["window"] += 1
            self._on_window(rid, ack, struct.unpack("<H", payload[:2])[0], out)
        elif op == OP_ACK:
            self.counts["ack"] += 1
            self.note_rid(rid)
            if flags == 0:
                self._advance_delivery_ack(self.ledger.get(rid), ack)
        else:
            self.counts["dropped"] += 1

    def _paylen_ok(self, op, flags, payload):
        plen = len(payload)
        if op == bulk.S_OPEN and plen >= 3:
            if payload[1] & bulk.ORG:
                return payload[0] in (bulk.FILE_R, bulk.FILE_W) and 11 <= plen <= 265
            return plen <= 257
        if op == OP_HELLO:
            want = HELLO_PAYLEN.get(flags)
            return want is not None and plen in want
        lim = PAYLEN.get(op)
        if lim is None:
            return False
        return lim[0] <= plen <= lim[1]

    # ------------------------------------------------------- 3 way HELLO
    def _on_hello(self, src, flags, epoch, seq, ack, sess, payload, out):
        if self.configured_peer is not None and src != self.configured_peer:
            return
        self.counts["hello"] += 1
        if flags == HS_SYN:
            self._on_syn(src, epoch, seq, sess, out)
        elif flags == HS_CONFIRM:
            self._on_confirm(src, epoch, seq, ack, sess, out)
        # SYN-ACK / ESTABLISHED は Agent 発なので受けたら無視

    def _on_syn(self, src, epoch, nonce, req_sess, out):
        """候補を 1 件だけ作って SYN-ACK を返す。**現行セッションは変えない**。"""
        # Unconfirmed SYNs from the same MAC replace the nonce, not the sess.
        # A confirmed candidate must never be reused after an OS restart.
        if req_sess != 0 and self.established and req_sess == self.sess:
            assigned = self.sess                      # セッション内の再同期
        elif (self.cand is not None and not self.cand.get("confirmed")
              and self.cand["mac"] == src and self.cand["req_sess"] == req_sess):
            assigned = self.cand["sess"]
        else:
            assigned = self.sessions.alloc()
            if assigned is None:
                self.stopped = True
                self.log("sess exhausted (%d): refusing new sessions. "
                         "stop every OS32, remove sess.txt, restart." % SESS_MAX)
                return
        c = {"mac": src, "sess": assigned, "epoch": epoch,
             "os32_nonce": nonce, "agent_nonce": self.rng.randint(1, 0xFFFFFFFF),
             "req_sess": req_sess, "req_epoch": epoch}
        self.cand = c
        pl = (struct.pack("<HHH", self.agent_gen, c["req_sess"], c["req_epoch"])
              + self.notifier.hello_extension())
        self._send(out, self.build(src, OP_HELLO, HS_SYNACK, seq=c["os32_nonce"],
                            ack=c["agent_nonce"], payload=pl,
                            sess=c["sess"], epoch=c["epoch"]))
        self.log("SYN from %s (sess %d epoch %d) -> SYN-ACK sess %d"
                 % (mac_str(src), req_sess, epoch, c["sess"]))

    def _on_confirm(self, src, epoch, nonce, ack, sess, out):
        c = self.cand
        if c is None or c["mac"] != src or c["os32_nonce"] != nonce or \
                c["agent_nonce"] != ack or c["sess"] != sess or c["epoch"] != epoch:
            return                                    # 遅延した旧 CONFIRM
        if not (self.established and self.sess == c["sess"] and self.epoch == c["epoch"]):
            self._switch_to(c)
        self._send(out, self.build(src, OP_HELLO, HS_ESTAB, seq=c["agent_nonce"],
                            ack=c["os32_nonce"],
                            payload=struct.pack("<H", self.agent_gen)
                            + self.notifier.hello_extension()))
        if not c.get("confirmed"):
            self.notifier.session(self.sess, self.epoch, self.now())
            c["confirmed"] = True
        self.log("CONFIRM ok -> ESTABLISHED sess %d epoch %d" % (self.sess, self.epoch))

    def _switch_to(self, c):
        self._retire_bulk()
        self.midi.close()
        # セッション / epoch が動く = 旧 rid は失効する。実行中の子プロセスも
        # 捨てる (結果を旧セッションへ返さない。往復 3 B-1)。
        for job in self.pending.values():
            job["proc"].kill()
            self._print_failed(job["ent"], "session changed")
        self.pending = {}
        new_sess = c["sess"] != self.sess
        self.operator.session_reset(keep_pending=not new_sess)
        self.sess, self.epoch, self.peer = c["sess"], c["epoch"], c["mac"]
        self.operator.session_start((self.sess, self.epoch))
        self.established = True
        if new_sess:
            self.ledger = {}                          # セッションが変われば墓標も捨てる
            self.high_water = 0
        else:
            # 同じ sess の epoch 更新: ACTIVE は捨て、HOLE は墓標へ、RELEASED は保つ
            for rid in list(self.ledger):
                st = self.ledger[rid]["st"]
                if st == "ACTIVE":
                    del self.ledger[rid]
                elif st == "HOLE":
                    self.ledger[rid] = {"st": "RELEASED"}

    # --------------------------------------------------------- rid 台帳
    def note_rid(self, rid):
        """通常の台帳で扱う要求番号で high_water を上げ、隙間を HOLE にする。"""
        if rid == 0 or rid <= self.high_water:
            return
        first = self.high_water + 1
        if rid - first > HOLE_FILL_MAX:
            first = rid - HOLE_FILL_MAX               # 異常な跳躍への歯止め
        for r in range(first, rid):
            self.ledger.setdefault(r, {"st": "HOLE"})
        self.high_water = rid

    def _active_count(self):
        return sum(1 for e in self.ledger.values() if e["st"] == "ACTIVE")

    def _reap_tombstones(self):
        """規則 (5): RELEASED は rid <= high_water - 8 で落としてよい。
        ACTIVE / HOLE は落とさない (長寿命の結果と未受理の穴を守る)。"""
        cut = self.high_water - TOMB_WINDOW
        for rid in [r for r, e in self.ledger.items()
                    if e["st"] == "RELEASED" and r <= cut]:
            del self.ledger[rid]

    def _ctl(self, rid, status, out):
        self._send(out, self.build(self.peer, OP_RESPONSE, F_CTRL, rid=rid,
                            payload=struct.pack("<HI", status, 0)))

    def check(self):
        if self.stopping:
            raise InterruptedError('agent stopping')
        self.midi.check()

    def _send(self, out, frame):
        self.check()
        out.send(frame)
        self.check()

    def _biz(self, rid, status, length, out):
        ent = self.ledger[rid]
        self.check()
        if 'owner' in ent and ent['owner'] != self.midi.owner:
            status, length = ent['resp'] = (410, 0)
        frame = self.build(self.peer, OP_RESPONSE, 0, rid=rid,
                           payload=struct.pack("<HI", status, length))
        self.check()
        if status == 200 and 'owner' in ent and ent['owner'] != self.midi.owner:
            raise ConnectionError('stale MIDI success')
        if status == 200 and 'probe' in ent and not self.midi.valid_probe(ent):
            ent['resp'] = (503, 0)
            ent['deliver'] = ent['body'] = None
            return self._biz(rid, 503, 0, out)
        out.send(frame)
        if status == 200 and 'probe' in ent and ent['deliver']['acked'] < ent['deliver']['nframes']:
            ent['delivering'] = True
        self.check()

    def _ack(self, rid, seq, out, flags=0):
        self._send(out, self.build(self.peer, OP_ACK, flags, rid=rid, ack=seq))

    # -------------------------------------------------------- REQUEST
    def _on_request(self, rid, seq, payload, out):
        if rid == 0 or seq != 0:
            self.counts["dropped"] += 1
            return
        known = self.ledger.get(rid)
        new = rid > self.high_water
        self.note_rid(rid)
        if known is not None and known["st"] == "ACTIVE":
            owner = self.midi.owner
            self._ack(rid, known["last_seq"], out)     # (2) 重複: 再実行しない
            if owner and known.get("owner") == owner and not self.midi.owner:
                raise ConnectionError("MIDI expired during ACK")
            if known.get("resp") is not None:
                self._biz(rid, known["resp"][0], known["resp"][1], out)
            return
        if known is not None and known["st"] == "RELEASED":
            self.counts["tombstone"] += 1              # (3) 墓標
            self._ctl(rid, CTL_TOMBSTONE, out)
            return
        if known is None and not new:
            self.counts["tombstone"] += 1              # (3) 落とした墓標
            self._ctl(rid, CTL_TOMBSTONE, out)
            return
        # (1) 新規 / (2') HOLE の受理
        if self._active_count() >= ACTIVE_MAX:
            self.counts["no_slot"] += 1
            self.ledger[rid] = {"st": "HOLE"}          # 穴として残す (墓標にしない)
            self._ctl(rid, CTL_NO_SLOT, out)
            return
        ent = {"st": "ACTIVE", "req": payload, "last_seq": 0, "decl": 0,
               "got": b"", "resp": None, "body": None, "gen": None,
               "deliver": None, "job": None, "is_data": False,
               "body_done": False}
        self.ledger[rid] = ent
        owner = self.midi.owner
        self._ack(rid, 0, out)
        if owner and not self.midi.owner and payload.split()[:1] == [b"os32.midi"]:
            raise ConnectionError("MIDI expired during request ACK")
        self._reap_tombstones()
        self._serve(rid, ent, out)

    # ---------------------------------------------------------- WDATA
    def _on_wdata(self, rid, seq, payload, out):
        ent = self.ledger.get(rid)
        self.note_rid(rid)
        if ent is None or ent["st"] != "ACTIVE":
            if ent is not None and ent["st"] == "RELEASED":
                self._ctl(rid, CTL_TOMBSTONE, out)
            return
        # B1 (往復 2 新 1): ACTIVE な rid の WDATA は decl / resp に依らず必ず
        # 累積 ACK する。本文を got に足すのは resp 未定・宣言長ありのときだけ
        # (要求行で 400 した rid = decl 0 でも WDATA は ACK し本文は捨てる)。
        if seq == ent["last_seq"] + 1:
            ent["last_seq"] = seq
            if ent["resp"] is None and ent["decl"] > 0:
                room = ent["decl"] - len(ent["got"])
                if (ent.get("line", "").startswith("PDIAG ") or
                        ent.get("sfs_deadline") is not None) and len(payload) > room:
                    self._answer(rid, ent, HTTP_BAD, b"", None, out)
                else:
                    ent["got"] += payload[:room]
        # 重複 / 先行は本文を触らず累積 ACK だけ返す (Go-Back-N)
        self._ack(rid, ent["last_seq"], out)
        if (ent["resp"] is None and ent["decl"] > 0
                and not ent["body_done"] and len(ent["got"]) >= ent["decl"]):
            ent["body_done"] = True
            self._finish_body(rid, ent, out)

    # --------------------------------------------------------- STATUS
    def _on_status(self, rid, out):
        ent = self.ledger.get(rid)
        self.note_rid(rid)
        if ent is not None and ent["st"] == "ACTIVE":
            if ent["resp"] is not None:
                self._biz(rid, ent["resp"][0], ent["resp"][1], out)   # 再提示
            else:
                self.counts["processing"] += 1
                self._ctl(rid, CTL_PROCESSING, out)
            return
        self.counts["tombstone"] += 1
        self._ctl(rid, CTL_TOMBSTONE, out)             # RELEASED / HOLE / 未知

    # -------------------------------------------------------- RELEASE
    def _on_release(self, rid, out):
        if self.midi.owner and self.midi.owner[2] == rid:
            self.midi.close()
        self.note_rid(rid)
        job = self.pending.pop(rid, None)              # 実行中の子は結果ごと捨てる
        if job is not None:
            job["proc"].kill()
            self._print_failed(job["ent"], "released")
        self.ledger[rid] = {"st": "RELEASED"}          # (4) 先着でも墓標を作る
        self._reap_tombstones()
        self._ack(rid, 0, out, flags=F_RELACK)

    # ---------------------------------------------------- ACK / WINDOW
    @staticmethod
    def _advance_delivery_ack(ent, ack):
        if ent is None or ent["st"] != "ACTIVE" or ent["deliver"] is None:
            return False
        d = ent["deliver"]
        if not d["acked"] < ack <= d["max_sent"]:
            return False
        if ack == d["nframes"]:
            ent.pop("delivering", None)
        d["acked"] = ack
        d["sent"] = max(d["sent"], ack)
        d["stall"] = 0
        return True

    def _on_window(self, rid, ack, credit, out):
        ent = self.ledger.get(rid)
        self.note_rid(rid)
        if ent is None or ent["st"] != "ACTIVE" or ent["deliver"] is None:
            return
        d = ent["deliver"]
        if not self._advance_delivery_ack(ent, ack):
            d["stall"] += 1
            if d["stall"] >= 8 and d["sent"] > d["acked"]:
                d["retx"] += d["sent"] - d["acked"]    # ack が進まない = 欠落
                d["sent"] = d["acked"]
                d["stall"] = 0
        d["credit"] = credit
        self._pump(rid, ent, out)

    @staticmethod
    def _frame_pages(d, seq):
        ln = min(d["plen"], d["total"] - (seq - 1) * d["plen"])
        return (ETH_HDR + LINK_HDR + ln + RX_OVERHEAD + LINK_PAGE_BYTES - 1) // LINK_PAGE_BYTES

    def _pump(self, rid, ent, out):
        d = ent["deliver"]
        while d["sent"] < d["nframes"]:
            if d["sent"] - d["acked"] >= RX_DATA_FRAMES:
                break
            inflight = sum(self._frame_pages(d, seq)
                           for seq in range(d["acked"] + 1, d["sent"] + 1))
            pages = self._frame_pages(d, d["sent"] + 1)
            if inflight + max(FRAME_PAGES, pages) > d["credit"]:
                break
            seq = d["sent"] + 1
            if seq == d["dropseq"] and not d["dropped"]:
                d["dropped"] = True                    # 1 回だけ落とす (Go-Back-N)
                d["sent"] = seq
                continue
            off = (seq - 1) * d["plen"]
            ln = min(d["plen"], d["total"] - off)
            body = ent["gen"](off, ln) if ent["gen"] else ent["body"][off:off + ln]
            self._send(out, self.build(self.peer, OP_DATA, seq=seq, rid=rid, payload=body))
            d["sent"] = seq
            d["max_sent"] = max(d["max_sent"], seq)
            d["max_inflight"] = max(d["max_inflight"],
                                    inflight + pages)
        if d["sent"] >= d["nframes"] and not d["eof"]:
            self._send(out, self.build(self.peer, OP_EOF, seq=d["nframes"] + 1, rid=rid))
            d["eof"] = True

    # -------------------------------------------------------- サービス
    def _decl(self, s, hi):
        """宣言長を 10 進のみで読み 1〜hi に収める。範囲外 / 非数は None。"""
        if not DECL_RE.match(s or ""):
            return None
        v = int(s)
        return v if 1 <= v <= hi else None

    def _serve(self, rid, ent, out):
        """要求行を読む。宣言長のある要求は本文を待ち、無い要求はすぐ答える。"""
        line = ent["req"].decode("latin1").strip()
        aliases = {"os32.clip": "CLIP", "os32.print": "PRINT", "os32.http": "GET"}
        named = line.split(None, 1)
        name = named[0] if named else ""
        args = named[1] if len(named) > 1 else ""
        if name == "os32.midi":
            if not ent["req"].isascii() or re.search(rb"[\x1c-\x1f]", ent["req"]):
                status, body = 400, b""
            else:
                status, body = self.midi.dispatch(rid, args, ent)
            self.check()
            if ent.get("owner") and ent["owner"] != self.midi.owner:
                raise ConnectionError("MIDI expired before commit")
            self._answer(rid, ent, status, body, None, out)
            return
        if name == "os32.conv.image":
            self._service_conv_image(rid, ent, args, out)
            return
        if name == "os32.time" and args == "GET":
            line = "TIME"
        elif name in aliases:
            # HTTP の新しい口は os32.http GET <url>。
            line = args if name == "os32.http" else aliases[name] + " " + args
        elif line == "LIST" or "." in name:
            status, body = self.registry.dispatch(line, b"")
            self._answer(rid, ent, status, body, None, out)
            return
        ent["line"] = line
        parts = line.split()
        verb = parts[0].upper() if parts else ""
        # --- 宣言長 (WDATA) のある要求。範囲は要求行の時点で検査 (B2) ---
        if verb in ("RSH", "GS", "PDIAG", "LOG"):
            if verb == "RSH" and len(parts) > 1 and parts[1] == "READY":
                self._service_rshell(rid, ent, parts, out)
            elif verb == "PDIAG" and len(parts) == 6 and parts[5] == "0":
                # A refused diagnostic (non-zero status) carries no body and so no WDATA.
                ent["got"] = b""
                self._service_rshell(rid, ent, parts, out)
            else:
                expected = 7 if verb == "LOG" else (5 if parts[:2] == ["RSH", "ACCEPT"] else 6)
                decl = self._decl(parts[-1] if len(parts) == expected else "", RESULT_MAX if verb != "LOG" else DECL_MAX_BYTES)
                if decl is None:
                    self._answer(rid, ent, HTTP_BAD, b"", None, out)
                else:
                    ent["decl"] = decl
            return
        if verb == "SFS":
            decl = self._decl(parts[2] if len(parts) == 3 and parts[1] == "CALL" else "",
                              SFS_MAX_FRAME)
            if decl is None:
                self._answer(rid, ent, HTTP_BAD, b"", None, out)
            else:
                ent["decl"] = decl
                ent["sfs_deadline"] = self.now() + SFS_CALL_TIMEOUT
            return
        if verb == "ECHO":
            decl = self._decl(parts[1] if len(parts) > 1 else "", DECL_MAX_BYTES)
            if decl is None:
                self._answer(rid, ent, HTTP_BAD, b"", None, out)
                return
            ent["decl"] = decl
            return                                       # WDATA を待つ
        if verb == "CLIP" and len(parts) >= 3 and parts[1].upper() == "PUT":
            decl = self._decl(parts[2], CLIP_PUT_MAX)
            if decl is None:
                self._answer(rid, ent, HTTP_BAD, b"", None, out)
                return
            ent["decl"] = decl
            return
        if verb == "PRINT" and len(parts) >= 2 and parts[1].upper() == "DATA":
            self._serve_print_data(rid, ent, parts, out)
            return
        if verb == "PUT":
            decl = self._decl(parts[-1] if len(parts) > 1 else "", DECL_MAX_BYTES)
            if decl is None:
                self._answer(rid, ent, HTTP_BAD, b"", None, out)
                return
            ent["decl"] = decl                           # 本文を受け切って 501 (B6)
            return
        self._service_now(rid, ent, verb, parts, line, out)

    def _serve_print_data(self, rid, ent, parts, out):
        """PRINT DATA <id> <len>: 本文を待つ前に id / 状態 / 並行を検査 (B-2)。"""
        job_id = None
        if len(parts) >= 3 and DECL_RE.match(parts[2]):
            job_id = int(parts[2])
        job = self.jobs.get(job_id) if job_id is not None else None
        if job is None:                                  # 未知 id → 409
            self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
            return
        if job["state"] != "open":                       # done / error への DATA → 409
            self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
            return
        if self._job_pending_data(job_id, rid):          # 本文未完了の DATA が別に居る
            self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
            return
        decl = self._decl(parts[3] if len(parts) >= 4 else "", DECL_MAX_BYTES)
        if decl is None:                                 # 0 / 非数 / 超過 → 400
            self._answer(rid, ent, HTTP_BAD, b"", None, out)
            return
        ent["decl"] = decl
        ent["job"] = job_id
        ent["is_data"] = True
        # WDATA を待つ

    def _job_pending_data(self, job_id, skip_rid):
        """同一 job に本文未完了 (resp is None) の DATA rid が居るか (自 rid 除外)。"""
        for r, e in self.ledger.items():
            if (r != skip_rid and e.get("st") == "ACTIVE" and e.get("is_data")
                    and e.get("job") == job_id and e.get("resp") is None):
                return True
        return False

    def _service_now(self, rid, ent, verb, parts, line, out):
        if verb == "PING":
            self._answer(rid, ent, 200, b"", None, out)
        elif verb == "PRINT":
            self._service_print(rid, ent, parts, out)
        elif verb == "CLIP":
            self._service_clip(rid, ent, parts, out)
        elif verb == "TIME":
            body = time.strftime("%Y-%m-%d %H:%M:%S").encode()
            self._answer(rid, ent, 200, body, None, out)
        elif verb == "GET":
            self._service_get(rid, ent, parts[1] if len(parts) > 1 else "", out)
        elif verb == "BULK":
            count, plen = int(parts[1]), int(parts[2])
            self._answer(rid, ent, 200, None,
                         (lambda off, ln: bytes((off + k) & 0xFF for k in range(ln))),
                         out, total=count * plen, plen=plen)
        elif verb == "STREAM":
            total, plen, drop = int(parts[1]), int(parts[2]), int(parts[3])
            self._answer(rid, ent, 200, None,
                         (lambda off, ln: bytes((off + k) & 0xFF for k in range(ln))),
                         out, total=total, plen=plen, dropseq=drop)
        else:
            self.log("unknown request: %r" % line)
            status, body = self.registry.dispatch(line, b"")
            self._answer(rid, ent, status, body, None, out)

    def _service_rshell(self, rid, ent, parts, out):
        status, body = HTTP_BAD, b""
        session = (self.sess, self.epoch)
        if len(parts) == 7 and parts[:2] == ["RSH", "READY"] and parts[4] == "1":
            if self.operator.accept_ready(self.host_generation, session, parts[2],
                                          parts[3], parts[5], parts[6]):
                service = {"cui": RSHELL, "gui": GSERIAL, "diag": 65532}[parts[3]]
                body = ("gen %d svc %d\n" % (self.host_generation, service)).encode()
                status = HTTP_OK
        elif len(parts) == 6 and parts[0] in ("RSH", "GS", "PDIAG") and parts[1] == "OUT":
            if DECL_RE.fullmatch(parts[4]) and DECL_RE.fullmatch(parts[5]):
                length = int(parts[5])
                if parts[0] == "RSH":
                    if self.operator.accept_rsh_out(self.host_generation, session, parts[2], parts[3],
                                                    int(parts[4]), ent["got"], length):
                        status = HTTP_OK
                elif length == len(ent["got"]) and self.operator.accept_output(
                        self.host_generation, session, parts[2], parts[3], int(parts[4]),
                        ent["got"], length, {"GS": "gui", "PDIAG": "diag"}[parts[0]]):
                    status = HTTP_OK
        elif len(parts) == 5 and parts[:2] == ["RSH", "ACCEPT"]:
            if (DECL_RE.fullmatch(parts[4]) and self.operator.accept_handoff(
                    self.host_generation, session, parts[2], parts[3],
                    ent["got"], int(parts[4]))):
                status = HTTP_OK
        self._answer(rid, ent, status, body, None, out)

    def _service_log(self, rid, ent, parts, out):
        if (len(parts) != 7 or not re.fullmatch(r"[0-9a-fA-F]{32}", parts[1]) or
                not all(DECL_RE.fullmatch(x) for x in parts[2:]) or
                int(parts[6]) != len(ent["got"])):
            self._answer(rid, ent, HTTP_BAD, b"", None, out)
            return
        record = dict(boot=parts[1].lower(), seq=int(parts[2]), drop_records=int(parts[3]),
                      drop_bytes=int(parts[4]), flags=int(parts[5]), text=ent["got"])
        self.log("LOG", record)
        if self.operator_socket is not None:
            self.operator_socket.publish_log(record)
        self._answer(rid, ent, HTTP_OK, b"", None, out)

    def _service_get(self, rid, ent, resource, out):
        if resource.startswith("/pattern/"):
            try:
                n = int(resource[len("/pattern/"):])
            except ValueError:
                n = 0
            self._answer(rid, ent, 200, None,
                         (lambda off, ln: bytes((off + k) & 0xFF for k in range(ln))),
                         out, total=n)
        elif resource.startswith("http://") or resource.startswith("https://"):
            self._service_get_http(rid, ent, resource, out)
        elif resource.startswith("/file/"):
            self._service_get_file(rid, ent, resource[len("/file/"):], out)
        elif resource == "/status/503":
            self._answer(rid, ent, 503, b"", None, out)     # B7: 業務の 503
        elif resource == "/status/410":
            self._answer(rid, ent, 410, b"gone body", None, out)  # B7: 本文付き 410
        else:
            self._answer(rid, ent, 404, b"", None, out)

    def _service_get_http(self, rid, ent, resource, out):
        """GET http(s): 主ループを塞がぬよう子プロセスで urllib を回す (§7 B4)。
        --offline (allow_net False) は実 HTTP を出さず即 502。"""
        if not self.allow_net:
            self._answer(rid, ent, 502, b"", None, out)
            return
        try:
            proc = spawn([sys.executable, "-c", GET_CHILD, resource])
        except SUBPROC_ERRORS as e:
            self.log("GET %s spawn failed: %s" % (resource, e))
            self._answer(rid, ent, 502, b"", None, out)
            return
        self._start_async(rid, ent, proc, self._finish_get, timeout=GET_TIMEOUT)

    def _finish_get(self, proc):
        """子の stdout = "status\\n" + 本文。子 rc≠0 は status 行があっても 502。"""
        if proc.poll():                                  # 途中断 → 502 (200 に化けさせない)
            return (502, b"")
        raw = proc.output()
        nl = raw.find(b"\n")
        if nl < 0:                                       # status 行が無い = 壊れた
            return (502, b"")
        try:
            status = int(raw[:nl])
        except ValueError:
            return (502, b"")
        return (status, raw[nl + 1:])

    def _file_target(self, rel):
        """GET と CONVERT は --file-root 内の実パスだけを許す。"""
        if not self.file_root:
            return None
        try:
            root = os.path.realpath(self.file_root)
            target = os.path.realpath(os.path.join(root, rel.lstrip("/")))
            inside = os.path.commonpath([root, target]) == root
        except (ValueError, OSError):                    # 埋め込み NUL / 別ドライブ (commonpath) など
            inside = False
        return target if inside else None

    def _service_conv_image(self, rid, ent, args, out):
        parts = args.split(None, 2)
        dimensions = []
        if parts[:2] == ["CONVERT", "idx8"]:
            fields = parts[2].split(None, 3) if len(parts) == 3 else []
            if (len(fields) != 4 or fields[2] not in ("16", "256") or
                    not all(v.isascii() and v.isdecimal() and 1 <= int(v) <= 2048
                            for v in fields[:2])):
                self._answer(rid, ent, 400, b"", None, out)
                return
            dimensions = fields[:3]
            parts[2] = fields[3]
        elif len(parts) != 3 or parts[:2] != ["CONVERT", "osri"]:
            self._answer(rid, ent, 400, b"", None, out)
            return
        source = parts[2]
        if source.startswith("/file/"):
            source = self._file_target(source[len("/file/"):])
            if source is None:
                self._answer(rid, ent, 403, b"", None, out)
                return
        elif source.startswith(("http://", "https://")):
            if not self.allow_net:
                self._answer(rid, ent, 502, b"", None, out)
                return
        else:
            self._answer(rid, ent, 400, b"", None, out)
            return
        script = os.path.join(os.path.dirname(__file__), "host_conv_image.py")
        try:
            proc = spawn([sys.executable, script, source, *dimensions])
        except SUBPROC_ERRORS as e:
            self.log("CONVERT spawn failed: %s" % e)
            self._answer(rid, ent, 502, b"", None, out)
            return
        self._start_async(rid, ent, proc, self._finish_get, timeout=GET_TIMEOUT)

    def _service_get_file(self, rid, ent, rel, out):
        target = self._file_target(rel)
        if target is None:
            self._answer(rid, ent, 403, b"", None, out)
            return
        try:
            with open(target, "rb") as fh:
                body = fh.read()
        except OSError:
            self._answer(rid, ent, 404, b"", None, out)
        else:
            self._answer(rid, ent, 200, body, None, out)

    def _finish_body(self, rid, ent, out):
        """宣言長ぶんの WDATA を受け切った要求に答える (verb で分岐)。"""
        parts = ent.get("line", ent["req"].decode("latin1").strip()).split()
        verb = parts[0].upper() if parts else ""
        sub = parts[1].upper() if len(parts) > 1 else ""
        if verb == "SFS":
            self._service_sfs(rid, ent, out)
        elif verb in ("RSH", "GS", "PDIAG"):
            self._service_rshell(rid, ent, parts, out)
        elif verb == "LOG":
            self._service_log(rid, ent, parts, out)
        elif verb == "ECHO":
            self._answer(rid, ent, 200, ent["got"], None, out)   # 折り返し
        elif verb == "PRINT" and sub == "DATA":
            self._print_data_finish(rid, ent, out)
        elif verb == "CLIP" and sub == "PUT":
            self._clip_put_finish(rid, ent, out)
        else:
            self._answer(rid, ent, HTTP_NOT_IMPL, b"", None, out)  # PUT ほか (B6)

    def _queue_bulk(self, op, flags, rid, seq, ack, body):
        self.bulk_tx.append(self.build(self.peer, op, flags, seq, ack, rid, body))

    def _on_bulk(self, op, flags, rid, seq, ack, payload):
        if self.bulk is None:
            if op != bulk.S_OPEN:
                return
            self.bulk = bulk.StreamLedger(BulkIO(None), self.now, self._queue_bulk,
                                          lambda alias: open_image(self.iso, alias))
        if self.bulk.io.fs is None and self.file_root is not None:
            try:
                self.bulk.io.fs = self._sfs_backend().fs
            except (ValueError, OSError):
                pass  # the root may appear later
        self.bulk.receive(op, flags, rid, seq, ack, payload)

    def _retire_bulk(self):
        self.bulk_tx.clear()
        if self.bulk:
            self.bulk.retire()
            self.bulk = None

    def close_files(self):
        self._retire_bulk()
        link = self.sfs_link
        if link:
            link.fs.close()

    def bulk_timeout(self):
        return 0 if self.bulk and self.bulk.busy() else TICK_INTERVAL

    def _sfs_backend(self):
        # Link rid/session changes must not erase the SFS sid/seq replay cache.
        if self.sfs_link is None or self._sfs_generation != self.host_generation:
            self.sfs_link = SfsLink(self.file_root, allow_write=self.allow_write,
                                    peer=self.configured_peer)
            self._sfs_generation = self.host_generation
        return self.sfs_link

    def _service_sfs(self, rid, ent, out):
        if len(ent["got"]) != ent["decl"]:
            self._answer(rid, ent, HTTP_BAD, b"", None, out)
            return
        if self.now() >= ent["sfs_deadline"] or self.file_root is None:
            self._answer(rid, ent, HTTP_UNAVAIL, b"", None, out)
            return
        try:
            body = self._sfs_backend().call(ent["got"], self.peer)
        except (ValueError, OSError):
            self._answer(rid, ent, HTTP_BAD, b"", None, out)
            return
        if self.now() >= ent["sfs_deadline"]:
            self._answer(rid, ent, HTTP_UNAVAIL, b"", None, out)
            return
        self._answer(rid, ent, 200, body, None, out)

    def _answer(self, rid, ent, status, body, gen, out,
                total=None, plen=STREAM_PLEN, dropseq=0):
        if total is None:
            total = len(body) if body is not None else 0
        ent["body"] = body
        ent["gen"] = gen
        ent["resp"] = (status, total)
        # B3: 200 に限らず total>0 なら本文を配送できる (409 / 500 / 503 も本文可)。
        if total > 0:
            nframes = (total + plen - 1) // plen
            ent["deliver"] = {"total": total, "plen": plen, "nframes": nframes,
                              "sent": 0, "max_sent": 0, "acked": 0,
                              "credit": 0, "eof": False,
                              "dropseq": dropseq, "dropped": False, "stall": 0,
                              "retx": 0, "max_inflight": 0}
        self._biz(rid, status, total, out)
        self.log("rid %d -> %d, %d bytes" % (rid, status, total))

    # ----------------------------------------------------- N2: 非同期の巡回
    def tick(self, out):
        """常駐ループが毎周呼ぶ。子プロセスの完了 / 期限を拾って応答する。"""
        now = self.now()
        self.check()
        for op, flags, seq, ack, rid, window, payload in self.notifier.tick(now):
            self._send(out, self.build(self.peer, op, flags, seq=seq, ack=ack,
                                rid=rid, payload=payload))
        self.check()
        for rid, ent in list(self.ledger.items()):
            if (ent.get("resp") is None and "sfs_deadline" in ent
                    and now >= ent["sfs_deadline"]):
                self._answer(rid, ent, HTTP_UNAVAIL, b"", None, out)
        for rid in list(self.pending):
            job = self.pending[rid]
            ent = job["ent"]
            cur = self.ledger.get(rid)
            # RELEASE / epoch 切替でこの rid が失効していたら結果を捨てる
            if (cur is not ent or cur.get("st") != "ACTIVE" or not self.established
                    or self.sess != job["sess"] or self.epoch != job["epoch"]):
                job["proc"].kill()
                del self.pending[rid]
                continue
            try:
                rc = job["proc"].poll()
            except SUBPROC_ERRORS as e:
                job["proc"].kill()
                self._print_failed(ent, str(e))
                del self.pending[rid]
                self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
                continue
            if rc is None:
                if now >= job["deadline"]:               # 期限超過 → kill + 503
                    job["proc"].kill()
                    self._print_failed(ent, "timeout")
                    del self.pending[rid]
                    self._answer(rid, ent, HTTP_UNAVAIL,
                                 self._err_body("timeout"), None, out)
                continue
            del self.pending[rid]                        # 完了 → finisher で判定
            proc = job["proc"]
            try:
                status, body = job["finish"](proc)
            except SUBPROC_ERRORS as e:
                status, body = HTTP_UNAVAIL, self._err_body(self._exc_msg(e))
            finally:
                closer = getattr(proc, "close", None)
                if closer is not None:
                    closer()                             # nb1: 完了経路でも fd を閉じる
            self._answer(rid, ent, status, body, None, out)

        if self.bulk:
            self.bulk.poll(BULK_TURN_FRAMES)
        for frame in self.bulk_tx:
            self._send(out, frame)
        self.bulk_tx.clear()

    def _print_failed(self, ent, message):
        job = self.jobs.get(ent.get("print_job"))
        if job is not None:
            job["state"], job["error"] = "error", message

    def _start_async(self, rid, ent, proc, finish, timeout=None):
        # 期限は要求種別ごと (§7 B4): CLIP は subproc_timeout (4 秒)、GET は 25 秒。
        deadline = self.now() + (self.subproc_timeout if timeout is None else timeout)
        self.pending[rid] = {"proc": proc, "ent": ent, "finish": finish,
                             "deadline": deadline,
                             "sess": self.sess, "epoch": self.epoch}

    @staticmethod
    def _err_body(msg):
        return ("error %s" % msg).encode("utf-8", "replace")

    @staticmethod
    def _exc_msg(e):
        """503 本文に載せる文言。子の stderr を含む診断があればそれを使う (nb6)。"""
        return getattr(e, "os32_msg", None) or e

    @staticmethod
    def _subproc_failed(proc, name, rc):
        """rc≠0 の子プロセスを CalledProcessError にする。stderr を診断へ (nb6)。"""
        err = b""
        get_err = getattr(proc, "stderr", None)
        if get_err is not None:
            try:
                err = get_err() or b""
            except OSError:
                err = b""
        msg = "%s exit %d" % (name, rc)
        tail = err.decode("utf-8", "replace").strip()
        if tail:
            msg += ": " + tail
        e = subprocess.CalledProcessError(rc, name)
        e.os32_msg = msg
        return e

    # ----------------------------------------------------- N2: PRINT
    def _ensure_jobs(self):
        """最初の PRINT OPEN でジョブ保存 (job.txt + スプール) を用意する。"""
        if self.jobs_counter is not None:
            return
        base = self._cfg_state_dir or tempfile.mkdtemp(prefix="os32-jobstate-")
        self.spool_dir = self._cfg_spool_dir or os.path.join(base, "spool")
        os.makedirs(self.spool_dir, exist_ok=True)
        if self.print_dir:
            os.makedirs(self.print_dir, exist_ok=True)
        self.jobs_counter = MonotonicCounter(os.path.join(base, "job.txt"))

    def _service_print(self, rid, ent, parts, out):
        """PRINT OPEN / CLOSE / STATUS (DATA は _serve で本文を待つ)。"""
        sub = parts[1].upper() if len(parts) > 1 else ""
        if sub == "OPEN":
            self._print_open(rid, ent, parts, out)
        elif sub == "CLOSE":
            self._print_close(rid, ent, parts, out)
        elif sub == "STATUS":
            self._print_status(rid, ent, parts, out)
        else:
            self._answer(rid, ent, HTTP_BAD, b"", None, out)

    def _print_open(self, rid, ent, parts, out):
        # PRINT OPEN <name...> <kind>。name は空白を許す (nb7)、パスには使わない。
        if len(parts) < 4:
            self._answer(rid, ent, HTTP_BAD, b"", None, out)     # name が空
            return
        kind = parts[-1].lower()
        name = " ".join(parts[2:-1]).strip()
        if not name:
            self._answer(rid, ent, HTTP_BAD, b"", None, out)
            return
        if kind == "raw" and not (self.printer and sys.platform == "linux"):
            self._answer(rid, ent, HTTP_NOT_IMPL, b"", None, out)  # raw は v2
            return
        if kind not in ("text", "raw"):
            self._answer(rid, ent, HTTP_BAD, b"", None, out)       # 未知 kind
            return
        # nb(c): ジョブ保存の用意 (makedirs) / id 採番 (job.txt 書き込み) /
        # スプール作成のどれが失敗しても Agent は落とさず 500 + error で返す。
        try:
            self._ensure_jobs()
            jid = self.jobs_counter.alloc()
            spool = os.path.join(self.spool_dir,
                                 "%d-%d.txt" % (int(time.time()), jid))
            with open(spool, "wb"):                      # 空のスプールを作る
                pass
        except OSError as e:
            self._answer(rid, ent, HTTP_ISE, self._err_body(e), None, out)
            return
        self.jobs[jid] = {"kind": kind, "state": "open", "spool": spool,
                          "pages": 0, "error": None}
        self._answer(rid, ent, 200, ("job %d" % jid).encode(), None, out)

    def _print_data_finish(self, rid, ent, out):
        """PRINT DATA の本文をスプールに追記する (追記失敗 → 500、state=error)。"""
        job = self.jobs.get(ent["job"])
        if job is None or job["state"] != "open":
            self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
            return
        try:
            with open(job["spool"], "ab") as f:
                f.write(ent["got"])
        except OSError as e:                             # 満杯 / 権限 (nb5)
            job["state"] = "error"
            job["error"] = str(e)
            self._answer(rid, ent, HTTP_ISE, self._err_body(e), None, out)
            return
        self._answer(rid, ent, 200, b"", None, out)

    def _print_status(self, rid, ent, parts, out):
        job = self._lookup_job(parts, 2)
        if job is None:
            self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
            return
        st = job["state"]
        if st in ("open", "queued"):
            body = b"queued"
        elif st == "done":
            body = b"done"
        else:
            body = self._err_body(job["error"] or "print failed")
        self._answer(rid, ent, 200, body, None, out)

    def _print_close(self, rid, ent, parts, out):
        job_id = self._parse_job_id(parts, 2)
        job = self.jobs.get(job_id) if job_id is not None else None
        if job is None:                                  # 未知 id → 409
            self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
            return
        if self._job_pending_data(job_id, rid):          # 本文未完了の DATA → 409
            self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
            return
        if job["state"] == "done":                       # 再 CLOSE は冪等 200
            self._answer(rid, ent, 200, b"pages %d" % job["pages"], None, out)
            return
        if self.printer and sys.platform == "linux":
            if any(p["ent"].get("print_job") == job_id for p in self.pending.values()):
                self._answer(rid, ent, HTTP_CONFLICT, b"", None, out)
                return
            try:
                with open(job["spool"], "rb") as f:
                    data = f.read()
                proc = host_linux.print_start(data, None, job["kind"] == "raw")
            except (OSError, host_linux.ServiceUnavailable) as e:
                job["state"], job["error"] = "error", str(e)
                self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
                return
            job["state"] = "queued"
            ent["print_job"] = job_id
            def finish(proc):
                if proc.poll():
                    job["state"], job["error"] = "error", "lp failed"
                    raise self._subproc_failed(proc, "lp", proc.poll())
                job["state"], job["pages"] = "done", self._count_pages(data)
                return 200, b"pages %d" % job["pages"]
            self._start_async(rid, ent, proc, finish)
            return
        status, body = self._print_output(job)           # open / error を出力
        self._answer(rid, ent, status, body, None, out)

    def _lookup_job(self, parts, idx):
        job_id = self._parse_job_id(parts, idx)
        return self.jobs.get(job_id) if job_id is not None else None

    @staticmethod
    def _parse_job_id(parts, idx):
        if len(parts) > idx and DECL_RE.match(parts[idx]):
            return int(parts[idx])
        return None

    def _print_output(self, job):
        """スプールを確定して出力する。成功 (200 pages n) / 失敗 (500 error)。"""
        try:
            with open(job["spool"], "rb") as f:
                data = f.read()
        except OSError as e:
            job["state"] = "error"
            job["error"] = str(e)
            return (HTTP_ISE, self._err_body(e))
        pages = self._count_pages(data)
        try:
            if self.printer:
                self._print_win32(data)                  # 既定プリンタ (任意依存)
            elif self.print_dir:
                dest = os.path.join(self.print_dir, os.path.basename(job["spool"]))
                shutil.move(job["spool"], dest)          # EXDEV 耐性 (nb3)
                job["spool"] = dest
            # --to-file 既定 (--print-dir 無し) はスプールに残すだけ
        except (OSError, ImportError, UnicodeDecodeError) as e:
            job["state"] = "error"
            job["error"] = str(e)
            return (HTTP_ISE, self._err_body(e))
        job["state"] = "done"
        job["pages"] = pages
        return (200, b"pages %d" % pages)

    def _count_pages(self, data):
        # ページ数 = \f の数 + 1、無ければ ceil(行数 / lines_per_page)、空は 0。
        if not data:
            return 0
        ff = data.count(FORMFEED)
        if ff:
            return ff + 1
        lines = data.count(b"\n")
        if not data.endswith(b"\n"):
            lines += 1
        return max(1, (lines + self.lines_per_page - 1) // self.lines_per_page)

    def _print_win32(self, data):
        # RAW はプリンタ固有のデータ用。text は Unicode でドライバに描かせる。
        from itertools import islice
        import pywintypes
        import win32con
        import win32gui
        import win32print
        import win32ui

        if not data:
            return
        text = data.decode("utf-8-sig").replace("\r\n", "\n").replace("\r", "\n")
        dc = win32ui.CreateDC()
        created = False
        try:
            dc.CreatePrinterDC(win32print.GetDefaultPrinter())
            created = True
            width = dc.GetDeviceCaps(win32con.HORZRES)
            height = dc.GetDeviceCaps(win32con.VERTRES)
            rows = max(1, self.lines_per_page)
            pitch = max(1, height // rows)
            font = win32ui.CreateFont({"name": "MS Gothic", "height": -pitch,
                                       "charset": win32con.SHIFTJIS_CHARSET})
            dc.SelectObject(font)
            flags = win32con.DT_NOPREFIX | win32con.DT_SINGLELINE

            def wrap(section):
                for line in section.removesuffix("\n").split("\n"):
                    line = line.expandtabs()
                    start = 0
                    while start < len(line):
                        # 長い行も 1 行分ずつ測り、入る最長の接頭辞を探す。
                        low, high = start, start + 1
                        while high < len(line) and dc.GetTextExtent(line[start:high])[0] <= width:
                            low = high
                            high += high - start
                        high = min(high, len(line))
                        while low < high:
                            mid = (low + high + 1) // 2
                            if dc.GetTextExtent(line[start:mid])[0] <= width:
                                low = mid
                            else:
                                high = mid - 1
                        end = max(start + 1, low)
                        yield line[start:end]
                        start = end
                    if not line:
                        yield ""

            dc.StartDoc("os32")
            try:
                for section in text.split("\f"):
                    lines = wrap(section)
                    while page := list(islice(lines, rows)):
                        dc.StartPage()
                        for i, line in enumerate(page):
                            if line:
                                rect = (0, i * pitch, width, (i + 1) * pitch)
                                win32gui.DrawText(dc.GetSafeHdc(), line, -1, rect, flags)
                        dc.EndPage()
                dc.EndDoc()
            except Exception:
                dc.AbortDoc()
                raise
        except (pywintypes.error, win32ui.error) as exc:
            raise OSError(str(exc)) from exc
        finally:
            if created:
                dc.DeleteDC()

    # ----------------------------------------------------- N2: CLIP
    def _service_clip(self, rid, ent, parts, out):
        """CLIP GET (PUT は _serve で本文を待つ)。"""
        sub = parts[1].upper() if len(parts) > 1 else ""
        if sub == "GET":
            self._clip_get(rid, ent, out)
        else:
            self._answer(rid, ent, HTTP_BAD, b"", None, out)

    def _resolve_auto_clip(self):
        try:
            import win32clipboard                         # noqa: F401
            return "win32"
        except ImportError:
            pass
        if shutil.which("clip.exe") or shutil.which("powershell.exe"):
            return "wsl"
        return "auto" if sys.platform == "linux" else "none"

    @staticmethod
    def _clip_trim_get(data):
        # CRLF→LF、64KB 超は UTF-8 境界で切る (CLAUDE.md §4-27)。
        data = data.replace(b"\r\n", b"\n")
        if len(data) > CLIP_GET_MAX:
            cut = CLIP_GET_MAX
            while cut > 0 and (data[cut] & 0xC0) == 0x80:
                cut -= 1                                  # 継続バイトの上へ戻す
            data = data[:cut]
        return data

    def _clip_get(self, rid, ent, out):
        b = self.clip
        if b == "none":
            self._answer(rid, ent, HTTP_UNAVAIL,
                         self._err_body("no clipboard backend"), None, out)
            return
        if b.startswith("file:"):
            try:
                with open(b[len("file:"):], "rb") as f:
                    data = f.read()
            except OSError:
                data = b""                               # 空クリップ相当
            self._answer(rid, ent, 200, self._clip_trim_get(data), None, out)
            return
        if b == "win32":
            try:
                data = self._clip_get_win32()
            except SUBPROC_ERRORS + (ImportError,) as e:
                self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
                return
            self._answer(rid, ent, 200, self._clip_trim_get(data), None, out)
            return
        if b in ("auto", "wayland", "xclip"):
            try:
                proc = host_linux.clip_start("get", b"", b)
            except host_linux.ServiceUnavailable as e:
                self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
                return
            self._start_async(rid, ent, proc, self._finish_linux_clip_get)
            return
        # wsl: powershell が base64(UTF-8) を吐く → 非同期に受けてデコード (B-1)
        cmd = ["powershell.exe", "-NoProfile", "-Command",
               "[Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes("
               "[string](Get-Clipboard -Raw)))"]
        try:
            proc = spawn(cmd)
        except SUBPROC_ERRORS as e:
            self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
            return
        self._start_async(rid, ent, proc, self._finish_clip_get)

    def _finish_linux_clip_get(self, proc):
        self._finish_clip_put(proc)
        return 200, self._clip_trim_get(proc.output())

    def _finish_clip_get(self, proc):
        rc = proc.poll()
        if rc:                                           # powershell が失敗 → 503
            raise self._subproc_failed(proc, "powershell.exe", rc)
        raw = base64.b64decode(proc.output().strip(), validate=True)
        return (200, self._clip_trim_get(raw))

    def _clip_get_win32(self):
        import win32clipboard
        win32clipboard.OpenClipboard()
        try:
            text = win32clipboard.GetClipboardData(win32clipboard.CF_UNICODETEXT)
        finally:
            win32clipboard.CloseClipboard()
        return (text or "").encode("utf-8")

    def _clip_put_finish(self, rid, ent, out):
        # PUT: CRLF→LF に正規化してから LF→CRLF。
        norm = ent["got"].replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        b = self.clip
        if b == "none":
            self._answer(rid, ent, HTTP_UNAVAIL,
                         self._err_body("no clipboard backend"), None, out)
            return
        if b.startswith("file:"):
            try:
                with open(b[len("file:"):], "wb") as f:
                    f.write(norm)
            except OSError as e:
                self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
                return
            self._answer(rid, ent, 200, b"", None, out)
            return
        if b == "win32":
            try:
                self._clip_put_win32(norm)
            except SUBPROC_ERRORS + (ImportError,) as e:
                self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
                return
            self._answer(rid, ent, 200, b"", None, out)
            return
        if b in ("auto", "wayland", "xclip"):
            try:
                proc = host_linux.clip_start("put", ent["got"].replace(b"\r\n", b"\n"), b)
            except host_linux.ServiceUnavailable as e:
                self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
                return
            self._start_async(rid, ent, proc, self._finish_clip_put)
            return
        # wsl: clip.exe に UTF-16LE + BOM を stdin (非同期)
        try:
            payload16 = UTF16_BOM + norm.decode("utf-8").encode("utf-16-le")
            proc = spawn(["clip.exe"], stdin_bytes=payload16)
        except SUBPROC_ERRORS as e:
            self._answer(rid, ent, HTTP_UNAVAIL, self._err_body(e), None, out)
            return
        self._start_async(rid, ent, proc, self._finish_clip_put)

    def _finish_clip_put(self, proc):
        rc = proc.poll()
        if rc:                                           # clip.exe は 0 で成功
            raise self._subproc_failed(proc, "clip.exe", rc)
        return (200, b"")

    def _clip_put_win32(self, norm):
        import win32clipboard
        text = norm.decode("utf-8")
        win32clipboard.OpenClipboard()
        try:
            win32clipboard.EmptyClipboard()
            win32clipboard.SetClipboardData(win32clipboard.CF_UNICODETEXT, text)
        finally:
            win32clipboard.CloseClipboard()


# --------------------------------------------------------------- 常駐ループ
def open_nic(args):
    """--iface の口。AF_PACKET は lan_bridge.py の NicPort をそのまま使う。"""
    import lan_bridge
    try:
        return lan_bridge.NicPort(args.iface, LINK_ETHERTYPE)
    except lan_bridge.BridgeError as exc:   # 権限が無い・IF が無い: serve が 1 秒おきに開き直す
        raise OSError(str(exc)) from exc


def open_stream(args):
    if args.iface:
        port = open_nic(args)
        print("nic %s mac %s" % (port.iface, mac_str(port.mac)), flush=True)
        if port.mac != parse_mac(args.mac):
            # Agent は --mac を送信元に名乗り、OS32 はその MAC 宛に返す。違うと NIC が落とす
            print("WARNING: --mac (%s) が NIC %s の MAC (%s) と違う。OS32 からの返信が "
                  "NIC に落とされて片道になる。--mac %s で揃えること。"
                  % (args.mac, port.iface, mac_str(port.mac), mac_str(port.mac)), flush=True)
        return NicStream(port)
    if args.unix:
        if os.path.exists(args.unix):
            os.unlink(args.unix)
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(args.unix)
        srv.listen(1)
        print("listening on unix:%s" % args.unix, flush=True)
        conn, _ = srv.accept()
        srv.close()
        return FrameStream(conn)
    if args.connect:
        host, port = args.connect.rsplit(":", 1)
        s = socket.create_connection((host, int(port)))
        print("connected to %s" % args.connect, flush=True)
        return FrameStream(s)
    host, port = args.listen.rsplit(":", 1)
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((host, int(port)))
    srv.listen(1)
    print("listening on %s" % args.listen, flush=True)
    conn, peer = srv.accept()
    print("peer attached from %s:%d" % peer, flush=True)
    return FrameStream(conn)


def wait_for_stream(args, operator_socket, check=None):
    """Keep the operator responsive while the frame transport opens."""
    result = queue.Queue(maxsize=1)

    def connect():
        try:
            result.put((open_stream(args), None))
        except Exception as exc:
            result.put((None, exc))

    threading.Thread(target=connect, daemon=True).start()
    while True:
        try:
            stream, error = result.get_nowait()
        except queue.Empty:
            service_operator(operator_socket, TICK_INTERVAL, check)
            continue
        if error is not None:
            raise error
        if stream.sock.family in (socket.AF_INET, socket.AF_INET6):
            stream.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        return stream


def service_operator(operator_socket, timeout, check=None):
    if check:
        check()
    ready, _, _ = select.select(operator_socket.fileno_list(), [], [], timeout)
    for fd in ready:
        operator_socket.on_readable(fd)
    operator_socket.poll(time.monotonic())


def retry_wait(operator_socket, check=None):
    deadline = time.monotonic() + 1.0
    while time.monotonic() < deadline:
        service_operator(operator_socket, max(0, min(TICK_INTERVAL, deadline - time.monotonic())), check)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--midi-fd", type=int, help=argparse.SUPPRESS)
    ap.add_argument("--config", metavar="FILE")
    ap.add_argument("--operator-port", type=int, metavar="PORT",
                    help="操作口の localhost ポート (0 は空きポート)")
    ap.add_argument("--listen", default="127.0.0.1:8026", metavar="HOST:PORT")
    ap.add_argument("--connect", metavar="HOST:PORT")
    ap.add_argument("--unix", metavar="PATH", help="UNIX ソケットで待ち受ける (ホスト TDD 用)")
    ap.add_argument("--iface", metavar="NAME",
                    help="物理 NIC を直に持つ (AF_PACKET、root か CAP_NET_RAW が要る)。--mac は NIC の MAC")
    ap.add_argument("--state-dir", metavar="DIR", help="sess.txt (永続採番) を置く場所")
    ap.add_argument("--agent-gen", type=int, metavar="N", help="Agent 世代を固定する (試験用)")
    ap.add_argument("--mac", default="02:00:5e:00:00:01")
    ap.add_argument("--pcap", metavar="FILE")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--offline", action="store_true", help="実 HTTP を出さない (常に 502)")
    ap.add_argument("--iso", metavar="FILE", help="仮想 CD の install イメージ (--file-root または設定の root が必要)")
    ap.add_argument("--allow-write", action="append", default=[], metavar="PATH")
    ap.add_argument("--file-root", "--root", metavar="DIR", help="GET /file/ と SFS の公開ルート")
    ap.add_argument("--once", action="store_true", help="exit after the peer disconnects")
    # ---- N2: PRINT / CLIP ----
    ap.add_argument("--spool-dir", metavar="DIR",
                    help="印刷スプールの置き場 (既定 <state-dir>/spool)")
    ap.add_argument("--print-dir", metavar="DIR",
                    help="to-file 印刷の出力先 (指定でスプールを一意名で移す)")
    ap.add_argument("--printer", action="store_true",
                    help="CLOSE で既定プリンタへ送る (Linux: lp、Windows: pywin32 GDI)")
    ap.add_argument("--lines-per-page", type=int, default=DEFAULT_LINES_PER_PAGE,
                    metavar="N", help="\\f が無いときのページ換算行数 (既定 60)")
    ap.add_argument("--clip", default="auto",
                    metavar="{auto,win32,wsl,wayland,xclip,file:<path>,none}",
                    help="クリップボード backend (既定 auto)")
    args = ap.parse_args()
    config = None
    operator_addr = None
    if args.config:
        from host_agent_config import load_config, config_summary
        try:
            config = load_config(args.config)
            args.listen = config["frame-endpoint"]
            args.file_root = args.file_root or config["root"]
            args.iso = args.iso or config.get("iso")
            host, port = config["operator-endpoint"].rsplit(":", 1)
            operator_addr = (host, int(port))
        except (OSError, ValueError) as exc:
            ap.error(str(exc))
    if args.iso and not args.file_root:
        ap.error("--iso requires --file-root or a configured root")
    if args.operator_port is not None:
        if not 0 <= args.operator_port <= 65535:
            ap.error("--operator-port must be between 0 and 65535")
        operator_addr = ("127.0.0.1", args.operator_port)
    if not valid_clip_arg(args.clip):
        ap.error("--clip は {auto,win32,wsl,wayland,xclip,none} か file:<path> "
                 "(不正: %r)" % args.clip)

    if args.state_dir:
        os.makedirs(args.state_dir, exist_ok=True)
    agent = HostAgent(parse_mac(args.mac), state_dir=args.state_dir,
                      agent_gen=args.agent_gen, quiet=args.quiet,
                      allow_net=not args.offline, file_root=args.file_root, iso=args.iso,
                      spool_dir=args.spool_dir, print_dir=args.print_dir,
                      clip=args.clip, printer=args.printer,
                      lines_per_page=args.lines_per_page,
                      peer=parse_mac(config["peer"]) if config else None,
                      allow_write=tuple(args.allow_write) or (("/",) if config and config["allow-write"] else ()))
    try:
        commit = subprocess.check_output(["git", "-c", "safe.directory=*", "rev-parse", "HEAD"],  # /opt/os32 は利用者の持ち物、サービスは別ユーザー
                                         cwd=os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                                         text=True, stderr=subprocess.DEVNULL).strip()
    except (OSError, subprocess.CalledProcessError):
        commit = ""
    def info():
        summary = config_summary(config) if config else dict(iface=None, peer=None)
        summary.update(root=agent.file_root, allow_write=bool(agent.allow_write))
        return dict(commit=commit, config=summary,
                    peer=mac_str(agent.peer) if agent.established else None)
    agent.operator_socket = OperatorSocket(operator_addr, agent.operator, info)

    def stop(signum, frame):
        agent.stopping = True

    if args.midi_fd is not None:
        agent.midi.control = host_midi.Control(socket.socket(fileno=args.midi_fd))
        signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    try:
        return serve(args, agent)
    except InterruptedError:
        return 0
    finally:
        try:
            agent.close_files()
            agent.midi.close()
        finally:
            agent.operator_socket.close()


def serve(args, agent):
    pcap = Pcap(args.pcap) if args.pcap else None
    print("host_agent v2 mac %s agent-gen %d (wire v2, 3-way HELLO, rid ledger)"
          % (args.mac, agent.agent_gen), flush=True)
    iface = getattr(args, "iface", None)

    while True:
        try:
            stream = wait_for_stream(args, agent.operator_socket, agent.check)
            stream.midi_enabled = agent.midi.control is not None
        except InterruptedError:
            raise
        except OSError as e:
            print("connect failed: %s" % e, flush=True)
            if args.connect or iface:
                retry_wait(agent.operator_socket, agent.check)
                continue
            return 1
        try:
            while True:
                # select で待つことで子プロセス (CLIP wsl) の完了 / 期限を巡回で
                # 拾える (往復 3 B-1)。読めるものが無ければ tick だけ回す。
                try:
                    inputs = [stream.sock] + agent.operator_socket.fileno_list()
                    ready, _, _ = select.select(inputs, [], [], agent.bulk_timeout())
                except OSError as e:
                    raise ConnectionError(str(e))
                for fd in ready:
                    if fd == stream.sock:
                        for frame in stream.recv_frames():
                            agent.handle(frame, stream, pcap)
                    else:
                        agent.operator_socket.on_readable(fd)
                agent.tick(stream)
                agent.operator_socket.poll(time.monotonic())
        except ConnectionError as e:
            agent._retire_bulk()
            agent.midi.close()
            if agent.midi.control:
                agent.cand = None
                for entry in agent.ledger.values():
                    entry.pop("delivering", None)
            agent.operator.session_reset()
            agent.established = False
            agent.notifier.reset()
            stream.sock.close()
            print("disconnected: %s (%s)" % (e, agent.counts), flush=True)
            if args.once:
                return 0
            if args.connect or args.unix or iface:
                if args.unix:
                    continue
                retry_wait(agent.operator_socket, agent.check)


if __name__ == "__main__":
    sys.exit(main())
