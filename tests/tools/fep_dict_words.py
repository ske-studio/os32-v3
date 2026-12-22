"""Build the distributed dictionary twice and query the actual output."""
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tools.fep_to_sqlite import DEFAULT_INPUT, load_mozc


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        outputs = []
        for i in range(2):
            path = Path(folder) / f"{i}.db"
            subprocess.run([sys.executable, "-B", "tools/fep_to_sqlite.py", "-o", path], check=True)
            db = sqlite3.connect(path)
            meta = dict(db.execute("SELECT key,value FROM meta"))
            if meta["dict_id"] != "mozc-oss" or meta["cost_scale"] != "mozc-raw-kana-v1":
                raise Failure("dictionary metadata")
            count = db.execute("SELECT count(*) FROM dict").fetchone()[0]
            if count < 250000 or count != int(meta["entry_count"]):
                raise Failure("dictionary size")
            if db.execute("SELECT 1 FROM dict GROUP BY yomi,kanji HAVING count(*)>1").fetchone():
                raise Failure("duplicate word")
            for y, k in (("きょう", "今日"), ("わたし", "私"), ("とうきょう", "東京"),
                         ("にほん", "日本"), ("たべる", "食べる"), ("ぱそこん", "パソコン"),
                         ("えん", "円"), ("いい", "良い"), ("うち", "家")):
                first = db.execute("SELECT kanji FROM dict WHERE yomi=? ORDER BY cost,kanji LIMIT 1",
                                   (y,)).fetchone()
                if first != (k,):
                    raise Failure(f"first candidate {y}: {first}")
            db.close()
            outputs.append((meta["checksum"], path.read_bytes()))
        if outputs[0] != outputs[1]:
            raise Failure("dictionary reproducibility")
        rows = load_mozc(DEFAULT_INPUT, "M")
        if rows != sorted(rows):
            raise Failure("dictionary insertion order")


if __name__ == "__main__":
    main(lambda config: None, verify)
