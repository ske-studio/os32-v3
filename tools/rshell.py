#!/usr/bin/env python3
"""Send one rshell command through the host agent or the serial fallback."""
import argparse
import base64
import binascii
import json
from pathlib import Path
import re
import subprocess
import sys

from remote_transport import CommandTransport, NOT_SENT_MESSAGE, add_target_arguments


def body_without_echo(body, line):
    if not body.endswith(b'\x04'):
        raise ValueError('missing EOT')
    body = body[:-1]
    if line == 'exit':
        return body
    body = body.lstrip(b'\r\n')
    echo, sep, body = body.partition(b'\n')
    if not sep or echo.rstrip(b'\r') != b'> ' + line.encode('ascii'):
        raise ValueError('echo mismatch')
    return body


def guest_status(body):
    match = re.fullmatch(rb'(-?\d+)\r?\n?', body)
    return int(match[1]) & 0xFF if match else None


def serial_command(args, line):
    if not args.port:
        raise ValueError('serial requires --port')
    command = [sys.executable, str(Path(__file__).with_name('rshell_serial.py')),
               '--port', args.port, '--baud', str(args.baud), '--timeout',
               str(args.timeout), 'cmd', line]
    result = subprocess.run(command, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE if args.status else None)
    if result.returncode:
        if args.status:
            text = (result.stderr.strip() or result.stdout.strip()).decode('utf-8', 'replace')
            raise ValueError('serial command failed: ' + (text.splitlines() or ['no output'])[-1])
        return result.returncode, result.stdout
    # rshell_serial removes EOT itself, but retains the echo.
    return 0, body_without_echo(result.stdout + b'\x04', line)


def lan_body(result, line):
    state = result.get('state')
    if state == 'not_sent':
        raise ValueError(NOT_SENT_MESSAGE)
    if state == 'truncated':
        try:
            body = base64.b64decode(result['body_b64'], validate=True).removesuffix(b'\x04')
        except (KeyError, binascii.Error) as exc:
            raise ValueError('invalid response: ' + str(exc)) from exc
        # The guest keeps the newest output: the end, with any summary, is intact.
        print('不完全 (truncated): drop=%d, 古い行が落ちています' % result.get('drop', 0), file=sys.stderr)
        return body
    if state != 'done' or not result.get('complete') or not result.get('ok'):
        raise ValueError('communication incomplete: ' + str(result.get('state', result.get('error', 'error'))))
    try:
        return body_without_echo(base64.b64decode(result['body_b64'], validate=True), line)
    except (KeyError, ValueError, binascii.Error) as exc:
        raise ValueError('invalid response: ' + str(exc)) from exc


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    add_target_arguments(parser)
    parser.add_argument('--transport', choices=('auto', 'lan', 'serial'), default='auto')
    parser.add_argument('--port', help='serial port, needed for serial fallback')
    parser.add_argument('--baud', type=int, default=9600)
    parser.add_argument('--timeout', type=float, default=15.0)
    action = parser.add_mutually_exclusive_group()
    action.add_argument('--status', action='store_true',
                        help='return guest status via echo $? after cmd (except exit), '
                             'or 255 with a diagnostic on failure')
    action.add_argument('--probe', action='store_true')
    action.add_argument('--resume', action='store_true')
    parser.add_argument('mode', nargs='?', choices=('cmd',))
    parser.add_argument('line', nargs=argparse.REMAINDER)
    args = parser.parse_args(argv)
    if args.timeout <= 0 or (args.mode is None and args.line):
        parser.error('invalid timeout or command')
    if (args.probe or args.resume) and (args.mode or args.line or args.transport == 'serial'):
        parser.error('--probe and --resume require the agent and no command')
    if not (args.probe or args.resume or args.mode):
        parser.error('specify cmd, --probe or --resume')
    line = ' '.join(args.line)
    if args.mode and not line:
        return 0
    if args.mode and (len(line) > 126 or any(ord(c) < 32 or ord(c) > 126 for c in line)):
        print('invalid command line', file=sys.stderr)
        return 255 if args.status else 1
    client = None
    try:
        if args.transport != 'serial':
            client = CommandTransport(endpoint=args.endpoint, instance=args.instance)
        if args.probe or args.resume:
            result = client.probe(args.timeout) if args.probe else client.resume(args.timeout)
            print(json.dumps(result, ensure_ascii=False))
            return 0 if result.get('ok') else 1
        serial = client is None
        if not serial:
            result = client.request('cui', line, args.timeout)
            serial = result.get('state') == 'serial' and args.transport == 'auto'
        try:
            if serial:
                rc, body = serial_command(args, line)
            else:
                rc, body = int(result.get('state') == 'truncated'), lan_body(result, line)
            sys.stdout.buffer.write(body)
            if not args.status or line == 'exit':
                return rc
            query = 'echo $?'
            if serial:
                _, body = serial_command(args, query)
            else:
                body = lan_body(client.request('cui', query, args.timeout), query)
            status = guest_status(body)
            if status is None:
                raise ValueError('invalid guest status')
            return status
        except ValueError as exc:
            print(str(exc), file=sys.stderr)
            return 255 if args.status else 1
    except (OSError, ValueError) as exc:
        print('communication failed: ' + str(exc), file=sys.stderr)
        return 255 if args.status else 1
    finally:
        if client is not None:
            client.close()


if __name__ == '__main__':
    sys.exit(main())
