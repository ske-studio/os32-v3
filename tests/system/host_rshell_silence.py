"""期待の出所: host_notify「送りの規則」と LAN_OPERATOR_DESIGN の操作口。"""
import io
import json
from pathlib import Path
import sys
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT)]
from tests.support.media import Failure, main
from host_notify import Notify
from host_services import Registry
from host_rshell import Operator
from host_operator_socket import OperatorSocket
from remote_transport import CommandTransport
import gserial
import rshell


class Link(CommandTransport):
    """Keep the operator's request and long poll, replacing TCP and guest time."""
    def __init__(self, case, mode='cui'):
        super().__init__()
        self.case = case
        self.now = 0
        self.submits = []
        self.notify = n = Notify(Registry(1), 1)
        n.session(1, 1, 0)
        n.ack(1, 1, 0, 2 if case == 'sent' else 1, 0)
        n.tick(0)  # ALIVE occupies the first slot.
        self.operator = op = Operator(n)
        op.session_start(1)
        op.accept_ready(1, 1, 'a'*32, mode, 'none', 'idle')
        with patch('host_operator_socket.socket.socket'):
            self.server = OperatorSocket(('', 0), op, lambda: dict(commit='', config='', peer=''))
        if case in ('silent', 'recover'):
            self.sleep(2.5)

    def sleep(self, seconds):
        self.now = round(self.now + seconds, 6)
        if self.case in ('recover', 'race') and self.now >= 3 and self.notify.silent:
            self.notify.ack(1, 1, 1, 2, self.now)
        self.notify.tick(self.now)

    def _call(self, op, deadline, **fields):
        client = dict(out=bytearray(), wait=None)
        if op == 'submit':
            if self.case == 'race' and not self.submits:
                self.sleep(2.5)
            self.submits.append(self.now)
        self.server._request(client, dict(op=op, **fields))
        if client['wait']:
            self.sleep(0)
            if self.case in ('recover', 'race') and not self.notify.silent:
                body = b'> ver\nok\x04'
                self.operator.accept_output(1, 1, 'a'*32, fields['id'], 0, body, len(body), 'cui')
            else:
                self.sleep(2.5)
            self.operator.expire(self.now)
            self.server._complete_wait(client, self.now)
            if client['wait']:
                self.sleep(15)
                self.operator.expire(self.now)
                self.server._complete_wait(client, self.now)
        return json.loads(client['out'][4:])


def verify(config):
    failures = []
    for case in ('silent', 'queued', 'sent', 'recover', 'race'):
        link = Link(case)
        with patch('time.monotonic', lambda: link.now), patch('time.sleep', link.sleep):
            result = link.request('cui', 'ver', 30)
            state = result.get('state')
            elapsed = link.now
            link.notify.ack(1, 1, 1, 2, link.now)
            second = link.submit('cui', 'ver', 30)
            print(case, state, elapsed, link.submits, second)
            if case == 'sent':
                if state != 'unknown' or second.get('error') != 'UNKNOWN_PENDING':
                    failures.append('sent lost uncertainty')
            elif not second.get('ok'):
                failures.append('slot not released')
            if case == 'silent' and (state != 'not_sent' or elapsed != 6.5 or len(link.submits) != 1):
                failures.append('silent wait broken')
            if case == 'queued' and (state != 'not_sent' or elapsed != 2.5):
                failures.append('queued drop delayed')
            if case in ('recover', 'race') and (state != 'done' or elapsed != 3):
                failures.append('recovery failed')
    link = Link('recover', 'gui')  # 沈黙が解けた後の断りは、本当の理由を返す
    with patch('time.monotonic', lambda: link.now), patch('time.sleep', link.sleep):
        reply = link.request('cui', 'ver', 30)
        if reply.get('error') != 'mode=gui, requested=cui' or link.submits:
            failures.append('stale silence reason')
    for mode in ('cui', 'gui', 'diag'):
        link = Link('silent', mode)
        reply = link.submit(mode, 'status', 5)
        if reply.get('error') != 'NOT_READY' or link.operator.pending or link.notify.dropped:
            failures.append('silent submit accepted')
    for case, expected in (('queued', 'not_sent'), ('sent', 'unknown'), ('acked', 'unknown')):
        link = Link('queued' if case == 'queued' else 'sent')
        ident = link.submit('cui', 'ver', 30)['id']
        link.notify.tick(0)
        if case == 'acked':
            link.notify.ack(1, 1, 2, 2, 0)
        link.operator.session_reset()
        link.notify.reset()
        if link.result(ident, 0, 1).get('state') != expected:
            failures.append('reset lost delivery evidence')
    for cli, mode, args in ((rshell, 'cui', ['cmd', 'ver']), (gserial, 'gui', ['ping']),
                            (gserial, 'cui', ['enter'])):
        link = Link('silent', mode)
        with patch('time.monotonic', lambda: link.now), patch('time.sleep', link.sleep), \
                patch.object(cli, 'CommandTransport', return_value=link), patch('sys.stderr', io.StringIO()) as err:
            if cli.main(args) != 1 or 'not sent: guest is not answering; the command did not run' not in err.getvalue():
                failures.append(err.getvalue())
    if failures:
        raise Failure(', '.join(failures))


if __name__ == '__main__':
    main(lambda config: None, verify)
