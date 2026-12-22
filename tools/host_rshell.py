"""Generation-local LAN operator state (LAN_OPERATOR_DESIGN sections 2-3)."""
import logging
import re
import struct
import time

RSHELL = 65534  # REMOTE_SVC_RSHELL
PPC_DIAG = 65532  # REMOTE_SVC_PPC_DIAG
GSERIAL = 65533  # REMOTE_SVC_GSERIAL
EXECUTE = 1  # REMOTE_NOTIFY_EXECUTE
RESULT_MAX = 8193  # REMOTE_RESULT_BODY_MAX
RESULT_TIMEOUT_MS = 15000  # Legacy clients: rshell.py / gserial.py default


def diag_command(line):
    """Encode the existing PLN1 diagnostic arguments in network byte order."""
    words = line.split()
    names = {'status': 1, 'clock': 2, 'memory': 3, 'read-diag': 4, 'peek': 5}
    if not words or words[0] not in names:
        raise ValueError('unknown diagnostic command')
    opcode = names[words[0]]
    payload = b''
    if opcode <= 3 and len(words) == 1:
        pass
    elif opcode == 4 and len(words) == 3:
        offset, length = (int(x, 0) for x in words[1:])
        if not 1 <= length <= 128 or not 0 <= offset <= 256 - length:
            raise ValueError('read-diag range')
        payload = struct.pack('!HH', offset, length)
    elif opcode == 5 and len(words) == 3:
        address, length = (int(x, 0) for x in words[1:])
        if not 1 <= length <= 256 or not 0 <= address <= 0xffffffff or address + length > 0x100000000:
            raise ValueError('peek range')
        payload = struct.pack('!IHH', address, length, 0)
    else:
        raise ValueError('invalid diagnostic arguments')
    # Guest link_diag.c: id8 SP decimal-opcode [SP BE-argument-hex] LF (no SP without arguments).
    return str(opcode).encode('ascii') + (b' ' + payload.hex().encode('ascii') if payload else b'')


class Operator:
    def __init__(self, notify):
        self.notify = notify
        self.generation = notify.generation
        self.next_id = 1
        self.session = None
        self.ready = None
        self.pending = None
        self.notices = []
        self.notice_drop = 0
        self.results = {}
        self.last_out = None
        self.dup_out = 0
        self.stimuli = {}

    def session_start(self, session):
        self.session = session
        self.ready = None

    def session_reset(self, keep_pending=False):
        self.session = None
        self.ready = None
        if self.pending is not None and self.pending['state'] not in ('done', 'truncated'):
            pending = self.pending
            if (keep_pending and pending['state'] == 'running' and pending['mode'] == 'cui'
                    and pending['line'] != 'exit' and not pending.get('accepted')
                    and pending['execute'].may_have_arrived()):
                return
            self.pending['state'] = 'UNKNOWN'

    def accept_ready(self, generation, session, boot, mode, last_id, state):
        if (generation != self.generation or session != self.session or
                session is None or not re.fullmatch(r'[0-9a-fA-F]{32}', boot) or
                mode not in ('cui', 'gui', 'diag') or
                state not in ('idle', 'running', 'done') or
                (last_id != 'none' and not re.fullmatch(r'[0-9a-f]{8}', last_id)) or
                (last_id == 'none' and state != 'idle')):
            return False
        self._check_delivery()
        boot = boot.lower()
        if (self.pending is not None and self.pending['state'] not in ('done', 'truncated') and
                self.pending['boot'] != boot):
            if self.pending['mode'] == 'cui' and self.pending['line'] == 'reboot':
                self._retire()
            else:
                self.pending['state'] = 'UNKNOWN'
        self.ready = dict(boot=boot, mode=mode, last_id=last_id, state=state)
        # A periodic READY may precede consumption of our notification. Its
        # previous ID/idle state is not evidence that execution was lost.
        if (self.pending is not None and self.pending.get('accepted') and
                self.pending['boot'] == boot and mode == 'gui'):
            self.pending['gui_ready'] = True
            self._complete_handoff()
        return True

    def accept_handoff(self, generation, session, boot, ident, body, length):
        pending = self.pending
        if (pending is None or pending['state'] not in ('running', 'UNKNOWN') or
                not self.accept_output(generation, session, boot, ident, 0,
                                       body, length, 'cui')):
            return False
        pending.update(state='running', accepted=True)
        return True

    def _complete_handoff(self):
        pending = self.pending
        if (pending is not None and pending.get('accepted') and
                pending.get('gui_ready') and pending.get('gui_notice')):
            pending['state'] = 'done'

    def stimulate(self, mode):
        if self.session is None or not self.ready or self.ready['mode'] != mode:
            raise RuntimeError('not ready')
        ident = '%08x' % self.next_id
        self.next_id += 1
        wire = ident.encode('ascii')
        if mode == 'cui':
            service, data = RSHELL, wire + b' lanstim echo\n'
        else:
            service, data = GSERIAL, b'\x01' + wire + b' lanstim present\n'
        sent = time.monotonic_ns()
        self.stimuli[ident] = dict(sent=sent, received=None, finished=False,
                                   boot=self.ready['boot'], mode=mode)
        self.notify.notify_number(service, EXECUTE, data)
        return ident, sent

    def stimulus_results(self, finish):
        records = []
        for ident, row in list(self.stimuli.items()):
            if row['received'] is not None:
                records.append(dict(id=ident, received=row['received'], finished=row['finished']))
            if finish or row['received'] is not None:
                del self.stimuli[ident]
        return records

    def submit(self, mode, line, client, timeout_ms=RESULT_TIMEOUT_MS):
        deadline = time.monotonic() + timeout_ms / 1000
        self.take_result()  # Retain an unclaimed completion before reusing the slot.
        if self.pending is not None:
            raise RuntimeError('busy')
        if self.notify.silent:
            raise RuntimeError('silent')
        if self.session is None or self.ready is None or self.ready['mode'] != mode:
            raise RuntimeError('not ready')
        if self.ready['state'] == 'running':
            raise RuntimeError('busy')
        if self.next_id > 0xffffffff:
            raise RuntimeError('id exhausted')
        if mode not in ('cui', 'gui', 'diag') or not isinstance(line, str):
            raise ValueError('invalid mode or line')
        if not line or any(ord(c) < 32 or ord(c) > 126 for c in line):
            raise ValueError('invalid line')
        encoded = line.encode('ascii')
        if (mode == 'cui' and len(encoded) > 126) or (mode == 'gui' and len(encoded) + 9 > 128):
            raise ValueError('line too long')
        ident = '%08x' % self.next_id
        data = ident.encode() + b' ' + encoded + b'\n'
        if mode == 'gui':
            data = b'\x01' + data
        if mode == 'diag':
            data = ident.encode() + b' ' + diag_command(line) + b'\n'
        self.next_id += 1
        self.pending = dict(id=ident, boot=self.ready['boot'], mode=mode,
                            line=line, client=client, generation=self.generation,
                            state='running', result=None, deadline=deadline)
        try:
            service = {'cui': RSHELL, 'gui': GSERIAL, 'diag': PPC_DIAG}[mode]
            self.pending['execute'] = self.notify.notify_number(service, EXECUTE, data)
        except Exception:
            self.unknown()
            raise
        return ident

    def _check_delivery(self):
        # Notify.reset can drop a queued execute after session_reset marked it UNKNOWN.
        if (self.pending and self.pending['state'] in ('running', 'UNKNOWN') and
                self.pending.get('execute') is not None and
                self.pending['execute'].delivery == 'dropped'):
            self._retire('not_sent')

    def _retire(self, state='boot_changed'):
        self.pending.update(state=state, result=b'')
        self.results[self.pending['id']] = self.pending
        self.pending = None

    def expire(self, now):
        self._check_delivery()
        if (self.pending is not None and self.pending['state'] == 'running' and
                now >= self.pending['deadline']):
            self.unknown()

    def unknown(self):
        if self.pending is not None:
            self.pending['state'] = 'UNKNOWN'

    def resume(self):
        if (self.pending is None or self.pending['state'] != 'UNKNOWN' or
                self.ready is None):
            raise RuntimeError('cannot resume')
        if self.ready['boot'] != self.pending['boot']:
            self._retire()
        else:
            self.pending = None

    def accept_output(self, generation, session, boot, ident, dropped, body, length, mode):
        if not self._valid_output(generation, session, boot, ident, dropped, body, length, mode):
            return False
        stimulus = self.stimuli.get(ident)
        if stimulus and stimulus['mode'] == mode and stimulus['boot'] == boot.lower():
            body = body.lstrip(b'\r\n')
            received = time.monotonic_ns()
            wire = ident.encode('ascii')
            for finished in (False, True):
                state = b' finished' if finished else b' active'
                if mode == 'gui':
                    expected = [b'gs:' + wire + b' presented' + state, b'gs:' + wire + b' end 0']
                    lines = body.splitlines()
                else:
                    expected = [b'> lanstim echo', wire + state]
                    lines = body[:-1].splitlines() if body.endswith(b'\x04') else []
                if not dropped and lines == expected and stimulus['received'] is None:
                    stimulus.update(received=received, finished=finished)
            return True
        if mode == 'gui' and ident == '!':
            if (not body.startswith(b'gs:! ') or not body.endswith(b'\n') or
                    len(body.splitlines()) != 1):
                return False
            self.notices.append(body)
            self.notice_drop += dropped
            if (self.pending is not None and self.pending.get('accepted') and
                    self.pending['boot'] == boot.lower() and
                    body.splitlines() == [b'gs:! ready v1']):
                self.pending['gui_notice'] = True
                self._complete_handoff()
            return True
        pending = self.pending
        if (pending is None or pending['boot'] != boot.lower() or
                pending['id'] != ident or pending['mode'] != mode):
            return False
        if mode == 'cui':
            if not body.endswith(b'\x04'):
                return False
            text = body[:-1].lstrip(b'\r\n')
            if not dropped and pending['line'] != 'exit' and text.split(b'\n', 1)[0].rstrip(b'\r') != b'> ' + pending['line'].encode('ascii'):
                return False
        elif mode == 'gui':
            prefix = b'gs:' + ident.encode('ascii') + b' '
            lines = body.splitlines()
            if not lines or any(not line.startswith(prefix) for line in lines):
                return False
            if re.fullmatch(rb'end [0-4]', lines[-1][len(prefix):]) is None:
                return False
        elif mode != 'diag':
            return False
        if mode == 'diag':
            pending['status'] = dropped
            dropped = 0
        pending['result'] = body
        pending['drop'] = dropped
        pending['state'] = 'truncated' if dropped else 'done'
        if mode == 'cui' and pending['line'] == 'exit':
            self.ready = None
        if dropped:
            self.take_result()
        return True

    def take_result(self):
        self._check_delivery()
        if self.pending is None or self.pending['state'] not in ('done', 'truncated'):
            return None
        result = self.pending
        self.pending = None
        self.results[result['id']] = result
        return result

    def _valid_output(self, generation, session, boot, ident, dropped, body, length, mode):
        pending = self.pending
        matches_pending = (
            pending is not None and pending['state'] in ('running', 'UNKNOWN') and
            pending['generation'] == generation and pending['boot'] == boot.lower() and
            pending['id'] == ident and pending['mode'] == mode)
        if (generation != self.generation or session != self.session or session is None or
                (self.ready is None and not matches_pending) or
                (self.ready is not None and boot.lower() != self.ready['boot'])):
            return False
        if dropped < 0 or length != len(body) or length > RESULT_MAX:
            return False
        return True

    def accept_rsh_out(self, generation, session, boot, ident, dropped, body, length):
        args = generation, session, boot, ident, dropped, body, length, 'cui'
        key = generation, boot.lower(), ident
        if self.last_out and self.last_out[0] == key:
            if not self._valid_output(*args):
                return False
            if self.last_out[1:] != (dropped, body):
                logging.warning('conflicting RSH OUT for %s', ident)
                return False
            self.dup_out += 1
        else:
            if not self.accept_output(*args):
                return False
            self.last_out = key, dropped, bytes(body)
        if (self.ready and self.ready['boot'] == boot.lower()
                and self.ready['mode'] == 'cui' and self.ready['last_id'] == ident):
            self.ready['state'] = 'done'
        return True
