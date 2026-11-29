"""Exercise the PC-98 player with a short-write sndl sink and reference ticks."""
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    sys.path.insert(0, str(Path("tools").resolve()))
    from mkpkg import load_plan, plan_packages
    packages, _ = plan_packages(load_plan("build/packages.yaml"), ".")
    normal = next(dict(files) for name, _, files in packages if name == "normal")
    paths = ["/bin/mucom.bin", "/bin/mucomplay.bin"]
    paths += ["/sys/share/mucom88/"+n for n in ("voice.dat","sampl1.muc","sampl2.muc","sampl3.muc")]
    paths += ["/sys/licenses/mucom88/"+n for n in ("license.txt","readme.txt","README.OS32")]
    if set(paths) - normal.keys():
        raise Failure("PC-98 package contents")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        run("cargo", "rustc", "--release", "--locked", "--features", "guest",
            "--manifest-path", "lib/mucom88/Cargo.toml", "--target-dir", out, "--crate-type", "staticlib")
        flags = ["cc", "-Wno-attributes", "-Isdk/include", "-Isdk/include/os32"]
        cli = Path("userland/cmds/mucom")
        fixtures = Path("tests/support/fixtures/mucom88")
        run(*flags, "-DMUCOM_PLAYER", "-DMUCOM_COMMAND", "-c", cli/"compile.c", "-o", out/"input.o")
        run(*flags, "-DMUCOM_PLAYER", "-Dmain=player_main", "-c", cli/"play.c", "-o", out/"play.o")
        player = out/"player"
        run(*flags, "-Wl,--gc-sections", "-Wl,--wrap=mucom_next,--wrap=mucom_finished,--wrap=mucom_stop", "-Wl,--wrap=open,--wrap=sndl_adpcm_write,--wrap=sndl_frame_write,--wrap=sndl_frame_window,--wrap=sndl_frame_commit", "-ffunction-sections", "-I.",
            "userland/lib/snd/fmvoice.c", fixtures/"player_host.c", out/"input.o", out/"play.o",
            out/"release/libmucom88.a", "-o", player)
        parent = out/"mucom"
        run(*flags, "-DMUCOM_COMMAND", "-Dmain=command_main",
            "-c", cli/"compile.c", "-o", out/"command.o")
        run(*flags, "-Wl,--gc-sections", fixtures/"host_command.c", out/"command.o",
            out/"release/libmucom88.a", "-o", parent)
        path = 'my "song".mub'
        for env, code, message in [({}, 7, ""), ({"ABORTED":"1"}, 130, ""),
                                   ({"FAULT":"1"}, 139, "mucom: player faulted"),
                                   ({"INVALID":"1"}, 1, "mucom: player launch failed"), ({"LOAD_FAILED":"1"}, 1, "mucom: sound component unavailable"),
                                   ({"LOAD_FAILED":"1","NO_PLAYER":"1"}, 1, "mucom: player launch failed")]:
            child = subprocess.run([parent, "play", path], text=True, capture_output=True,
                                   env={**os.environ, **env})
            if (child.returncode != code or child.stderr.strip() != message or
                child.stdout.strip() != r'/bin/mucomplay.bin "my \"song\".mub"'):
                raise Failure("child result or path")
        for song in [Path("lib/mucom88/sampl3.muc"), fixtures/"reference/sampl3.mub"]:
            lines = subprocess.check_output([player, song, "20"], text=True, timeout=15).splitlines()
            if lines[-1] != "abort" or "sampl3.muc / Copyright(C) by Yuzo Koshiro" not in lines:
                raise Failure("Esc or sample credit")
            expected = []
            for tick, bank, reg, val in struct.iter_unpack("<IBBB", (fixtures/"reference/sampl3.rows").read_bytes()):
                frame = tick * 1152 * (256-197) * 44100 // 7987200
                if frame >= 19*512:
                    break
                expected.append(f"row {frame} {bank} {reg} {val}")
            if [line for line in lines if line.startswith("row ")] != expected:
                raise Failure("sample register frames")
        rhythm_dir = out/"rhythm"
        run(sys.executable, "tools/mucom_rhythm.py", rhythm_dir)
        drums = ["2608_" + key + ".WAV" for key in ("BD", "SD", "TOP", "HH", "TOM", "RIM")]
        env = {**os.environ, "RHYTHM_FIXTURE": str(rhythm_dir), "EMPTY_WINDOW": "1"}
        song = Path("lib/mucom88/sampl1.muc")
        hw = subprocess.run([player, song, "20"], env={**env, "HW_CLOCK":"1",
                            "RHYTHM_FIXTURE":str(out)}, capture_output=True, text=True)
        if hw.returncode != 1 or "mucom: hardware lacks ADPCM RAM" not in hw.stdout:
            raise Failure("HW capability diagnostic")
        for fault in ("LOST", "WRONG_BACKEND", "NO_TIMER"):
            proc = subprocess.run([player, song, "20"], env={**env, fault:"1", "EXPECT_PREFER":"1"},
                                  capture_output=True, text=True)
            if proc.returncode != 1 or "sound backend lacks required capabilities" not in proc.stdout:
                raise Failure("acquired capabilities")
        for drum in drums:
            wav = rhythm_dir/drum
            guest = "/sys/share/mucom88/rhythm/" + drum
            original = wav.read_bytes()
            if original != (Path("lib/mucom88/rhythm")/drum).read_bytes() or guest not in normal:
                raise Failure("rhythm package bytes")
            wav.unlink()
            for fault in ("missing rhythm sample", "invalid rhythm WAV"):
                proc = subprocess.run([player, song, "20"], env=env, capture_output=True, text=True)
                if proc.returncode != 1 or f"mucom: {fault}: {guest}" not in proc.stdout.splitlines():
                    raise Failure("rhythm file diagnostic")
                wav.write_bytes(original[:22] + b"\x02\x00" + original[24:])
            wav.write_bytes(original)
        cancelled = subprocess.check_output([player, song, "2"], env=env, text=True).splitlines()
        if "abort" not in cancelled or any(line.startswith(("row ", "commit ")) for line in cancelled):
            raise Failure("Esc during ADPCM upload")
        lines = subprocess.check_output([player, song, "140"], env=env, text=True).splitlines()
        sizes = [f"sample {i} {((rhythm_dir/d).stat().st_size-44)//2}" for i, d in enumerate(drums)]
        if [s for s in lines if s.startswith("sample ")] != sizes:
            raise Failure("rhythm channel order")
        actual = [tuple(map(int,s.split()[2:])) for s in lines if s.startswith("row ")]
        reference = list(struct.iter_unpack("<IBBB", (fixtures/"reference/sampl1.rows").read_bytes()))
        if (not any(b == 1 and r == 0 and v & 128 for b,r,v in actual) or
            not any(b == 0 and r == 16 and 0 < v < 64 for b,r,v in actual) or
            actual != [row[1:] for row in reference[:len(actual)]]):
            raise Failure("sampl1 rhythm and PCM rows")
        # The timing reference writes B=180 on tick 1, then B=210 on tick 31.
        # Each write follows the restart on that tick. The new period is
        # latched by the next restart, one interval later.
        lines = subprocess.check_output([player, fixtures/"reference/timing.mub", "45"],
                                        text=True, timeout=15).splitlines()
        beats = [int(line.split()[1]) for line in lines if line.endswith(" 0 39 56")]
        clocks = 0
        for tick in range(1, 40):
            clocks += 1152 * (256 - (180 if 3 <= tick <= 32 else 210))
            if beats[tick-1] != clocks * 44100 // 7987200:
                raise Failure("Timer B reload order")
        # The first window has no capacity. No write or commit is legal there.
        timing = fixtures/"reference/timing.mub"
        due = 1152 * (256 - 210) * 44100
        tick1, tick2 = due // 7987200, 2 * due // 7987200
        start = ["row 0 0 38 210", "row 0 0 39 2", f"row {tick1} 0 39 0"]
        for mode, tail in [
            ("stop", ["commit 512", "commit 1024", "commit 1536", "abort"]),
            ("end", ["stop", f"commit {tick1+1}", "drain pending", "drain"]),
            ("restart", [f"row {tick1} 0 39 2", "commit 512", f"row {tick2} 0 39 0",
                         "stop", f"commit {tick2+1}", "drain pending", "drain"]),
        ]:
            proc = subprocess.run([player, timing, "4"], env={**os.environ, "TIMER_CASE":mode},
                                  capture_output=True, text=True, timeout=15)
            events = [s for s in proc.stdout.splitlines()
                      if s.startswith(("row ", "commit ", "stop", "drain", "abort", "unexpected"))]
            if proc.returncode or events != start + tail:
                raise Failure("Timer B stop sequence")
        for fault, expected in [
            ("WINDOW_IO", ["window io"]),
            ("SHORT_IO", ["commit 512", "accepted prefix 3", "window io"]),
            ("COMMIT_IO", ["commit 512", "commit io"]),
        ]:
            proc = subprocess.run([player, timing, "5"], env={**os.environ, fault:"1"},
                                  capture_output=True, text=True, timeout=15)
            lines = proc.stdout.splitlines()
            events = [s for s in lines if s.startswith(("window io", "commit ", "accepted ", "abort", "drain"))]
            if (proc.returncode != 1 or events != expected + ["abort"] or
                lines[-3:] != [expected[-1], "abort", "mucom: playback failed"]):
                raise Failure("frame I/O abort")
        for hw, hz in [(False, 22050), (True, 1000000)]:
            env = {**os.environ, "EMPTY_WINDOW": "1", "COUNT_YIELDS": "1"}
            if hw:
                env["HW_CLOCK"] = "1"
            lines = subprocess.check_output([player, timing, "2500" if hw else "45", str(hz)],
                                            text=True, env=env, timeout=15).splitlines()
            if not hw and "window_yields 1 drain_yields 1" not in lines:
                raise Failure("yield on empty window")
            beats = [int(line.split()[1]) for line in lines if line.endswith(" 0 39 56")]
            clocks = 0
            for tick in range(1, 24):
                clocks += 1152 * (256 - (180 if tick >= 3 else 210))
                due = clocks * hz // 7987200
                observed = ((due + 99) // 100) * 100 if hw else due
                if beats[tick-1] != observed:
                    raise Failure("Timer B deadline")
        finite = out/"finite.muc"
        finite.write_text("A @1 v12 o4 l4 cde\n")
        (out/"voice.dat").write_bytes(Path("lib/mucom88/voice.dat").read_bytes())
        direct = out/"direct.muc"
        direct.write_text("A @1 v12 o4 l4 c y16,1 d\n")
        lines = subprocess.check_output([player, direct, "0"], env={**os.environ, "RHYTHM_FIXTURE":str(rhythm_dir)}, text=True).splitlines()
        if not any(line.startswith("sample ") for line in lines) or not any(line.endswith(" 0 16 1") for line in lines):
            raise Failure("direct rhythm capability")
        for hz in (44100, 1):
            result = subprocess.check_output([player, finite, "0", str(hz)],
                                             text=True, timeout=15).splitlines()
            last = int(result[-4].split()[1])
            silence = [(40, ch) for ch in range(7)] + [(reg, 0) for reg in range(8, 11)]
            tail = [f"row {last} 0 {reg} {val}" for reg, val in silence]
            if result[-13:] != tail + [f"commit {last+1}", "drain pending", "drain"]:
                raise Failure("natural end")
            rows = [line.split() for line in result if line.startswith("row ")]
            if hz == 44100:
                reference_rows = [row[2:] for row in rows]
            else:
                beats = [row[1] for row in rows if row[2:] == ["0", "39", "56"]]
                if len(set(beats)) == len(beats) or [row[2:] for row in rows] != reference_rows:
                    raise Failure("same-frame FM writes")
            if not any(line.endswith(" 0 40 240") for line in result):
                raise Failure("finite FM key-on")
        failed = subprocess.run([player, finite, "0"], text=True, capture_output=True,
                                timeout=15, env={**os.environ, "DRAIN_IO":"1"})
        if failed.returncode != 1 or failed.stdout.splitlines()[-4:] != [
                "drain pending", "drain io", "abort", "mucom: playback failed"]:
            raise Failure("drain I/O abort")


if __name__ == "__main__":
    main(lambda config: None, verify)
