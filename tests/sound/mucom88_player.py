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
        core = out / "opna.so"
        run("rustc", "--edition=2021", "--crate-type=cdylib", "-Cpanic=abort", "-O",
            "lib/os32_opna/src/lib.rs", "-o", core)
        run(*flags, "-Wl,--export-dynamic-symbol=synth_panic", "-Wl,--gc-sections", "-Wl,--wrap=mucom_next,--wrap=mucom_finished,--wrap=mucom_stop", "-Wl,--wrap=open,--wrap=sndl_adpcm_write,--wrap=sndl_sync_write,--wrap=sndl_clock_render,--wrap=sndl_clock_begin,--wrap=sndl_clock_submit,--wrap=opna_rhythm", "-ffunction-sections", "-I.",
            "userland/lib/snd/fmvoice.c", fixtures/"player_host.c", out/"input.o", out/"play.o",
            out/"release/libmucom88.a", core, "-o", player)
        parent = out/"mucom"
        run(*flags, "-DMUCOM_COMMAND", "-Dmain=command_main",
            "-c", cli/"compile.c", "-o", out/"command.o")
        run(*flags, "-Wl,--gc-sections", fixtures/"host_command.c", out/"command.o",
            out/"release/libmucom88.a", "-o", parent)
        path = 'my "song".mub'
        for env, code, message in [({}, 7, ""), ({"ABORTED":"1"}, 130, ""),
                                   ({"FAULT":"1"}, 139, "mucom: player faulted"),
                                   ({"INVALID":"1"}, 1, "mucom: player launch failed"), ({"NO_SOUND":"1"}, 1, "mucom: sound component unavailable"),
                                   ({"NO_SOUND":"1","NO_PLAYER":"1"}, 1, "mucom: sound component unavailable"),
                                   ({"LOAD_FAILED":"1","NO_PLAYER":"1"}, 1, "mucom: player launch failed")]:
            child = subprocess.run([parent, "play", path], text=True, capture_output=True,
                                   env={**os.environ, **env})
            if (child.returncode != code or child.stderr.strip() != message or
                child.stdout.strip() != ('' if 'NO_SOUND' in env else r'/bin/mucomplay.bin "my \"song\".mub"')):
                raise Failure("child result or path")
        for song in [Path("lib/mucom88/sampl3.muc"), fixtures/"reference/sampl3.mub"]:
            lines = subprocess.check_output([player, song, "20"], text=True, timeout=15).splitlines()
            if lines[-1] != "abort" or "sampl3.muc / Copyright(C) by Yuzo Koshiro" not in lines:
                raise Failure("Esc or sample credit")
        rhythm_dir = out/"rhythm"
        run(sys.executable, "tools/mucom_rhythm.py", rhythm_dir)
        drums = ["2608_" + key + ".WAV" for key in ("BD", "SD", "TOP", "HH", "TOM", "RIM")]
        env = {**os.environ, "RHYTHM_FIXTURE": str(rhythm_dir), "EMPTY_WINDOW": "1"}
        song = Path("lib/mucom88/sampl1.muc")
        for rhythm_song in (song, fixtures/"reference/sampl1.mub"):
            disabled = subprocess.run([player, rhythm_song, "20"], env={**env, "FM_NONE":"1"},
                                      capture_output=True, text=True, timeout=15)
            if (disabled.returncode, disabled.stdout, disabled.stderr) != (
                    1, "", "mucom: sound component unavailable\n"):
                raise Failure("disabled FM diagnostic")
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
        fast = out / "fast.mub"
        song_data = bytearray((fixtures / "reference/sampl3.mub").read_bytes())
        song_data[int.from_bytes(song_data[4:8], "little")+5] = 255
        fast.write_bytes(song_data)
        for hz in (44100, 22050):
            boundary = 12544 if hz == 44100 else 43520
            result = subprocess.check_output([player, fast, "15000", str(hz)], text=True,
                env={**env, "SAMPLE_LIMIT":str(boundary)}, timeout=10).splitlines()
            beats = [int(r.split()[1]) for r in result if r.endswith(" 0 39 56")]
            if len(beats) < 20 or any(sample != (n * 2304 * 44100 + 7987199) // 7987200
                                      for n, sample in enumerate(beats, 1)):
                raise Failure("sub-buffer Timer B")
            # Inspect event order when the B boundary also fills a buffer.
            if (f"submitted at {boundary}" not in result or
                result.index(f"row {boundary} 0 39 56") > result.index(f"submitted at {boundary}")):
                raise Failure(f"last sample beat {hz}: {result[-35:]}")
            if "submit 256" not in result or result[-1] != "abort":
                raise Failure("fixed buffer or escape")
        eos = subprocess.check_output([player, fast, "100"], text=True, env={**env, "EOS_ONLY":"1"})
        if " 0 39 56\n" in eos or "submit 256" not in eos:
            raise Failure("EOS-only IRQ advanced driver")
        for number in range(1, 4):
            song = fixtures / f"reference/sampl{number}.mub"
            reference = list(struct.iter_unpack("<IBBB", (fixtures/f"reference/sampl{number}.rows").read_bytes()))
            result = subprocess.check_output([player, song, "0"], text=True, timeout=90,
                env={**env, "ROW_LIMIT": str(len(reference))}).splitlines()
            rows = [tuple(map(int, line.split()[1:])) for line in result if line.startswith("row ")]
            if [r[1:] for r in rows[:len(reference)]] != [r[1:] for r in reference]:
                i = next((i for i,(r,e) in enumerate(zip(rows, reference)) if r[1:] != e[1:]), min(len(rows), len(reference)))
                raise Failure(f"sampl1 rhythm and PCM rows song={number} i={i} got={rows[i:i+1]} expected={reference[i:i+1]}")
            if number == 1:
                sizes = [f"sample {i} {((rhythm_dir/d).stat().st_size-44)//2}" for i,d in enumerate(drums)]
                if [s for s in result if s.startswith("sample ")] != sizes:
                    raise Failure("rhythm channel order")
            # Independent crystal deadlines. B phase is free-running at /144.
            due = mode = nb = tick = 0
            sample = 0
            for (actual, bank, reg, val), (t, *_) in zip(rows, reference):
                if t != tick:
                    sample = (due * 44100 + 7987199) // 7987200
                    due += 2304 * (256 - nb)
                    tick = t
                if actual != sample:
                    raise Failure("Timer B reload order")
                if bank == 0 and reg == 38:
                    nb = val
                if bank == 0 and reg == 39:
                    if val & 2 and not mode & 2:
                        cycles = sample * 7987200 // 44100
                        due = (cycles // 2304 + 256 - nb) * 2304
                    mode = val
        timing = fixtures / "reference/timing.mub"
        for fault in ("RENDER_IO", "COMMIT_IO", "FULL"):
            proc = subprocess.run([player, timing, "10" if fault == "FULL" else "0"], text=True,
                capture_output=True, timeout=10, env={**env, fault:"1"})
            if "abort" not in proc.stdout.splitlines() or proc.returncode != (0 if fault == "FULL" else 1):
                raise Failure("frame I/O abort")
            if fault == "FULL" and "yields 0" in proc.stdout:
                raise Failure("FULL did not yield")
        for mode, last in (("stop", 1), ("end", 1), ("restart", 2)):
            proc = subprocess.run([player, timing, "400"], text=True, capture_output=True,
                timeout=10, env={**env, "HW_CLOCK":"1", "TIMER_CASE":mode})
            result = proc.stdout.splitlines()
            stops = [line for line in result if line.endswith(" 0 39 0")]
            if proc.returncode or len(stops) != last or "unexpected tick" in result or result[-2:] != ["stop", "hw close"]:
                raise Failure("HW Timer B stop sequence")
        hw_lines = subprocess.check_output([player, timing, "800000"], text=True,
            env={**env, "HW_CLOCK":"1","FINE_CLOCK":"1"}).splitlines()
        beats = [int(line.split()[1]) for line in hw_lines if line.endswith(" 0 39 56")]
        clocks = 0
        for tick in range(1, 40):
            clocks += 2304 * (256 - (180 if 3 <= tick <= 32 else 210))
            due = clocks * 1000000 // 7987200
            if beats[tick-1] != due:
                raise Failure("HW Timer B deadline")
        finite = out/"finite.muc"
        finite.write_text("A @1 v12 o4 l4 cde\n")
        (out/"voice.dat").write_bytes(Path("lib/mucom88/voice.dat").read_bytes())
        direct = out/"direct.muc"
        direct.write_text("A @1 v12 o4 l4 c y16,1 d\n")
        lines = subprocess.check_output([player, direct, "0"], env={**os.environ, "RHYTHM_FIXTURE":str(rhythm_dir)}, text=True).splitlines()
        if not any(line.startswith("sample ") for line in lines) or not any(line.endswith(" 0 16 1") for line in lines):
            raise Failure("direct rhythm capability")
        for hz in (44100, 22050):
            result = subprocess.check_output([player, finite, "0", str(hz)], text=True, timeout=15).splitlines()
            submitted = [int(r.split()[1]) for r in result if r.startswith("submit ")]
            rows = [tuple(map(int,r.split()[1:])) for r in result if r.startswith("row ")]
            last = rows[-1][0]
            silence = [(0,40,ch) for ch in range(7)] + [(0,reg,0) for reg in range(8,11)]
            if ([r[1:] for r in rows[-10:]] != silence or result[-1] != "drain" or
                sum(submitted) != (last * hz + 44099) // 44100 or
                any(n != 256 for n in submitted[:-1]) or not 0 < submitted[-1] <= 256):
                raise Failure("natural end")
        failed = subprocess.run([player, finite, "0"], text=True, capture_output=True,
                                timeout=15, env={**os.environ, "DRAIN_IO":"1"})
        if failed.returncode != 1 or failed.stdout.splitlines()[-2:] != [
                "drain io", "mucom: playback failed"]:
            raise Failure("drain I/O abort")


if __name__ == "__main__":
    main(lambda config: None, verify)
