"""Append-only evidence for a single controller run."""
import base64
from datetime import datetime, timezone
import json


class Journal:
    def __init__(self, path):
        self.file = open(path, "x", encoding="utf-8")
        self.events = []

    def record(self, session, rid, kind, raw=None, **fields):
        event = dict(seq=len(self.events)+1, utc=datetime.now(timezone.utc).isoformat(),
                     session=session, id=rid, kind=kind, **fields)
        if raw is not None:
            event["raw"] = base64.b64encode(raw).decode("ascii")
        self.file.write(json.dumps(event, ensure_ascii=False) + "\n")
        self.file.flush()
        self.events.append(event)
        return event["seq"]
