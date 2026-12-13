"""Host-side independent notification sender (docs/design/tools/host_notify.md)."""
from collections import deque
import secrets
import struct

OP_NOTIFY = 11
DATA_MAX = 236
QUEUE_MAX = 64
WINDOW_MAX = 4
RETRANSMIT_SECONDS = 0.1
SILENCE_SECONDS = 2.5
ALIVE_SECONDS = 5.0


def new_generation():
    """Choose a nonzero boot identity, independent of service numbers."""
    return secrets.randbelow(0xffffffff) + 1


class Notification(bytes):
    """Wire payload and local delivery evidence for its submitter."""
    delivery = 'queued'
    alive = eligible = False

    def may_have_arrived(self):
        return self.delivery in ('sent', 'acked')


class Notify:
    def __init__(self, registry, generation):
        if not 0 < generation <= 0xffffffff:
            raise ValueError('generation must be a nonzero u32')
        self.registry = registry
        self.generation = generation
        self.dropped = 0
        self.reset()

    def reset(self):
        self.confirmed = None
        self.sess = None
        self.epoch = None
        for payload in getattr(self, 'pending', ()):
            payload.delivery = 'dropped'
        self.pending = deque()
        self.inflight = deque()
        self.next_seq = 1
        self.window = 0
        self.deadline = None
        self.next_alive = None
        self.silent = False
        self.progress = None
        self.acked = False

    def session(self, sess, epoch, now):
        self.reset()
        self.sess, self.epoch = sess, epoch
        self._alive()
        self.next_alive = now + ALIVE_SECONDS

    def hello_extension(self):
        return struct.pack('<IH', self.generation, self.registry.resolve('os32.alive'))

    def notify(self, name, kind, data):
        self.notify_number(self.registry.resolve(name), kind, data)

    def notify_number(self, service, kind, data):
        """Queue a notification for an explicitly numbered service."""
        data = bytes(data)
        if not 1 <= service <= 65534 or not 0 <= kind <= 65535 or len(data) > DATA_MAX:
            raise ValueError('invalid notification')
        payload = Notification(struct.pack('<IHHHH', self.generation, service, kind, len(data), 0) + data)
        if self.silent:
            payload.delivery = 'dropped'
            self.dropped += 1
            return payload
        if len(self.pending) + len(self.inflight) == QUEUE_MAX:
            self.dropped += 1
            if not self.pending:
                payload.delivery = 'dropped'
                return payload
            self.pending.popleft().delivery = 'dropped'
        self.pending.append(payload)
        return payload

    def _alive(self):
        payload = self.notify_number(self.registry.resolve('os32.alive'), 1,
                                     struct.pack('<I', self.generation))
        payload.alive = True

    def expire(self, now):
        if (not self.window or self.silent or
                self.confirmed is not None and now >= self.confirmed + 10):
            self.confirmed = None
            for _, payload in self.inflight:
                payload.eligible = False

    def ack(self, sess, epoch, ack, window, now=None):
        if (sess, epoch) != (self.sess, self.epoch) or self.sess is None:
            return
        # Acknowledgements beyond the last sent sequence cannot acknowledge data.
        if ack >= self.next_seq:
            return
        if now is not None:
            self.expire(now)
        self.acked = True
        if self.silent:
            self.silent = False
            self.deadline = 0
        while self.inflight and self.inflight[0][0] <= ack:
            _, payload = self.inflight.popleft()
            payload.delivery = 'acked'
            if payload.eligible and window > 0 and now is not None:
                self.confirmed = now
        self.window = min(max(window, 0), WINDOW_MAX)
        if now is not None:
            self.expire(now)
        if not self.inflight:
            self.deadline = None

    def tick(self, now):
        if self.sess is None:
            return []
        if self.acked:
            self.progress, self.acked = now, False
        if self.inflight and not self.silent and now - self.progress >= SILENCE_SECONDS:
            self.silent = True
            self.dropped += len(self.pending)
            for payload in self.pending:
                payload.delivery = 'dropped'
            self.pending.clear()
            self.deadline = now + SILENCE_SECONDS
        self.expire(now)
        if now >= self.next_alive:
            self._alive()
            self.next_alive = now + ALIVE_SECONDS
        if self.silent:
            if now < self.deadline:
                return []
            self.deadline = now + SILENCE_SECONDS
            return [(OP_NOTIFY, 0, seq, 0, 0, 0, payload)
                    for seq, payload in list(self.inflight)[:1]]
        frames = []
        if self.inflight and self.deadline is not None and now >= self.deadline:
            frames.extend((OP_NOTIFY, 0, seq, 0, 0, 0, payload)
                          for seq, payload in self.inflight)
            self.deadline = now + RETRANSMIT_SECONDS
        while self.pending and len(self.inflight) < self.window:
            payload = self.pending.popleft()
            payload.delivery = 'sent'
            payload.eligible = payload.alive
            seq = self.next_seq
            self.next_seq += 1
            if not self.inflight:
                self.progress = now
            self.inflight.append((seq, payload))
            frames.append((OP_NOTIFY, 0, seq, 0, 0, 0, payload))
            if self.deadline is None:
                self.deadline = now + RETRANSMIT_SECONDS
        return frames
