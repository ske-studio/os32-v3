"""Exercise the service with a Link peer, private synth child and operator."""
import ctypes
import json
import os
from pathlib import Path
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT)]
import host_agent as h
import host_agent_service as service
from tests.sound.host_agent_midi import fixture, request
from tests.support.media import main

clock = time.monotonic
HERE = str(Path(__file__).resolve())
PEER = '02:00:5e:00:00:02'


def wait_for(fn, seconds=2):
    end = clock() + seconds
    while clock() < end:
        value = fn()
        if value:
            return value
        time.sleep(.005)
    raise AssertionError(f'wait deadline {fn}')


def child():
    def close_output(*args):
        os.close(1)
        time.sleep(60)
    signal.signal(signal.SIGUSR1, close_output)
    for line in sys.stdin:
        print(line, end='')
        if line.startswith('echo '):
            print(line[5:], end='')
        print('> ', end='', flush=True)


def fake_start(self, env):
    import host_midi_synth as m
    assert ctypes.CDLL(None).prctl(36, 1, 0, 0, 0) == 0
    self.lost.clear()
    self.generation += 1
    self.watch = subprocess.Popen(['sleep', '90'], stdout=subprocess.PIPE, start_new_session=True)
    self.process = subprocess.Popen([sys.executable, '-B', HERE, 'child'],
                                    stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE, start_new_session=True)
    self.shell = m.Shell(self.process)
    self.shell.batch(['reset'], 2)
    return 200


def launch(directory, real, pair):
    import host_midi_synth as m
    d = Path(directory)
    path = str(d / 'config')
    config = service.load_config(path)
    original = service.MidiService.start_agent
    if not real:
        m.Supervisor.start = fake_start
    def start(self):
        original(self)
        (d / 'agent').write_text(str(self.agent.pid))
    service.MidiService.start_agent = start
    original_complete = service.MidiService.complete
    def complete(self, now):
        ready = self.ready
        original_complete(self, now)
        if not ready and self.ready:
            (d / 'watch').write_text(str(self.synth.watch.pid))
            (d / 'synth').write_text(str(self.synth.process.pid))
    service.MidiService.complete = complete
    service.commands = lambda c, p: [[sys.executable, '-B', HERE, 'agent', directory,
                                      str(pair), '--config', p]]
    if (d / 'restart').exists():
        commands = service.commands(config, path) + [['true']]
        service.commands = lambda c, p: commands
        popen = subprocess.Popen
        def launch_child(cmd, *args, **kwargs):
            if cmd == ['true']:
                if (d / 'started').exists():
                    (d / 'blocked').touch()
                    wait_for(lambda: (d / 'resume').exists(), 20)
                (d / 'started').touch()
            return popen(cmd, *args, **kwargs)
        subprocess.Popen = launch_child
    service.run(config, path, directory)


def agent(directory, pair):
    d = Path(directory)
    sys.argv = sys.argv[3:]
    if pair:
        class Operator:
            def __init__(self, *args):
                pass
            def fileno_list(self):
                return []
            def poll(self, *args):
                pass
            def close(self):
                pass
        h.OperatorSocket = Operator
        h.open_stream = lambda args: h.FrameStream(socket.socket(fileno=os.dup(0)))
    original = h.FrameStream.send
    def send(self, frame):
        if (d / 'kill').exists() and frame[14] == h.OP_RESPONSE:
            os.kill(os.getpid(), signal.SIGKILL)
        if (d / 'partial').exists() and frame[14] == h.OP_RESPONSE:
            if (d / 'attempted').exists():
                (d / 'resent').touch()
            (d / 'attempted').touch()
            self.sock.sendall(b'\x00\x00')
            raise ConnectionError('partial frame')
        if (d / 'small').exists():
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 4096)
        original(self, frame)
    h.FrameStream.send = send
    def stall(*args):
        (d / 'stalled').touch()
        time.sleep(60)
    h.HostAgent._service_sfs = stall
    def async_child(self, *args):
        child = h.spawn(['sleep', '60'])
        (d / 'async').write_text(str(child.p.pid))
        stall()
    h.HostAgent._service_get_http = async_child
    log = h.HostAgent.log
    def logging(self, *args):
        if (d / 'log').exists() and not (d / 'stalled').exists():
            stall()
        log(self, *args)
    h.HostAgent.log = logging
    h.main()


def read(sock, n):
    buf = b''
    while len(buf) < n:
        part = sock.recv(n-len(buf))
        if not part:
            raise ConnectionError('closed')
        buf += part
    return buf


def record(sock):
    return read(sock, struct.unpack('!I', read(sock, 4))[0])


def connect(port):
    try:
        return socket.create_connection(('127.0.0.1', port), timeout=2)
    except ConnectionRefusedError:
        return None


def operator(port):
    with wait_for(lambda: connect(port)) as sock:
        h.FrameStream(sock).send(b'{"op":"probe"}')
        sock.settimeout(2)
        assert json.loads(record(sock))['ok'], 'operator probe'


class Peer:
    def __init__(self, sock):
        self.sock = sock
        self.sess = self.rid = 0
        self.send(h.OP_HELLO, seq=42)
        syn = self.recv(h.OP_HELLO)
        _, _, _, _, nonce, _, _, self.sess = h.hdr_unpack(syn[14:])
        self.send(h.OP_HELLO, flags=h.HS_CONFIRM, seq=42, ack=nonce)
        self.recv(h.OP_HELLO)
        self.send(h.OP_WINDOW, data=b'\x04\0')
        self.recv(11)
        self.t = clock()
        self.send(h.OP_ACK, ack=1)

    def send(self, op, rid=0, flags=0, seq=0, ack=0, data=b''):
        header = h.hdr_pack(op, flags, 1, seq, ack, len(data), rid, self.sess)
        frame = h.parse_mac('02:00:5e:00:00:01') + h.parse_mac(PEER) + b'\x88\xb5'
        h.FrameStream(self.sock).send((frame + header + data).ljust(60, b'\0'))
        self.sock.settimeout(3)

    def recv(self, op):
        while True:
            frame = record(self.sock)
            if frame[14] == op:
                return frame

    def release(self):
        self.send(h.OP_RELEASE, self.rid)
        self.recv(h.OP_ACK)

    def call(self, line, want=200, keep=False):
        self.rid += 1
        self.send(h.OP_REQUEST, self.rid, data=('os32.midi '+line).encode())
        frame = self.recv(h.OP_RESPONSE)
        status, length = struct.unpack_from('<HI', frame, 34)
        assert status == want, (line, status)
        if length and not keep:
            self.send(h.OP_WINDOW, self.rid, data=b'\x10\0')
            assert self.recv(h.OP_DATA)[34:38] == struct.pack('<I', self.rid)
            self.recv(h.OP_EOF)
        if not keep:
            self.release()

    def play(self):
        self.call('PROBE')
        self.token = '%08x' % self.rid
        self.call('OPEN '+self.token, keep=True)
        self.open = self.rid
        self.call('SEND '+self.token+' 903c64')


def pid(d, name):
    file = d / name
    return int(file.read_text() or 0) if file.exists() else 0


def gone(group):
    try:
        os.killpg(group, 0)
        return False
    except ProcessLookupError:
        return True


def run_case(case, real=False, pair=False):
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        frame, op = 8026, 8027
        parent = child_sock = None
        if pair:
            parent, child_sock = socket.socketpair()
        else:
            with socket.socket() as a, socket.socket() as b:
                a.bind(('127.0.0.1', 0))
                b.bind(('127.0.0.1', 0))
                frame, op = a.getsockname()[1], b.getsockname()[1]
        config = dict(iface='test', root=tmp, peer=PEER, backend='np21w', midi=True)
        config.update({'state-dir': tmp, 'frame-endpoint': f'127.0.0.1:{frame}',
                       'operator-endpoint': f'127.0.0.1:{op}'})
        (d / 'config').write_text(json.dumps(config))
        if case == 'restart':
            (d / 'restart').touch()
        with (d / 'logfile').open('wb') as output:
            proc = subprocess.Popen([sys.executable, '-B', HERE, 'launch', tmp,
                                     str(int(real)), str(int(pair))], stdin=child_sock,
                                    stdout=output, stderr=output, start_new_session=True)

        # A second TERM can hit after run() restores the default handler.
        stop_sent = False
        def stop_service(group=False):
            nonlocal stop_sent
            if stop_sent or proc.poll() is not None:
                return
            if group:
                os.killpg(proc.pid, signal.SIGINT)
            else:
                proc.terminate()
            stop_sent = True

        try:
            synth = wait_for(lambda: pid(d, 'synth'), 7)
            agent_pid = pid(d, 'agent')
            watch = pid(d, 'watch')
            if not pair:
                operator(op)
                parent = wait_for(lambda: connect(frame))
            peer = Peer(parent)
            if not pair:
                operator(op)
            if case in ('close-pulse', 'close-death'):
                peer.play()
                line = 'CLOSE '+peer.token
                peer.call(line, keep=True)
                peer.send(h.OP_RELEASE, peer.open)
                peer.recv(h.OP_ACK)
                close_rid = peer.rid
                peer.send(h.OP_REQUEST, close_rid+1, data=b'PING')
                assert peer.recv(h.OP_RESPONSE)[34:40] == struct.pack('<HI', 200, 0)
                os.kill(watch if case == 'close-pulse' else synth, signal.SIGKILL)
                wait_for(lambda: gone(synth))
                for restarted in (False, True):
                    if restarted:
                        wait_for(lambda: pid(d, 'synth') not in (0, synth), 8)
                    for rid, data in ((close_rid, ('os32.midi '+line).encode()), (close_rid+1, b'PING')):
                        peer.send(h.OP_REQUEST, rid, data=data)
                        assert peer.recv(h.OP_RESPONSE)[34:40] == struct.pack('<HI', 200, 0)
                        peer.send(h.OP_STATUS, rid)
                        assert peer.recv(h.OP_RESPONSE)[34:40] == struct.pack('<HI', 200, 0)
                return
            if case in ('pulse', 'death', 'stdout'):
                peer.call('PROBE', keep=True)
                peer.send(h.OP_WINDOW, 1, data=struct.pack('<H', 16))
                peer.recv(h.OP_DATA)
                peer.recv(h.OP_EOF)
                peer.send(h.OP_ACK, 1, ack=1)
                peer.send(h.OP_STATUS, 1)
                assert struct.unpack_from('<HI', peer.recv(h.OP_RESPONSE), 34) == (200, 4)
                peer.send(h.OP_REQUEST, 2, data=b'LIST')
                listing = peer.recv(h.OP_RESPONSE)[34:40]
                assert struct.unpack_from('<H', listing)[0] == 200
                os.kill(watch if case == 'pulse' else synth,
                        signal.SIGUSR1 if case == 'stdout' else signal.SIGKILL)
                wait_for(lambda: gone(synth))
                for restarted in (False, True):
                    if restarted:
                        wait_for(lambda: pid(d, 'synth') not in (0, synth), 8)
                    for rid, data, expected in ((1, b'os32.midi PROBE', struct.pack('<HI', 503, 0)),
                                                (2, b'LIST', listing)):
                        for op_code in (h.OP_REQUEST, h.OP_STATUS):
                            peer.send(op_code, rid, data=data if op_code == h.OP_REQUEST else b'')
                            assert peer.recv(h.OP_RESPONSE)[34:40] == expected, 'fault replay'
                return
            if case == 'delivery':
                peer.call('PROBE', keep=True)
                os.kill(synth, signal.SIGKILL)
                try:
                    assert not parent.recv(1), 'delivery continued'
                except TimeoutError:
                    raise AssertionError('delivery continued') from None
                return
            peer.play()
            print('opened', case, 'ack', peer.t, 'open', clock(), agent_pid, synth)
            token = peer.token
            if case == 'normal':
                peer.call('SEND '+token+' c0'+'00'*511)
                peer.call('RESET '+token)
                peer.call('CLOSE '+token)
                peer.rid, last = peer.open, peer.rid
                peer.release()
                peer.rid = last
                peer.play()
                assert pid(d, 'agent') == agent_pid
            elif case == 'loss':
                os.kill(synth, signal.SIGKILL)
                wait_for(lambda: gone(synth))
                peer.call('RESET '+token, 410)
                wait_for(lambda: pid(d, 'synth') not in (0, synth), 8)
                assert pid(d, 'agent') == agent_pid
                peer.send(h.OP_RELEASE, peer.open)
                peer.recv(h.OP_ACK)
                peer.play()
            elif case == 'disconnect':
                parent.close()
                wait_for(lambda: b'mute confirmed' in (d / 'logfile').read_bytes())
                if not pair:
                    operator(op)
                    parent = wait_for(lambda: connect(frame))
                    Peer(parent).play()
            elif case.startswith('partial'):
                (d / 'partial').touch()
                try:
                    if case == 'partial-GET':
                        peer.send(h.OP_REQUEST, peer.rid+1, data=b'GET /file/config')
                        peer.recv(h.OP_RESPONSE)
                    else:
                        peer.call(case.split('-')[1]+' '+token)
                except ConnectionError:
                    pass
                else:
                    raise AssertionError('partial frame accepted')
                wait_for(lambda: b'mute confirmed' in (d / 'logfile').read_bytes())
                assert not (d / 'resent').exists(), 'partial retry'
                if not pair:
                    (d / 'partial').unlink()
                    parent.close()
                    parent = wait_for(lambda: connect(frame))
                    Peer(parent).play()
            elif case.startswith('hang'):
                os.kill(synth, signal.SIGSTOP)
                peer.call(case.split('-')[1]+' '+token, 500)
                assert gone(synth), 'shell still alive'
                peer.call('RESET '+token, 410)
                wait_for(lambda: pid(d, 'synth') not in (0, synth), 8)
                assert pid(d, 'agent') == agent_pid
                peer.send(h.OP_RELEASE, peer.open)
                peer.recv(h.OP_ACK)
                peer.play()
            elif case == 'mid-batch':
                os.kill(synth, signal.SIGSTOP)
                peer.send(h.OP_REQUEST, peer.rid+1, data=('os32.midi SEND '+token+' c0'+'00'*511).encode())
                peer.recv(h.OP_ACK)
                time.sleep(.035)
                stop_service()
                wait_for(lambda: gone(synth))
            elif case == 'async':
                peer.send(h.OP_REQUEST, peer.rid+1, data=b'GET http://localhost/')
                other = wait_for(lambda: pid(d, 'async'))
                os.kill(agent_pid, signal.SIGKILL)
                wait_for(lambda: gone(agent_pid) and gone(synth))
                assert not Path('/proc', str(other)).exists()
            elif case.startswith('kill'):
                (d / 'kill').touch()
                peer.send(h.OP_REQUEST, peer.rid+1, data=('os32.midi '+case.split('-')[1]+' '+token).encode())
                wait_for(lambda: gone(agent_pid) and gone(synth))
            elif case.startswith(('sfs', 'log', 'restart')):
                if case.startswith('log'):
                    (d / 'log').touch()
                    peer.call('SEND '+token+' 904064', keep=True)
                else:
                    peer.send(h.OP_REQUEST, peer.rid+1, data=b'SFS CALL 1')
                    peer.send(h.OP_WDATA, peer.rid+1, seq=1, data=b'x')
                wait_for(lambda: (d / 'stalled').exists())
                if case == 'restart':
                    wait_for(lambda: (d / 'blocked').exists(), 4)
                if 'eof' in case:
                    parent.close()
                if 'stop' in case:
                    stop_service()
                    wait_for(lambda: gone(agent_pid) and gone(synth))
                else:
                    wait_for(lambda: gone(agent_pid) and gone(synth) and
                             not Path('/proc', str(watch)).exists(), peer.t+11-clock())
                    log_path = d / 'logfile'
                    wait_for(lambda: b'forced KILL' in log_path.read_bytes())
                    for label, limit in ((b'MIDI expired', 10.050), (b'forced TERM', 10.400),
                                         (b'forced KILL', 10.650)):
                        line = next(x for x in log_path.read_bytes().splitlines() if label in x)
                        elapsed = int(line.split()[0]) / 1e9 - peer.t
                        print(label, elapsed)
                        assert 10 <= elapsed <= limit, 'watchdog stage'
                    (d / 'resume').touch()
                    print('reaped after ACK', clock()-peer.t)
                    if not pair:
                        wait_for(lambda: pid(d, 'synth') not in (0, synth), 8)
                        parent.close()
                        parent = wait_for(lambda: connect(frame))
                        Peer(parent).play()
                        print('reopened', case, clock(), pid(d, 'agent'), pid(d, 'synth'))
            elif case in ('interrupt', 'term', 'backpressure'):
                if case == 'backpressure':
                    (d / 'small').touch()
                    parent.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
                parent.settimeout(.1)
                try:
                    for i in range(20000 if case == 'backpressure' else 32):
                        peer.send(h.OP_STATUS, peer.open)
                except OSError:
                    pass
                if case == 'backpressure':
                    wait_for(lambda: b'mute confirmed' in (d / 'logfile').read_bytes())
                else:
                    stop_service(group=case == 'interrupt')
                    wait_for(lambda: gone(synth))
        finally:
            (d / 'resume').touch()
            stop_service()
            try:
                rc = proc.wait(5)
                assert rc == 0, f'service exit {rc}'
            finally:
                if parent:
                    parent.close()
                if child_sock:
                    child_sock.close()
                log = (d / 'logfile').read_bytes()
                print(case, clock(), log if real else log[-600:], flush=True)
            if 'synth' in locals():
                assert gone(synth) and gone(agent_pid), 'unreaped group'
                if case in ('normal', 'interrupt'):
                    assert b'mute confirmed' in log, 'missing mute'
                if case == 'interrupt':
                    assert log.index(b'mute confirmed') < log.index(b'SIGTERM sent')


def pipe_faults():
    import host_midi_synth as m
    with subprocess.Popen([sys.executable, '-B', HERE, 'child'], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
        try:
            shell = m.Shell(proc)
            shell.batch(['reset'], 2)
            a = fixture()
            a.notifier.window, a.notifier.confirmed = 4, 0
            a.midi.control.call = lambda op, *args: shell.valid
            assert request(a, 1, 'PROBE') == (200, 4)
            a._on_window(1, 0, 50, h.ListSink())
            a._on_window(1, 1, 50, h.ListSink())
            os.kill(proc.pid, signal.SIGUSR1)
            wait_for(lambda: not shell.valid)
            assert proc.poll() is None, 'stdout closed with live shell'
            assert request(a, 1) == request(a, 1, 'PROBE') == (503, 0), 'probe preflight'
            assert request(a, 2, 'PROBE') == (503, 0)
            with patch.object(m, 'log', return_value=False), \
                    patch.object(m.select, 'select', return_value=([shell.stderr], [], [])), \
                    patch.object(m.os, 'read', return_value=b'x'*8192):
                for error, deadline, cancel in ((TimeoutError, clock()-1, None),
                                                (InterruptedError, clock()+1, lambda: True),
                                                (ValueError, clock()+1, None)):
                    try:
                        shell.drain_pending(deadline, cancel)
                    except error:
                        pass
                    else:
                        raise AssertionError('diagnostic drain')
                assert shell.discarded == 8192 and shell.budget == m.LIMIT-8192
        finally:
            proc.kill()


def legacy():
    import serialfs_host as sfs
    with tempfile.TemporaryDirectory() as tmp:
        a = fixture()
        a.midi.control = None
        a.file_root = tmp
        path = Path(tmp) / 'clip'
        path.write_bytes(b'abc')
        a.clip = 'file:' + str(path)
        out = h.ListSink()
        hello = sfs.encode(sfs.T_HELLO, 0, 0, struct.pack('<HHI', 1, sfs.MAX_PAYLOAD, 7))
        for rid, (line, body, expected) in enumerate((
                (b'GET /file/clip', None, b'abc'), (b'CLIP GET', None, b'abc'),
                (b'LOG '+b'0'*32+b' 1 0 0 0 1', b'x', b''),
                (b'SFS CALL %d' % len(hello), hello, None)), 1):
            a._on_request(rid, 0, line, out)
            if body:
                a._on_wdata(rid, 1, body, out)
            entry = a.ledger[rid]
            assert entry['resp'][0] == 200
            if expected is None:
                assert sfs.try_frame(entry['body'], 0)[2].type == sfs.T_HELLO | sfs.T_RESP
            else:
                assert entry['body'] == expected
            a._on_release(rid, out)

        class Broken(h.ListSink):
            def send(self, frame):
                super().send(frame)
                if frame[14] == h.OP_RESPONSE:
                    raise ConnectionError('short header')
        broken = Broken()
        try:
            a._on_request(5, 0, b'GET /file/clip', broken)
        except ConnectionError:
            assert len(broken.frames) == 2, 'partial retry'
        else:
            raise AssertionError('partial retry')


def boundaries():
    legacy()
    pipe_faults()
    a = fixture()
    a.notifier.window, a.notifier.confirmed = 4, 0
    original = a.build
    def invalidate(dst, op, *args, **kw):
        if op == h.OP_RESPONSE:
            a.midi.control.ready = False
        return original(dst, op, *args, **kw)
    with patch.object(a, 'build', invalidate):
        try:
            assert request(a, 1, 'PROBE') == (503, 0), 'probe preflight'
        except ConnectionError:
            raise AssertionError('probe preflight requires 503') from None
    class LegacySocket:
        def sendall(self, data):
            assert data == struct.pack('>I', 5) + b'frame'
    h.FrameStream(LegacySocket()).send(b'frame')

    class Partial:
        def settimeout(self, t):
            self.limit = t
        def sendall(self, data):
            assert self.limit == .250, 'frame deadline'
            raise TimeoutError()
    try:
        stream = h.FrameStream(Partial())
        stream.midi_enabled = True
        stream.send(b'frame')
    except ConnectionError:
        pass
    else:
        raise AssertionError('partial frame accepted')


CASES = ('normal', 'pulse', 'death', 'close-pulse', 'close-death', 'restart',
         'disconnect', 'delivery', 'loss', 'partial-GET', 'partial-RESET', 'partial-CLOSE',
         'hang-RESET', 'hang-CLOSE', 'mid-batch', 'kill-RESET', 'kill-CLOSE', 'async',
         'term', 'interrupt', 'backpressure', 'sfs-stop', 'log-stop',
         'sfs-eof', 'log-eof', 'sfs-silent', 'log-silent')


def verify(config):
    boundaries()
    a = fixture()
    listener = h.OperatorSocket(('127.0.0.1', 0), a.operator,
                                lambda: dict(commit='', config={}, peer=None))
    retry = threading.Thread(target=h.retry_wait, args=(listener, a.check))
    try:
        retry.start()
        operator(listener.listener.getsockname()[1])
    finally:
        retry.join()
        listener.close()
    for case in (*CASES, 'stdout'):
        run_case(case)


if __name__ == '__main__':
    if sys.argv[1] == 'child':
        child()
    elif sys.argv[1] == 'launch':
        launch(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]))
    elif sys.argv[1] == 'agent':
        agent(sys.argv[2], int(sys.argv[3]))
    elif sys.argv[1] == 'pair':
        boundaries()
        for case in sys.argv[2:]:
            run_case(case, pair=True)
    else:
        main(lambda config: None, verify)
