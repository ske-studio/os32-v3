"""SAFE_REPLACE_DESIGN §2 のコマンド送信と終了値を両経路で確かめる。"""
import base64
import io
from pathlib import Path
import subprocess
import sys
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT)]
from tests.support.media import Failure, main
import rshell


def check(transport, reply, expected, *, line='ver', status=True, failed=False, tail=False):
    calls = []
    serial = transport != 'lan'

    def response(cmd):
        calls.append(cmd)
        body = b'output\r\n' if len(calls) == 1 else reply
        if cmd == 'exit':
            return body
        return b'> ' + cmd.encode() + b'\r\n' + body

    def request(mode, cmd, timeout):
        if transport == 'auto':
            return dict(state='serial')
        data = response(cmd)
        if tail and len(calls) == 1:    # the oldest lines, with the echo, are gone
            return dict(state='truncated', drop=3, body_b64=base64.b64encode(b'output\r\n\x04'))
        if failed or (len(calls) == 2 and not reply):
            return dict(state='truncated')
        return dict(state='done', complete=True, ok=True,
                    body_b64=base64.b64encode(data + b'\x04'))

    def run(command, **kwargs):
        data = response(command[-1])
        rc = int(failed or (len(calls) == 2 and not reply))
        return subprocess.CompletedProcess(command, rc, data, b'')

    args = ['--transport', transport, '--port', 'fake']
    if status:
        args.append('--status')
    with patch.object(rshell, 'CommandTransport') as client, patch.object(subprocess, 'run', run), \
            patch('sys.stdout') as out, patch('sys.stderr', io.StringIO()) as err:
        client.return_value.request.side_effect = request
        out.buffer = io.BytesIO()
        rc = rshell.main(args + ['cmd', line])
    lines = [line] if len(line) <= 126 else []
    if lines and status and not failed and line != 'exit':
        lines.append('echo $?')
    output = b'output\r\n' if lines else b''
    if failed:
        output = b'> ver\r\n' + output if serial and not status else b''
    errors = int((failed and (status or not serial)) or (len(lines) == 2 and reply in (b'bad', b'')) or not lines or tail)
    if serial and failed and status and 'output' not in err.getvalue():
        raise Failure('serial failure reason lost')
    if (calls, rc, out.buffer.getvalue(), len(err.getvalue().splitlines())) != (lines, expected, output, errors):
        raise Failure('status not delivered' if status else 'default behaviour changed')


def verify(config):
    for transport in ('lan', 'serial', 'auto'):
        check(transport, b'127\r\n', 127)
        check(transport, b'-1\n', 255)
        check(transport, b'bad', 255)
        check(transport, b'', 255)
        check(transport, b'', 255, failed=True)
        check(transport, b'', 0, line='exit')
        check(transport, b'', 255, line='x' * 127)
        check(transport, b'', 1, line='x' * 127, status=False)
        check(transport, b'', 0, status=False)
        check(transport, b'', 1, status=False, failed=True)
    check('lan', b'0\n', 0, tail=True)
    check('lan', b'1\n', 1, tail=True)
    check('lan', b'', 1, tail=True, status=False)


if __name__ == '__main__':
    main(lambda config: None, verify)
