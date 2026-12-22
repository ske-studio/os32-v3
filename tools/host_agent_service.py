#!/usr/bin/env python3
"""Run and supervise the host services for one configured NIC."""
import argparse
import fcntl
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import threading
import time

from host_agent_config import load_config

TOOLS = Path(__file__).resolve().parent
RESTART_MIN = 2.0


def commands(config, config_path):
    result = [[sys.executable, str(TOOLS / 'host_agent.py'), '--config', config_path]]
    if config['backend'] == 'bridge':
        mac_path = Path('/sys/class/net') / config['iface'] / 'address'
        try:
            mac = mac_path.read_text().strip()
            if not mac:
                raise ValueError('empty MAC address')
        except (OSError, ValueError) as exc:
            raise ValueError(f'cannot read MAC from {mac_path}: {exc}') from exc
        result[0] += ['--mac', mac]
        result.append([sys.executable, str(TOOLS / 'lan_bridge.py'), '--iface',
                       config['iface'], '--connect', config['frame-endpoint'],
                       '--agent-mac', mac, '--quiet'])
    return result


def midi_supervisor(config):
    """Create the same supervisor used by the deployment probe."""
    if config.get('midi'):
        from host_midi_synth import Supervisor
        return Supervisor()
    return None


def group_signal(pid, sig):
    try:
        os.killpg(pid, sig)
    except ProcessLookupError:
        pass


def reaped(child):
    if child.poll() is None:
        return False
    try:
        while os.waitpid(-child.pid, os.WNOHANG)[0]:
            pass
    except ChildProcessError:
        return True
    return False


class MidiService:
    """Only the worker touches shell I/O. The watchdog never joins it."""
    def __init__(self, command):
        from host_midi_synth import audio_env, log
        self.env = audio_env()
        self.log = log
        self.command = command
        self.agent = self.sock = self.work = None
        self.force_at = self.kill_at = self.restart = None
        self.generation = 0
        self.retries = 1
        self.stopping = False
        self.start_agent()

    def start_agent(self):
        self.sock, peer = socket.socketpair(type=socket.SOCK_SEQPACKET)
        self.sock.setblocking(False)
        with peer:
            fd = peer.fileno()
            output = subprocess.PIPE if self.generation else None
            self.agent = subprocess.Popen(self.command + ['--midi-fd', str(fd)],
                                          pass_fds=(fd,), start_new_session=True,
                                          stdout=output, stderr=subprocess.STDOUT if output else None)
        if output:
            os.set_blocking(self.agent.stdout.fileno(), False)
        from host_midi_synth import Supervisor
        self.synth = Supervisor()
        self.owner = self.deadline = self.force_at = self.kill_at = None
        self.restart = self.retry = self.lost_at = None
        self.reply = self.ready = False
        self.start_synth()

    def start_synth(self):
        self.generation += 1
        self.retry = None
        self.synth.generation = self.generation - 1
        self.submit('start', lambda: self.synth.start(self.env) == 200)

    def submit(self, job, function):
        def run():
            try:
                self.result = function()
            except Exception as exc:
                self.log('MIDI', job, exc)
                self.result = False
        self.job = job
        self.work = threading.Thread(target=run, daemon=True)
        self.work.start()

    def send(self, value):
        from host_midi import send
        send(self.sock, self.generation, value)

    def fault(self, now):
        if self.ready:
            self.ready = False
            self.lost_at = now
            if not self.stopping and self.job == 'close':
                self.force_at = None  # lost ACK now governs the failed close
            self.send('lost')
        self.submit('stop', self.synth.stop)

    def complete(self, now):
        if not self.work or self.work.is_alive():
            return
        self.work = None
        if (self.job in ('batch', 'close') and
                (self.synth.lost.is_set() or self.synth.process.poll() is not None)):
            self.result = False
        if self.job == 'stop':
            if self.result is False:
                self.force(now)
                return
            self.owner = self.deadline = self.force_at = None
            if self.reply:
                self.send(False)
                self.reply = False
            if self.retries:
                self.retries -= 1
                self.retry = now + RESTART_MIN
        elif not self.result:
            self.reply = self.job != 'start'
            self.fault(now)
        elif self.job == 'start':
            self.ready = True
            self.send('ready')
        else:
            if self.job == 'close':
                self.owner = self.deadline = self.force_at = None
                self.log('mute confirmed')
            self.send(True)

    def request(self, packet, now):
        gen, op, *args = json.loads(packet)
        if op == 'ack':
            if gen == self.generation:
                self.lost_at = None
            return
        if gen != self.generation or not self.ready or self.work:
            if self.work and self.job == 'stop':
                self.reply = True
            else:
                self.send(False)
            return
        if op == 'probe':
            self.send(True)
        elif op == 'open' and not self.owner and args[1] > now and not self.stopping:
            self.owner, self.deadline = args
            self.send(True)
        elif op == 'renew' and self.owner and now < self.deadline < args[0]:
            self.deadline = args[0]
            self.send(True)
        elif self.owner and (op == 'close' or
                             op == 'batch' and now < self.deadline and not self.stopping):
            if op == 'close':
                self.grace(now)
            end = now + .250
            if self.force_at:
                end = min(end, self.force_at - .100)
            def batch():
                shell = self.synth.shell
                return shell.batch(args[0], end - time.monotonic(),
                                   cancel=lambda: op == 'batch' and
                                   (self.stopping or time.monotonic() >= self.deadline)) == b''
            self.submit(op, batch)
        else:
            self.send(False)

    def grace(self, now):
        limit = now + .350
        self.force_at = min(limit, self.force_at or limit)

    def stop(self, now):
        self.stopping = True
        self.log("stopping", now)
        if self.agent and self.kill_at is None:
            self.agent.terminate()
            self.grace(now)

    def force(self, now):
        if self.kill_at is not None:
            return
        self.sock.close()
        self.ready = False
        self.kill_at = now + .250
        self.killed = False
        group_signal(self.agent.pid, signal.SIGTERM)
        self.synth.lost.set()
        process, watch = self.synth.process, self.synth.watch
        if process:
            group_signal(process.pid, signal.SIGTERM)
        if watch:
            watch.terminate()
        self.log('forced TERM', self.agent.pid)

    def cleanup(self, now):
        if now >= self.kill_at:
            if not self.killed:
                self.log('forced KILL', self.agent.pid)
                self.killed = True
            group_signal(self.agent.pid, signal.SIGKILL)
            process, watch = self.synth.process, self.synth.watch
            if process:
                group_signal(process.pid, signal.SIGKILL)
            if watch:
                watch.kill()
        if self.work and self.work.is_alive():
            return
        if self.work and self.job == 'stop' and self.result is not False:
            self.work = None
        elif self.synth.process or self.synth.watch or self.synth.monitor:
            self.submit('stop', self.synth.stop)
            return
        if reaped(self.agent):
            self.log('reaped agent group', self.agent.pid)
            if self.agent.stdout:
                self.agent.stdout.close()
            self.agent = self.work = None
            self.restart = now + RESTART_MIN

    def tick(self, now):
        if not self.agent:
            if not self.stopping and now >= self.restart:
                self.start_agent()
            return
        if self.kill_at is not None:
            self.cleanup(now)
            return
        if self.agent.poll() is not None:
            self.force(now)
            return
        if self.deadline and now >= self.deadline and not self.force_at:
            self.log('MIDI expired', self.deadline)
            self.grace(self.deadline)
        if ((self.force_at and now >= self.force_at) or
                (self.lost_at and now >= self.lost_at + .350)):
            self.force(now)
            return
        try:
            if self.agent.stdout:
                data = self.agent.stdout.read(8192)
                if data:
                    self.log('agent', data)
            self.complete(now)
            if self.kill_at is not None:
                return
            if self.ready and not self.work:
                s = self.synth
                if (s.lost.is_set() or s.process.poll() is not None or
                        s.watch.poll() is not None or not s.shell.valid):
                    self.fault(now)
            if self.retry and now >= self.retry and not self.lost_at and not self.stopping:
                self.start_synth()
            try:
                packet = self.sock.recv(65536)
            except BlockingIOError:
                return
            if not packet:
                self.force(now)
            else:
                self.request(packet, now)
        except OSError:
            self.force(now)


def run_midi(cmds, stopping):
    service = MidiService(cmds[0])
    done = threading.Event()
    errors = []

    def companion(cmd):
        try:
            while not done.is_set():
                started = time.monotonic()
                with subprocess.Popen(cmd) as child:
                    while child.poll() is None:
                        if done.wait(.05):
                            child.terminate()
                            try:
                                child.wait(timeout=4)
                            except subprocess.TimeoutExpired:
                                child.kill()
                            return
                done.wait(max(0, started + RESTART_MIN - time.monotonic()))
        except OSError as exc:
            errors.append(exc)

    others = [threading.Thread(target=companion, args=(cmd,), daemon=True)
              for cmd in cmds[1:]]
    try:
        for worker in others:
            worker.start()
        while not stopping():
            if errors:
                raise errors[0]
            service.tick(time.monotonic())
            time.sleep(.005)
    finally:
        start = time.monotonic()
        done.set()
        service.stop(start)
        while service.agent or any(worker.is_alive() for worker in others):
            now = time.monotonic()
            service.tick(now)
            if now >= start + 5:
                raise TimeoutError('host service shutdown')
            time.sleep(.005)
    return 0


def run(config, config_path, lock_dir, overrides=()):
    iface = config['iface']
    if '/' in iface or iface in ('.', '..'):
        raise ValueError('invalid iface for lock filename')
    lock_path = Path(lock_dir) / ('os32-host-agent-' + iface + '.lock')
    # The unit's user and root share this file in sticky /run/lock. There,
    # fs.protected_regular rejects O_CREAT on another user's existing file.
    try:
        lock = lock_path.open('r+')
    except FileNotFoundError:
        lock = lock_path.open('a+')
        os.fchmod(lock.fileno(), 0o666)
    with lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            lock.seek(0)
            owner = lock.read().strip() or 'unknown'
            raise ValueError(f'iface {iface} は instance {owner} が使っている') from None
        lock.seek(0)
        lock.truncate()
        lock.write(Path(config_path).stem + '\n')
        lock.flush()
        stopping = False
        def stop(_signum, _frame):
            nonlocal stopping
            stopping = True
        previous = {sig: signal.signal(sig, stop) for sig in (signal.SIGTERM, signal.SIGINT)}
        children = []
        try:
            cmds = commands(config, config_path)
            cmds[0].extend(overrides)
            if config.get('midi'):
                return run_midi(cmds, lambda: stopping)
            for command in cmds:
                if stopping:
                    break
                children.append((command, subprocess.Popen(command), time.monotonic()))
            while not stopping:
                for index, (command, child, started) in enumerate(children):
                    if child.poll() is not None:
                        if time.monotonic() - started >= RESTART_MIN:
                            children[index] = (command, subprocess.Popen(command), time.monotonic())
                time.sleep(0.2)
        finally:
            for _, child, _ in reversed(children):
                if child.poll() is None:
                    child.terminate()
                    try:
                        child.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        child.kill()
                        child.wait()
            for sig, handler in previous.items():
                signal.signal(sig, handler)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--config', required=True)
    parser.add_argument('--lock-dir', default='/run/lock')
    parser.add_argument('--root', metavar='DIR')
    parser.add_argument('--allow-write', action='append', default=[], metavar='PATH')
    parser.add_argument('--iso', metavar='FILE')
    args = parser.parse_args()
    overrides = ['--root', args.root] if args.root else []
    for path in args.allow_write:
        overrides.extend(['--allow-write', path])
    if args.iso:
        overrides.extend(['--iso', args.iso])
    try:
        config = load_config(args.config)
        return run(config, os.path.abspath(args.config), args.lock_dir, overrides)
    except (OSError, ValueError) as exc:
        print('host-agent-service: ' + str(exc), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
