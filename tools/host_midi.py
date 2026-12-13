"""os32.midi v1. The supervisor owns the shell, the agent owns Link state."""
import json
import re
import select
import struct
import time

MUTE = [f'cc {ch} {cc} 0' for ch in range(16) for cc in (123, 121, 120)] + ['reset']


def translate(data, status):
    if not 1 <= len(data) <= 512:
        raise ValueError(400)
    if any(x >= 0xf0 for x in data):
        raise ValueError(501)
    lines = []
    i = 0
    while i < len(data):
        if data[i] >= 128:
            status = data[i]
            i += 1
        if not status:
            raise ValueError(400)
        kind, ch = divmod(status, 16)
        if kind in (10, 13):
            raise ValueError(501)
        end = i + (1 if kind == 12 else 2)
        if end > len(data) or max(data[i:end]) >= 128:
            raise ValueError(400)
        key = data[i]
        value = data[end - 1]
        if kind == 8 or (kind == 9 and value == 0):
            line = f'noteoff {ch} {key}'
        elif kind == 9:
            line = f'noteon {ch} {key} {value}'
        elif kind == 11:
            line = f'cc {ch} {key} {value}'
        elif kind == 12:
            line = f'prog {ch} {key}'
        else:
            line = f'pitch_bend {ch} {key + 128 * value}'
        lines.append(line)
        i = end
    return lines, status


def send(sock, *packet):
    data = json.dumps(packet).encode()
    if sock.send(data) != len(data):
        raise ConnectionError('short MIDI control packet')


class Control:
    """One outstanding call on a private nonblocking Unix SOCK_SEQPACKET."""
    def __init__(self, sock):
        self.sock = sock
        sock.setblocking(False)
        self.generation = 0
        self.ready = False

    def poll(self):
        while True:
            try:
                data = self.sock.recv(4096)
            except BlockingIOError:
                return None
            if not data:
                raise ConnectionError('MIDI control closed')
            gen, event = json.loads(data)
            if gen < self.generation:
                continue
            self.generation = gen
            if event == 'lost':
                self.ready = False
                send(self.sock, gen, 'ack')
            elif event == 'ready':
                self.ready = True
            else:
                return event

    def call(self, op, *args):
        generation = self.generation
        send(self.sock, generation, op, *args)
        end = time.monotonic() + 2
        while time.monotonic() < end:
            select.select([self.sock], [], [], .025)
            result = self.poll()
            if result is not None:
                return result and generation == self.generation
        raise ConnectionError('MIDI control timeout')


class Midi:
    def __init__(self, agent, control=None):
        self.agent = agent
        self.control = control
        self.owner = self.status = self.deadline = None

    def available(self):
        return (self.control and self.control.ready and self.agent.established
                and self.agent.notifier.confirmed is not None)

    def check(self):
        if not self.control:
            return
        self.control.poll()
        notify = self.agent.notifier
        notify.expire(self.agent.now())
        if self.owner:
            if not self.control.ready or self.owner[-1] != self.control.generation:
                self.owner = self.status = None
            elif not self.available():
                self.close()
            elif notify.confirmed + 10 > self.deadline:
                self.deadline = notify.confirmed + 10
                if not self.control.call('renew', self.deadline):
                    self.owner = self.status = None
                    raise ConnectionError('MIDI renewal failed')
        for ent in self.agent.ledger.values():
            if ent.get('delivering') and not self.valid_probe(ent):
                raise ConnectionError('MIDI probe interrupted')

    def valid_probe(self, ent):
        if not self.available() or not self.control.call('probe'):
            return False
        self.agent.notifier.expire(self.agent.now())
        return self.available() and ent['probe'] == self.control.generation

    def close(self):
        owner, self.owner, self.status = self.owner, None, None
        if owner and self.control.ready and owner[-1] == self.control.generation:
            return self.control.call('close', MUTE)
        return False

    def dispatch(self, rid, args, ent):
        self.check()
        fields = args.split()
        if fields == ['PROBE']:
            if not self.available() or not self.control.call('probe'):
                return 503, b''
            ent['probe'] = self.control.generation
            return 200, struct.pack('<I', rid)
        if len(fields) < 2:
            return 400, b''
        op, token, *data = fields
        if (op not in ('OPEN', 'SEND', 'RESET', 'CLOSE') or
                len(data) != int(op == 'SEND') or not re.fullmatch('[0-9a-fA-F]{8}', token)):
            return 400, b''
        token = int(token, 16)
        if op == 'OPEN':
            if self.owner:
                return 409, b''
            if not self.available():
                return 503, b''
            owner = (self.agent.sess, self.agent.epoch, rid, token, self.control.generation)
            self.deadline = self.agent.notifier.confirmed + 10
            if not self.control.call('open', owner, self.deadline):
                return 503, b''
            self.owner = owner
        elif not self.owner or token != self.owner[3]:
            return 410, b''
        elif op == 'CLOSE':
            return (200 if self.close() else 500), b''
        else:
            lines, status = MUTE, None
            if op == 'SEND':
                if not re.fullmatch('(?:[0-9a-fA-F]{2}){1,512}', data[0]):
                    return 400, b''
                try:
                    lines, status = translate(bytes.fromhex(data[0]), self.status)
                except ValueError as exc:
                    return exc.args[0], b''
            success = self.control.call('batch', lines)
            if self.agent.stopping or self.agent.now() >= self.deadline:
                raise ConnectionError('MIDI batch expired')
            if not success:
                self.owner = self.status = None
                return 500, b''
            self.status = status
        ent['owner'] = self.owner
        self.check()
        if not self.owner:
            raise ConnectionError('MIDI ownership expired')
        return 200, b''
