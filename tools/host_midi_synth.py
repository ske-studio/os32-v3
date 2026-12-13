"""Linux process group and stdio transport for the FluidSynth shell."""
import ctypes
import json
import os
from pathlib import Path
import queue
import re
import select
import signal
import subprocess
import threading
import time

FONT = '/usr/share/sounds/sf2/FluidR3_GM.sf2'
COMMAND = ['/usr/bin/fluidsynth', '-n', '-a', 'pulseaudio',
           '-g', '1.0', '-K', '16', '-f', '/dev/null', '-o',
           'synth.midi-bank-select=mma', FONT]
LIMIT = 65536


# A stalled log consumer must never hold up group teardown.
_logs = queue.Queue(maxsize=128)
_dropped = 0


def write_logs():
    while True:
        data = _logs.get()
        try:
            while data:
                data = data[os.write(2, data):]
        except OSError:
            pass


_writer = threading.Thread(target=write_logs, daemon=True)
_writer.start()


def log(*args):
    global _dropped
    try:
        _logs.put_nowait((' '.join(map(str, (time.monotonic_ns(), *args))) + '\n').encode())
    except queue.Full:
        _dropped += 1
        return False
    return True


def remaining(deadline):
    delay = deadline - time.monotonic()
    if delay <= 0:
        raise TimeoutError('MIDI deadline')
    return delay


class Shell:
    """One outstanding batch. Only the batch reader consumes stdout."""

    def __init__(self, child):
        self.stdin = child.stdin.fileno()
        self.stdout = child.stdout.fileno()
        self.stderr = child.stderr.fileno()
        for fd in (self.stdin, self.stdout, self.stderr):
            os.set_blocking(fd, False)
        self.budget = LIMIT
        self.discarded = 0
        self.failed = False
        self.lock = threading.Lock()
        self.stopping = threading.Event()
        self.reader = None
        self.serial = 0
        self.idle = True

    @property
    def valid(self):
        if not self.idle or self.failed:
            return False
        poll = select.poll()
        poll.register(self.stdout, 0)
        return not poll.poll(0)

    def drain(self):
        data = os.read(self.stderr, 8192)
        if not data:
            raise EOFError('stderr')
        kept = min(self.budget, len(data))
        self.budget -= kept
        if kept and not log('stderr', data[:kept]):
            kept = 0
        self.discarded += len(data) - kept

    def drain_pending(self, deadline=None, cancel=None, *, begin=False, finish=False):
        with self.lock:
            if begin and not self.idle:
                raise EOFError('discard failed shell')
            if self.failed:
                raise EOFError('monitor failed')
            idle = self.reader is not None and self.valid
            while select.select([self.stderr], [], [], 0)[0]:
                if deadline is not None:
                    remaining(deadline)
                if cancel and cancel():
                    raise InterruptedError('MIDI drain interrupted')
                self.drain()
                if self.discarded:
                    break
            if self.discarded and not idle:
                log('diagnostics truncated bytes', self.discarded)
                raise ValueError('incomplete diagnostics')
            elif self.discarded:
                log('idle diagnostics discarded bytes', self.discarded)
                self.discarded = 0
            if begin:
                self.idle = False
                self.budget = LIMIT
            if finish:
                remaining(deadline)
                self.idle = True

    def monitor(self):
        try:
            while not self.stopping.is_set():
                if select.select([self.stderr], [], [], .02)[0]:
                    with self.lock:
                        if select.select([self.stderr], [], [], 0)[0]:
                            self.drain()
        except (OSError, EOFError):
            self.failed = True

    def batch(self, lines, timeout=0.250, cancel=None):
        deadline = time.monotonic() + timeout
        self.drain_pending(deadline, cancel, begin=True)
        self.serial += 1
        marker = ('OS32END%d' % self.serial).encode()
        commands = [line.encode() for line in lines] + [b'echo ' + marker]
        if self.serial == 1:
            commands.insert(0, b'echo OS32BEGIN')
        pending = memoryview(b'\n'.join(commands) + b'\n')
        reply = bytearray()
        while True:
            if cancel and cancel():
                raise InterruptedError('MIDI batch interrupted')
            ready, writable, _ = select.select(
                [self.stdout, self.stderr], [self.stdin] if pending else [], [],
                min(.05, remaining(deadline)))
            if cancel and cancel():
                raise InterruptedError('MIDI batch interrupted')
            if self.stderr in ready:
                self.drain_pending(deadline, cancel)
            if writable:
                pending = pending[os.write(self.stdin, pending):]
            if self.stdout in ready:
                data = os.read(self.stdout, 8192)
                if not data:
                    raise EOFError('shell')
                reply.extend(data)
                if len(reply) > LIMIT:
                    raise ValueError('shell response overflow')
                if not pending and reply.endswith(b'\n' + marker + b'\n> '):
                    log('stdout', bytes(reply))
                    result = self.response(bytes(reply), commands, marker)
                    self.drain_pending(deadline, cancel, finish=True)
                    return result

    def response(self, raw, commands, marker):
        # Consume the next prompt here, even when split across reads.
        if self.serial == 1:
            banner, sep, raw = raw.partition(b'\nOS32BEGIN\n> ')
            if not sep:
                raise ValueError('missing startup boundary')
            log('initial', banner)
            commands = commands[1:]
        parts = raw.split(b'\n> ')
        if len(parts) != len(commands) + 1:
            raise ValueError('unexpected prompt count')
        if parts[-2] != commands[-1] + b'\n' + marker:
            raise ValueError('unexpected terminator')
        result = bytearray()
        for command, part in zip(commands[:-1], parts):
            echo, _, output = part.partition(b'\n')
            if echo != command:
                raise ValueError('unexpected command echo')
            if output:
                result.extend(output + b'\n')
        return bytes(result)

    def close(self):
        if self.reader:
            self.stopping.set()
            self.reader.join()
            if self.valid and self.discarded:
                log('idle diagnostics discarded bytes', self.discarded)


def audio_env():
    env = dict(os.environ, LANG='C', LC_ALL='C', TERM='dumb', INPUTRC='/dev/null')
    runtime = env.get('XDG_RUNTIME_DIR') or '/run/user/%d' % os.getuid()
    env['XDG_RUNTIME_DIR'] = runtime
    socket = ('/mnt/wslg/PulseServer' if 'microsoft' in os.uname().release.lower()
              else runtime + '/pulse/native')
    env.setdefault('PULSE_SERVER', 'unix:' + socket)
    return env


def pulse_stream(pid, deadline, env=None):
    if env is None:
        env = audio_env()
    sink = subprocess.check_output(
        ['pactl', 'get-default-sink'], env=env, timeout=min(.5, remaining(deadline))).decode().strip()

    def listing(kind):
        return json.loads(subprocess.check_output(
            ['pactl', '-f', 'json', 'list', kind], env=env, timeout=min(.5, remaining(deadline))))

    targets = [s['index'] for s in listing('sinks') if s['name'] == sink]
    matches = [s['index'] for s in listing('sink-inputs')
               if s['properties'].get('application.process.id') == str(pid)
               and targets == [s['sink']] and s['corked'] is False]
    if len(matches) == 1:
        return sink, matches[0]
    return None


def check_fonts(reply):
    rows = re.findall(rb'(?m)^[ \t]*\d+[ \t]+(.+)$', reply)
    if rows != [os.fsencode(FONT)]:
        raise RuntimeError('unexpected fonts listing')


class Supervisor:
    def __init__(self):
        self.generation = 0
        self.process = self.watch = self.shell = None
        self.target = self.monitor = None
        self.lost = threading.Event()

    def start(self, env=None):
        self.stop()
        self.lost.clear()
        self.generation += 1
        deadline = time.monotonic() + 5
        try:
            # PR_SET_CHILD_SUBREAPER. Only reap the private process group.
            if ctypes.CDLL(None).prctl(36, 1, 0, 0, 0):
                raise OSError('subreaper unavailable')
            self.env = audio_env() if env is None else env.copy()
            server = self.env.get('PULSE_SERVER', '')
            if not server.startswith('unix:/') or not Path(server[5:]).is_socket():
                raise RuntimeError('Pulse pathname required')
            self.watch = subprocess.Popen(['pactl', 'subscribe'], stdout=subprocess.PIPE,
                                          env=self.env, start_new_session=True)
            self.process = subprocess.Popen(COMMAND, env=self.env, stdin=subprocess.PIPE,
                                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                            start_new_session=True)
            self.shell = Shell(self.process)
            check_fonts(self.shell.batch(['fonts'], remaining(deadline)))
            while self.target is None:
                self.shell.drain_pending()
                self.target = pulse_stream(self.process.pid, deadline, self.env)
                if self.target is None:
                    time.sleep(min(.05, remaining(deadline)))
            self.shell.drain_pending()
            if pulse_stream(self.process.pid, deadline, self.env) != self.target:
                raise RuntimeError('Pulse stream lost')
            self.shell.drain_pending()
            remaining(deadline)
            self.shell.reader = threading.Thread(target=self.shell.monitor, daemon=True)
            self.shell.reader.start()
            log('stream', self.generation, self.process.pid, FONT, self.target)
            self.monitor = threading.Thread(target=self.watch_pulse, args=(self.process,),
                                            daemon=True)
            self.monitor.start()
            remaining(deadline)
            return self.probe()
        except (OSError, EOFError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
            self.stop()
            log('MIDI unavailable', error)
            return 503

    def watch_pulse(self, child):
        try:
            while not self.lost.is_set():
                if not select.select([self.watch.stdout], [], [], .05)[0]:
                    if child.poll() is not None:
                        break
                    continue
                event = os.read(self.watch.stdout.fileno(), 8192)
                if not event:
                    break
                # Listing streams creates pactl client events of its own.
                if any(b' on client ' not in line for line in event.splitlines()):
                    if pulse_stream(child.pid, time.monotonic() + .5, self.env) != self.target:
                        break
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            log('Pulse monitor failure', error)
        finally:
            self.lost.set()

    def probe(self):
        if (self.shell and self.shell.valid and self.process.poll() is None
                and self.watch.poll() is None and not self.lost.is_set()):
            try:
                self.shell.drain_pending()
                if self.shell.valid:
                    return 200
            except (OSError, EOFError, ValueError) as error:
                log('MIDI monitor failure', error)
        self.stop()
        return 503

    def stop(self):
        start = time.monotonic()
        self.lost.set()
        if self.watch:
            self.watch.terminate()
        try:
            self.stop_synth()
        finally:
            if self.watch:
                try:
                    self.watch.wait(timeout=max(0, start + .250 - time.monotonic()))
                except subprocess.TimeoutExpired:
                    self.watch.kill()
                    self.watch.wait()
                self.watch.stdout.close()
            if self.monitor:
                self.monitor.join(max(0, start + 2 - time.monotonic()))
                if self.monitor.is_alive():
                    raise TimeoutError('Pulse monitor still active')
                self.monitor = None
            self.watch = None
            self.target = None

    def stop_synth(self):
        if self.shell:
            self.shell.close()
            self.shell = None
        if not self.process:
            return
        group = self.process.pid
        start = time.monotonic()
        for sig, delay in ((signal.SIGTERM, .250), (signal.SIGKILL, 1.99)):
            try:
                os.killpg(group, sig)
                log(group, sig.name, 'sent')
            except ProcessLookupError:
                pass
            while time.monotonic() - start < delay:
                try:
                    pid, status = os.waitpid(-group, os.WNOHANG)
                except ChildProcessError:
                    for pipe in (self.process.stdin, self.process.stdout, self.process.stderr):
                        if pipe:
                            pipe.close()
                    self.process = None
                    return
                if pid == group:
                    self.process.returncode = os.waitstatus_to_exitcode(status)
                if pid:
                    log('wait', pid, status)
                else:
                    time.sleep(.005)
        raise TimeoutError('MIDI group still alive')
