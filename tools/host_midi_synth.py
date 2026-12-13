"""Stage A Linux deployment probe for the isolated FluidSynth shell."""
import ctypes
import json
import os
from pathlib import Path
import queue
import re
import select
import signal
import socket
import subprocess
import sys
import threading
import time

FONT = '/usr/share/sounds/sf2/FluidR3_GM.sf2'
COMMAND = ['/usr/bin/fluidsynth', '-n', '-a', 'pulseaudio', '-s', '-i',
           '-g', '1.0', '-K', '16', '-f', '/dev/null', '-o',
           'synth.midi-bank-select=mma', '-o', 'shell.port=9800', FONT]
LIMIT = 65536


# A stalled log consumer must never hold up group teardown.
_logs = queue.Queue(maxsize=128)
_dropped = 0


def write_logs():
    while True:
        data = _logs.get()
        if data is None:
            return
        try:
            while data:
                data = data[os.write(2, data):]
        except OSError:
            pass


_writer = threading.Thread(target=write_logs, daemon=True)
_writer.start()


def flush_logs():
    deadline = time.monotonic() + .2
    try:
        _logs.put(('log records dropped %d\n' % _dropped).encode(), timeout=.2)
        _logs.put(None, timeout=max(0, deadline - time.monotonic()))
    except queue.Full:
        return
    _writer.join(max(0, deadline - time.monotonic()))


def log(*args):
    global _dropped
    try:
        _logs.put_nowait((' '.join(map(str, (time.monotonic_ns(), *args))) + '\n').encode())
    except queue.Full:
        _dropped += 1
        return False
    return True


class Diagnostics:
    def __init__(self, pipes):
        self.pipes = pipes
        self.budget = LIMIT
        self.discarded = 0
        for fd in pipes:
            os.set_blocking(fd, False)

    def drain(self, ready):
        for name, fd in zip(('stdout', 'stderr'), self.pipes):
            if fd in ready:
                data = os.read(fd, 8192)
                if not data:
                    raise EOFError(name)
                kept = min(self.budget, len(data))
                if kept and log(name, data[:kept]):
                    self.budget -= kept
                self.discarded += len(data) - kept


def remaining(deadline):
    delay = deadline - time.monotonic()
    if delay <= 0:
        raise TimeoutError('MIDI deadline')
    return delay


class Shell(Diagnostics):
    """One outstanding batch. Return the raw reply for deployment calibration."""

    def __init__(self, stream, pipes, serial=0):
        self.stream = stream
        stream.setblocking(False)
        super().__init__(pipes)
        self.lock = threading.Lock()
        self.stopping = threading.Event()
        self.reader = None
        self.serial = serial
        self.valid = True

    def check_diagnostics(self):
        if self.discarded:
            log('diagnostics truncated bytes', self.discarded)
            raise ValueError('incomplete diagnostics')

    def drain_pending(self, *, begin=False, finish_by=None):
        with self.lock:
            if begin and not self.valid:
                raise EOFError('discard failed shell')
            # Before handoff, startup diagnostics are part of readiness.
            idle = self.reader is not None and self.valid
            while ready := select.select(self.pipes, [], [], 0)[0]:
                super().drain(ready)
                if not idle:
                    self.check_diagnostics()
            if not idle:
                self.check_diagnostics()
            elif self.discarded:
                log('idle diagnostics discarded bytes', self.discarded)
                self.discarded = 0
            if begin:
                self.valid = False
                self.budget = LIMIT
            if finish_by is not None:
                remaining(finish_by)
                self.valid = True

    def monitor(self):
        try:
            while not self.stopping.is_set():
                if select.select(self.pipes, [], [], .02)[0]:
                    with self.lock:
                        super().drain(select.select(self.pipes, [], [], 0)[0])
        except (OSError, EOFError):
            with self.lock:
                self.valid = False

    def batch(self, lines, timeout=0.250):
        self.drain_pending(begin=True)
        self.serial += 1
        marker = ('OS32END%d' % self.serial).encode()
        pending = memoryview(('\n'.join(lines) + '\necho ').encode() + marker + b'\n')
        reply = bytearray()
        deadline = time.monotonic() + timeout
        while True:
            ready, writable, _ = select.select(
                [self.stream, *self.pipes], [self.stream] if pending else [], [],
                min(.05, remaining(deadline)))
            if any(fd in ready for fd in self.pipes):
                self.drain_pending()
            if writable:
                pending = pending[os.write(self.stream.fileno(), pending):]
            if self.stream in ready:
                data = os.read(self.stream.fileno(), 8192)
                if not data:
                    raise EOFError('shell')
                log('tcp', data)
                reply.extend(data)
                if len(reply) > LIMIT:
                    raise ValueError('shell response overflow')
                if not pending and reply.endswith(marker + b'\n'):
                    self.drain_pending(finish_by=deadline)
                    return bytes(reply[:-len(marker)-1])

    def close(self):
        if self.reader:
            self.stopping.set()
            self.reader.join()
            if self.valid and self.discarded:
                log('idle diagnostics discarded bytes', self.discarded)
        self.stream.close()
        for fd in self.pipes:
            os.close(fd)


def pulse_stream(pid):
    sink = subprocess.check_output(['pactl', 'get-default-sink'], timeout=.5).decode().strip()

    def listing(kind):
        return json.loads(subprocess.check_output(
            ['pactl', '-f', 'json', 'list', kind], timeout=.5))

    targets = [s['index'] for s in listing('sinks') if s['name'] == sink]
    matches = [s['index'] for s in listing('sink-inputs')
               if s['properties'].get('application.process.id') == str(pid)
               and targets == [s['sink']] and s['corked'] is False]
    if len(matches) == 1:
        return sink, matches[0]
    return None


def helper(control, outer, generation):
    # The supervisor sends TERM to the group before its 250 ms grace period.
    def terminate(signum, frame):
        raise SystemExit(128 + signum)

    signal.signal(signal.SIGTERM, terminate)
    try:
        run_helper(control, outer, generation)
    except Exception as error:
        log('MIDI helper failed', error)
        raise
    finally:
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        flush_logs()


def run_helper(control, outer, generation):
    interfaces = [row.split(':')[0].strip() for row in Path('/proc/net/dev').read_text().splitlines()[2:]]
    log('netns', outer, os.readlink('/proc/self/ns/net'), interfaces)
    if os.readlink('/proc/self/ns/net') == outer or interfaces != ['lo']:
        raise RuntimeError('expected private loopback only')
    subprocess.run(['ip', 'link', 'set', 'lo', 'up'], check=True)
    server = os.environ['PULSE_SERVER']
    if not server.startswith('unix:/') or not Path(server[5:]).is_socket():
        raise RuntimeError('Pulse pathname required')
    with subprocess.Popen(['pactl', 'subscribe'], stdout=subprocess.PIPE,
                          env=dict(os.environ, LC_ALL='C')) as watch:
        try:
            serve(control, generation, watch)
        finally:
            watch.terminate()


def check_fonts(reply):
    rows = re.findall(rb'(?m)^[ \t]*\d+[ \t]+(.+)$', reply)
    if rows != [os.fsencode(FONT)]:
        raise RuntimeError('unexpected fonts listing')


def serve(control, generation, watch):
    child = subprocess.Popen(COMMAND, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    pipes = [child.stdout.fileno(), child.stderr.fileno()]
    diagnostics = Diagnostics(pipes)
    try:
        while child.poll() is None:
            try:
                stream = socket.create_connection(('127.0.0.1', 9800), .05)
                break
            except ConnectionRefusedError:
                ready = select.select(pipes, [], [], .05)[0]
                diagnostics.drain(ready)
        else:
            raise RuntimeError('FluidSynth exited')
        shell = Shell(stream, pipes)
        shell.budget = diagnostics.budget
        shell.discarded = diagnostics.discarded
        fonts = shell.batch(['fonts'], 5)
        check_fonts(fonts)
        target = None
        while target is None:
            if shell.discarded:
                raise RuntimeError('incomplete diagnostics')
            shell.drain(select.select(pipes, [], [], .05)[0])
            target = pulse_stream(child.pid)
        if shell.discarded or watch.poll() is not None or child.poll() is not None:
            raise RuntimeError('monitor unavailable')
        meta = json.dumps([generation, child.pid, FONT, *target]).encode()
        socket.send_fds(control, [meta], [stream.fileno(), *pipes])
        transferred = False
        while child.poll() is None and watch.poll() is None:
            ready = select.select([control, watch.stdout, *pipes], [], [], .05)[0]
            if watch.stdout in ready:
                event = os.read(watch.stdout.fileno(), 8192)
                if not event:
                    return
                # Listing streams creates pactl client events of its own.
                if any(b' on client ' not in line for line in event.splitlines()):
                    if pulse_stream(child.pid) != target:
                        return
            if not transferred:
                shell.drain_pending()
            if control in ready:
                if transferred or control.recvmsg(16)[0] != b'ACK':
                    return
                if pulse_stream(child.pid) != target:
                    return
                shell.drain_pending()
                if child.poll() is not None or watch.poll() is not None:
                    return
                stream.close()
                child.stdout.close()
                child.stderr.close()
                pipes = []
                transferred = True
                control.sendmsg([b'READY'])
    finally:
        control.close()
        if child.poll() is None:
            child.terminate()
        log('child wait', child.wait())


def receive(channel, generation, deadline):
    channel.settimeout(remaining(deadline))
    data, fds, flags, _ = socket.recv_fds(channel, 4096, 3)
    try:
        if flags & (socket.MSG_TRUNC | socket.MSG_CTRUNC) or len(fds) != 3:
            raise EOFError('missing MIDI descriptors')
        gen, pid, font, sink, index = json.loads(data)
        if gen != generation or font != FONT or not pid or not sink or index is None:
            raise ValueError('unexpected MIDI generation or stream')
        return data, fds
    except BaseException:
        for fd in fds:
            os.close(fd)
        raise


class Supervisor:
    def __init__(self):
        self.generation = 0
        self.process = self.control = self.shell = None

    def start(self):
        self.stop()
        self.generation += 1
        deadline = time.monotonic() + 5
        try:
            # PR_SET_CHILD_SUBREAPER. Only reap the private process group.
            if ctypes.CDLL(None).prctl(36, 1, 0, 0, 0):
                raise OSError('subreaper unavailable')
            self.control, peer = socket.socketpair(type=socket.SOCK_SEQPACKET)
            with peer:
                args = ['unshare', '--user', '--map-root-user', '--net',
                        sys.executable, __file__, str(peer.fileno()),
                        os.readlink('/proc/self/ns/net'), str(self.generation)]
                self.process = subprocess.Popen(args, pass_fds=(peer.fileno(),),
                                                start_new_session=True)
            self.handoff(deadline)
            return self.probe()
        except (OSError, EOFError, ValueError) as error:
            self.stop()
            log('MIDI unavailable', error)
            return 503

    def handoff(self, deadline, family=socket.AF_INET):
        # Stage A uses an in-process trial receiver in place of the Link agent.
        sender, agent = socket.socketpair(type=socket.SOCK_SEQPACKET)
        with sender, agent:
            data, fds = receive(self.control, self.generation, deadline)
            try:
                socket.send_fds(sender, [data], fds)
            finally:
                for fd in fds:
                    os.close(fd)
            meta, copies = receive(agent, self.generation, deadline)
            log('stream', meta)
            try:
                stream = socket.socket(family, socket.SOCK_STREAM, 0, fileno=copies[0])
            except OSError:
                for fd in copies:
                    os.close(fd)
                raise
            self.shell = Shell(stream, copies[1:], serial=1)
            agent.sendmsg([b'ACK'])
            self.control.sendmsg([sender.recvmsg(16)[0]])
            self.control.settimeout(remaining(deadline))
            if self.control.recvmsg(16)[0] != b'READY':
                raise EOFError('monitor lost')
            remaining(deadline)
            self.shell.reader = threading.Thread(target=self.shell.monitor, daemon=True)
            self.shell.reader.start()

    def probe(self):
        if self.shell and self.shell.valid and self.process.poll() is None:
            ready = select.select([self.control, *self.shell.pipes], [], [], 0)[0]
            try:
                self.shell.drain_pending()
                if self.control not in ready and self.shell.valid:
                    return 200
            except (OSError, EOFError, ValueError) as error:
                log('MIDI diagnostic failure', error)
        self.stop()
        return 503

    def stop(self):
        if self.shell:
            self.shell.close()
            self.shell = None
        if self.control:
            self.control.close()
            self.control = None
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
                    self.process = None
                    return
                if pid == group:
                    self.process.returncode = os.waitstatus_to_exitcode(status)
                if pid:
                    log('wait', pid, status)
                else:
                    time.sleep(.005)
        raise TimeoutError('MIDI group still alive')


if __name__ == '__main__':
    with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET, 0,
                       fileno=int(sys.argv[1])) as channel:
        try:
            helper(channel, sys.argv[2], int(sys.argv[3]))
        except Exception:
            sys.exit(1)
