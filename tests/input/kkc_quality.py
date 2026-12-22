"""配布表の全升と、学習前の文節末尾・第一候補の回帰。"""
from itertools import accumulate
import lzma
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main

DATA = Path("tests/support/fixtures/kkc_quality")


def cases():
    for name, count in (("gold", 45), ("gold2", 50), ("gold_new", 120),
                        ("words", 30), ("fragments", 30)):
        lines = [s for s in (DATA / (name + ".txt")).read_text().splitlines()
                 if s and not s.startswith("#")]
        if len(lines) != count:
            raise Failure(f"{name}: expected {count} cases, got {len(lines)}")
        for line in lines:
            parts = ["".join(w.partition(":")[0] for w in b.split("+")) for b in line.split()]
            yield name, "".join(parts), set(accumulate(map(len, parts[:-1])))


def convert(root, rows):
    subprocess.run([sys.executable, "-B", "tools/kkc_build.py", "-o",
                    root / "dic", root / "con"], check=True)
    with lzma.open("assets/mozc/connection_single_column.txt.xz") as src, (root / "costs").open("wb") as dst:
        shutil.copyfileobj(src, dst)
    (root / "readings").write_text("".join(y + "\n" for _, y, _ in rows))
    shutil.copytree("lib/os32_kkc/src", root / "src")
    shutil.copyfile(DATA / "quality.rs", root / "src/tests.rs")
    subprocess.run(["rustc", "--edition=2021", "--test", "-O", root / "src/lib.rs",
                    "-o", root / "probe"], check=True)
    subprocess.run([root / "probe"], cwd=root, check=True)
    return (root / "actual").read_text().splitlines()


def verify(config):
    rows = list(cases())
    with tempfile.TemporaryDirectory() as folder:
        actual = convert(Path(folder), rows)
    expected = (DATA / "expect.txt").read_text().splitlines()
    totals = {}
    changes = []
    for (name, y, gold), got, want in zip(rows, actual, expected, strict=True):
        cuts = {int(s.partition(":")[0]) for s in got.split("\t")[1:-1]}
        counts = totals.setdefault(name, [0, 0])
        counts[0] += len(cuts - gold)
        counts[1] += len(gold - cuts)
        if got != want:
            changes.append(f"{name} {y}: {want} -> {got}")
    for name, (extra, missing) in totals.items():
        print(f"{name}: 余分な切れ目 {extra} / 足りない切れ目 {missing}")
    if changes:
        raise Failure("\n".join(changes))


if __name__ == "__main__":
    main(lambda config: None, verify)
