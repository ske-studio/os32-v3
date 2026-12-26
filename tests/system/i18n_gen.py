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
        (base / "ja.po").write_text(target)

        external = root / "external"
        po = external / "assets/i18n"
        po.mkdir(parents=True)
        (external / "main.c").write_text("os32_msg(M_OTHER);")
        original = source.replace("common", "app:tool").replace("test", "other")
        translation = original.replace("%s %d", "%2$d %1$s")
        (po / "en.po").write_text(original)
        (po / "ja.po").write_text(translation)

        def generate_tree(tree, option, path):
            return subprocess.run([sys.executable, "tools/gen_messages.py", "--root", tree,
                                   "--out", tree, option, path], capture_output=True)

        def combined():
            return generate_tree(root, "--also", external)

        if combined().returncode or generate_tree(external, "--common", base).returncode:
            raise Failure("valid external catalogue rejected")
        with sqlite3.connect(root / "messages.db") as db:
            if db.execute("SELECT text FROM messages WHERE scope='app:tool'").fetchall() != [("%2$d %1$s",)]:
                raise Failure("external translation missing")
        if ((root / "gen/i18n/msg_tool.h").exists() or (external / "messages.db").exists()
                or not (external / "gen/i18n/msg_tool.h").exists()
                or not (external / "gen/i18n/msg_common.h").exists()):
            raise Failure("wrong external outputs")
        outputs = [root / "messages.db", root / "gen/i18n/msg_common.h"]
        times = [p.stat().st_mtime_ns for p in outputs]
        if combined().returncode or times != [p.stat().st_mtime_ns for p in outputs]:
            raise Failure("unchanged catalogue rewritten")
        (base / "en.po").write_text(source + original)
        if not combined().returncode:
            raise Failure("duplicate external message accepted")
        (base / "en.po").write_text(source)
        (po / "ja.po").write_text(translation.replace("$s", "$d"))
        if not combined().returncode:
            raise Failure("external argument mismatch accepted")
        (po / "ja.po").unlink()
        if b"os32-userland is out of date" not in combined().stderr:
            raise Failure("missing external catalogue diagnostic")


if __name__ == "__main__":
    main(lambda config: None, verify)
