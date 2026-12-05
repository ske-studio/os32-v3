"""Observe resize response, callbacks and layout across full and short POLLs."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fixtures.gfx2.poll_order import A, B, Event, ResizePeer
from tests.support.media import Failure, main


def verify(config):
    for capacity in (4, 2):
        peer = ResizePeer()
        delivered = peer.poll(capacity)
        if peer.responses != [(19, 1, B)] or peer.surface != B:
            raise Failure("resize response and surface")
        if peer.committed_size != (B.width, B.height):
            raise Failure("resize response committed size")
        if capacity == 2:
            delivered.extend(peer.poll(2))
        events = [entry[0] for entry in delivered]
        if Event(1, "configure", A) in events:
            raise Failure("old configure delivered")
        if Event(1, "paint", A) in events:
            raise Failure("old paint delivered")
        if events != [Event(2, "input", None)]:
            raise Failure("other window delivery")
        layout = (B.width, B.height)
        if peer.poll(2) != [(Event(1, kind, B), B, layout)
                            for kind in ("configure", "paint")]:
            raise Failure("new configure before full paint")


if __name__ == "__main__":
    main(lambda config: None, verify)
