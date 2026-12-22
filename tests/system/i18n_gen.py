"""Check the compiled catalogue and validation against small PO inputs."""
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        base = root / "assets/i18n"
        base.mkdir(parents=True)
        (root / "userland").mkdir()
        (root / "userland/main.c").write_text("os32_msg(M_TEST);")
        source = '#. max-cols: 12\nmsgctxt "common"\nmsgid "test"\nmsgstr "%s %d"\n'
        target = source.replace("%s %d", "%2$d %1$s")
        (base / "en.po").write_text(source)

        def generate(po):
            (base / "ja.po").write_text(po)
            return subprocess.run([sys.executable, "tools/gen_messages.py", "--root", root,
                                   "--out", root], capture_output=True).returncode

        if generate(target):
            raise Failure("valid translation rejected")
        number = zlib.crc32(b"test")
        header = (root / "gen/i18n/msg_common.h").read_text()
        with sqlite3.connect(root / "messages.db") as db:
            rows = db.execute("SELECT * FROM messages").fetchall()
        if rows != [("ja", "common", number, "test", "%2$d %1$s")] or (
                f'#define M_TEST 0x{number:08X}UL, "%s %d"' not in header):
            raise Failure("wrong catalogue")
        for bad in (target + target, target.replace("$s", "$d"), source,
                    target.replace("%2", "😀%2"), target.replace("%2", "長過ぎる%2"),
                    target.replace("msgstr", "msgid_plural")):
            if not generate(bad):
                raise Failure("invalid translation accepted")


if __name__ == "__main__":
    main(lambda config: None, verify)
