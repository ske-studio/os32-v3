"""Host peer for the first resize ordering fixture (D8 §5)."""
from collections import namedtuple

Surface = namedtuple("Surface", "sid width height")
Event = namedtuple("Event", "window kind surface")
A = Surface(12, 64, 32)
B = Surface(27, 80, 48)


class ResizePeer:
    def __init__(self):
        self.surface = A
        self.committed_size = (A.width, A.height)
        self.layout = (A.width, A.height)
        self.ring = [
            Event(1, "configure", A), Event(1, "proposal", B),
            Event(1, "paint", A), Event(2, "input", None),
        ]
        self.responses = []

    def resize(self, event):
        self.responses.append((19, event.window, event.surface))
        self.surface = event.surface
        self.committed_size = (event.surface.width, event.surface.height)
        configure = Event(event.window, "configure", self.surface)
        paint = Event(event.window, "paint", self.surface)
        self.ring.extend((configure, paint))
        return 0

    def poll(self, capacity):
        batch = self.ring[:capacity]
        del self.ring[:capacity]
        for event in batch:
            if event.kind == "proposal":
                assert self.resize(event) == 0
        delivered = []
        for event in batch:
            if event.kind == "proposal":
                continue
            if event.window == 1 and event.surface != self.surface:
                if event.kind in ("configure", "paint"):
                    continue
            if event.kind == "configure":
                self.layout = (event.surface.width, event.surface.height)
            delivered.append((event, self.surface, self.layout))
        return delivered
