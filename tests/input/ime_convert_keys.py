"""Check conversion and byte delivery at both FEP input paths."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def write_feed(tmp):
    source = Path("sys/kern/ime/ime.c").read_text()

    def function(text, signature):
        start = text.index(signature + "\n{")
        return text[start:text.index("\n}", start) + 2]

    functions = ["static void kkc_enable(void)", "void ime_toggle(void)", "void ime_set_mode(int mode)",
                 "void ime_cancel_input(void)", "int ime_feed_key(int keydata)"]
    (tmp / "feed.inc").write_text("\n".join(function(source, sig) for sig in functions))


def probe(source):
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        write_feed(tmp)
        exe = tmp / "probe"
        subprocess.run([Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc",
                        "-Os", "-ffunction-sections", "-Wl,--gc-sections", "-ffreestanding", "-nostdlib", "-static", "-D__cdecl=",
                        "-I.", "-I" + folder, "-Isys/include", "-Isdk/include/os32",
                        "-Isys/fs", "-Isys/kern", "-Isys/kern/ime", "-Ilib", "-Isys/arch/x86",
                        source,
                        "tests/support/fixtures/input_policy/entry.S",
                        "sys/kern/ime/ime_romkana.c", "sys/kern/kstring_c.c",
                        "lib/utf8.c", "-o", exe], check=True)
        result = subprocess.run(["qemu-i386", exe], timeout=10)
        if result.returncode:
            raise Failure(f"IME conversion mismatch (probe {result.returncode})")


def verify(config):
    probe("tests/support/fixtures/ime_convert_keys/keys.c")
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        # Exercise the WM collector with the same 44 halfwidth characters.
        wm = Path("userland/gshell/src/fep.rs").read_text()
        cap = wm.index("const COMMIT_MAX:")
        start = wm.index("fn collect_kernel_commit()")
        collector = wm[start:wm.index("\n}", wm.index("fn push_commit(")) + 2]
        rust = tmp / "collector.rs"
        rust.write_text(wm[cap:wm.index(";", cap) + 1] + collector + """
struct Buffer {
    commit: [u8; COMMIT_MAX],
    commit_len: usize,
    input: std::vec::IntoIter<u8>,
}
static mut BUFFER: Option<Buffer> = None;
fn state() -> &'static mut Buffer {
    unsafe { (*std::ptr::addr_of_mut!(BUFFER)).as_mut().unwrap() }
}
fn feed_kernel(_: i32) -> Option<i32> { state().input.next().map(i32::from) }
fn main() {
    let text = "ｶﾞ".repeat(22);
    unsafe {
        BUFFER = Some(Buffer { commit: [0; COMMIT_MAX], commit_len: 0,
                               input: text.as_bytes().to_vec().into_iter() });
    }
    let first = feed_kernel(0).unwrap();
    push_commit(first as u8);
    collect_kernel_commit();
    let f = state();
    assert_eq!(&f.commit[..f.commit_len], text.as_bytes());
}
""")
        subprocess.run(["rustc", rust, "-o", tmp / "collector"], check=True)
        if subprocess.run([tmp / "collector"], timeout=10).returncode:
            raise Failure("WM commit truncated")


if __name__ == "__main__":
    main(lambda config: None, verify)
