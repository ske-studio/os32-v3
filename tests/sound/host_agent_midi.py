"""MIDI ownership, validation and Link replay with a monotonic test clock."""
from pathlib import Path
import struct
import sys
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT)]
import host_agent as h
from host_midi import translate
from tests.support.media import main


class Shell:
    generation = 1
    ready = True
    fail = False

    def __init__(self):
        self.calls = []

    def poll(self):
        pass

    def call(self, op, *args):
        if op in ('close', 'batch'):
            self.calls.append(args[0])
        return not self.fail


def fixture():
    a = h.HostAgent(b'abcdef', quiet=True)
    a.established = True
    a.peer = b'ghijkl'
    a.sess = a.epoch = 1
    a.clock = 0
    a.now = lambda: a.clock
    a.midi.control = Shell()
    a.notifier.session(1, 1, 0)
    return a


def request(a, rid, args=None, sink=None):
    a.check()
    out = sink or h.ListSink()
    if args is None:
        a._on_status(rid, out)
    else:
        a._on_request(rid, 0, ('os32.midi ' + args).encode(), out)
    return struct.unpack_from('<HI', out.frames[-1], 34)


def verify(config):
    clock = fixture()
    sink = h.ListSink()
    clock._on_request(1, 0, b'LIST', sink)
    assert clock.ledger[1]['resp'][0] == 200
    assert b'os32.time 1 12 builtin\n' in clock.ledger[1]['body'], 'time LIST'
    clock._on_release(1, sink)
    strftime = h.time.strftime
    with patch('host_agent.time.strftime', side_effect=lambda fmt: strftime(
            fmt, (2026, 12, 21, 16, 11, 36, 0, 355, -1))):
        clock._on_request(2, 0, b'TIME', sink)
        clock._on_request(3, 0, b'os32.time GET', sink)
    assert clock.ledger[2]['resp'] == (200, 19)
    assert clock.ledger[3]['resp'] == clock.ledger[2]['resp'], 'time GET'
    assert clock.ledger[3]['body'] == clock.ledger[2]['body'] == b'2026-12-21 16:11:36', 'time GET'
    assert translate(bytes.fromhex('803c7f9f3c644000bf0020cf7fef000000407f7f'), None)[0] == [
        'noteoff 0 60', 'noteon 15 60 100', 'noteoff 15 64', 'cc 15 0 32',
        'prog 15 127', 'pitch_bend 15 0', 'pitch_bend 15 8192', 'pitch_bend 15 16383'
    ], 'channel translation'
    assert translate(b'\xc0' + bytes(511), None)[0] == ['prog 0 0'] * 511, 'maximum batch'
    a = fixture()
    n = a.notifier
    out = h.ListSink()
    shell = a.midi.control
    assert b'os32.midi 1 11 builtin\n' in a.registry.list_bytes()
    assert request(a, 1, 'PROBE') == (503, 0)
    n.ack(1, 1, 0, 4, 0)
    a.tick(out)
    assert request(a, 2, 'PROBE') == (503, 0), 'unconfirmed alive'
    a._on_release(1, out)
    a._on_release(2, out)
    n.ack(1, 1, 1, 4, 0)
    assert request(a, 3, 'PROBE') == (200, 4)
    assert a.ledger[3]['body'] == b'\x03\0\0\0'
    a._on_window(3, 0, 50, out)
    a._on_window(3, 1, 50, out)
    shell.generation += 1
    assert request(a, 3) == request(a, 3, 'PROBE') == (503, 0), 'old probe'
    a._on_release(3, out)
    op = 'OPEN 00000003'
    assert request(a, 4, op) == (200, 0)
    assert request(a, 5, 'RESET 00000004') == (410, 0), 'token mismatch'
    a._on_release(5, out)
    send = 'SEND 00000003 '
    assert request(a, 6, send + '903c64') == request(a, 6, send + '903c64') == (200, 0)
    assert shell.calls == [['noteon 0 60 100']], 'duplicate output'
    for i, (data, code) in enumerate([('903c6440', 400), ('903cd0', 400), ('903cf864', 501),
                                      ('d000', 501), ('a00000', 501), ('f7', 501),
                                      ('c0' + '00'*512, 400), ('00zz', 400)], 7):
        a._on_release(i-1, out)
        assert request(a, i, send + data) == (code, 0), 'invalid batch'
    assert len(shell.calls) == 1
    a._on_release(14, out)
    assert request(a, 15, send + '4364') == (200, 0), 'running status'
    assert shell.calls[-1] == ['noteon 0 67 100']
    a._on_release(15, out)
    assert request(a, 16, 'RESET 00000003') == (200, 0)
    mute = [f'cc {c} {k} 0' for c in range(16) for k in (123, 121, 120)] + ['reset']
    assert shell.calls[-1] == mute and not a.midi.status, 'silence order'
    for t in (5, 10, 15):
        a.clock = t
        a.tick(out)
        n.ack(1, 1, n.next_seq-1, 4, t)
        a.check()
        assert a.midi.owner
    a.clock = 25
    try:
        assert request(a, 4, op) == request(a, 16) == (410, 0), 'expired owner'
    except ConnectionError:
        raise AssertionError('expired owner requires 410') from None
    assert shell.calls[-1] == mute and len(shell.calls) == 4
    for reason in ('zero', 'silent', 'expiry'):
        a = fixture()
        n = a.notifier
        n.ack(1, 1, 0, 4, 0)
        a.tick(out)
        n.ack(1, 1, 1, 4, 0)
        a.clock = 5
        a.tick(out)
        if reason == 'zero':
            n.ack(1, 1, 1, 0, 5)
        elif reason == 'silent':
            a.clock = 8
            a.tick(out)
        else:
            a.clock = 10
        n.ack(1, 1, 2, 4, a.clock)
        assert n.confirmed is None, 'late alive'
        a.clock = 11
        a.tick(out)
        n.ack(1, 1, 3, 4, 11)
        assert n.confirmed == 11
    b = fixture()
    b.notifier.confirmed, b.notifier.window = 0, 4
    request(b, 1, op)
    assert request(b, 2, op) == (409, 0), "busy"
    for verb in ('RESET', 'CLOSE', 'SEND'):
        for fail in (True, False):
            a = fixture()
            a.notifier.confirmed, a.notifier.window = 0, 4
            shell = a.midi.control
            request(a, 1, op)
            shell.fail = fail
            line = verb + ' 00000003' + (' 904040' if verb == 'SEND' else '')
            assert request(a, 2, line) == (500 if fail else 200, 0), 'shell failure'
            if verb == 'CLOSE':
                assert shell.calls == [mute]
            shell.ready = False
            expected = 500 if fail else 200 if verb == 'CLOSE' else 410
            assert request(a, 2) == (expected, 0), 'owner replay'
            shell.generation += 1
            shell.ready = True
            assert request(a, 2, line) == (expected, 0) and len(shell.calls) == 1
            a._on_release(2, out)
            assert request(a, 3, send+'904040') == (410, 0), 'old token'
    for verb in ('RESET', 'SEND'):
        a = fixture()
        a.notifier.confirmed, a.notifier.window = 0, 4
        request(a, 1, op)
        def expire(operation, *args):
            assert operation == 'batch'
            a.clock = 10
            return False
        a.midi.control.call = expire
        try:
            request(a, 2, verb + ' 00000003' + (' 904040' if verb == 'SEND' else ''))
        except ConnectionError:
            pass
        else:
            raise AssertionError('expired batch')
    a = fixture()
    a.notifier.confirmed, a.notifier.window = 0, 4
    request(a, 1, 'PROBE')
    a._on_window(1, 0, 50, out)
    a._on_window(1, 1, 50, out)
    a.midi.control.ready = False
    assert request(a, 1) == (503, 0), 'probe readiness'
    for failure in ('generation', 'ready', 'window'):
        a = fixture()
        a.notifier.confirmed, a.notifier.window = 0, 4
        request(a, 1, 'PROBE')
        sink = h.ListSink()
        a._on_window(1, 0, 50, sink)
        assert [f[14] for f in sink.frames] == [h.OP_DATA, h.OP_EOF]
        # Drop DATA at the peer. No cumulative ACK, even after EOF.
        for _ in range(6):
            a._on_window(1, 0, 50, sink)
        if failure == 'generation':
            a.midi.control.generation += 1
        elif failure == 'ready':
            a.midi.control.ready = False
        else:
            a.notifier.window = 0
        try:
            a._on_window(1, 0, 50, sink)
        except ConnectionError:
            assert len(sink.frames) == 2, 'stale retransmission'
        else:
            raise AssertionError('stale retransmission')
    for duplicate in (True, False):
        a = fixture()
        a.notifier.confirmed, a.notifier.window = 0, 4
        if duplicate:
            request(a, 1, op)
        class Delay(h.ListSink):
            def send(self, frame):
                super().send(frame)
                if duplicate:
                    a.clock = 10
        original = a.build
        def build(dst, code, *args, **kw):
            if not duplicate and code == h.OP_RESPONSE:
                a.clock = 10
            return original(dst, code, *args, **kw)
        a.build = build
        sink = Delay()
        try:
            request(a, 1, op, sink)
        except ConnectionError:
            pass
        else:
            raise AssertionError('expired success')
        assert len(sink.frames) == 1, 'expired success'


if __name__ == '__main__':
    main(lambda config: None, verify)
