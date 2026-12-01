"""Check the guest IPL's basic-bank register program after assembly."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        image = Path(folder) / "fmscore.img"
        subprocess.run(["nasm", "-f", "bin", "userland/diag/soft86_score.asm",
                        "-o", image], check=True)
        program = image.read_bytes()
    def fail(message, start, end):
        raise Failure(f"{message} (offset {start:#06x}: {program[start:end].hex(' ')})")

    size = 77 * 2 * 8 * 1024
    if len(program) != size:
        fail(f"invalid IPL geometry: {len(program)} bytes, expected {size}",
             max(0, min(size, len(program)) - 16), min(size, len(program)) + 16)
    for offset, value in enumerate(program[1024:], 1024):
        if value:
            fail("invalid IPL geometry: nonzero padding", offset - 8, offset + 8)
    program = program[:1024]
    tone = bytes.fromhex("30 01 40 0c 50 1f 80 0f b0 07 b4 80 a4 22 a0 69 28 10")
    if program.count(tone) != 1:
        fail("missing left tone or duplicate tone", 0, len(program.rstrip(b"\0")))
    end = program.index(tone)
    # Use the decoder only for instruction boundaries. Compare the image bytes.
    listing = subprocess.check_output(["ndisasm", "-b16", "-"], input=program[:end])
    offsets = [int(line.split()[0], 16) for line in listing.splitlines()]
    instructions = {a: program[a:b] for a, b in zip(offsets, offsets[1:] + [end])}

    def locate(patterns, message, start, stop):
        for address in offsets:
            if start <= address < stop:
                for pattern in patterns:
                    if program.startswith(pattern, address, stop):
                        return address
        fail(message, start, stop)

    hlt = locate([b"\xf4"], "missing foreground HLT", 0, end)
    # MOV [0050],imm16 followed by MOV [0052],CS.
    for address, ins in instructions.items():
        if (address < hlt and ins.startswith(bytes.fromhex("c7 06 50 00"))
                and instructions.get(address + len(ins)) == bytes.fromhex("8c 0e 52 00")):
            handler = int.from_bytes(ins[4:], "little")
            break
    else:
        fail("invalid INT 14h vector (expected writes to 0050 and 0052)", 0, hlt)
    if handler not in instructions or not program.startswith(b"\x50\x52", handler):
        fail(f"invalid INT 14h handler at {handler:#06x} (expected push ax, push dx)",
             handler if handler < end else address, handler + 16 if handler < end else address + 10)
    iret = locate([b"\xcf"], "missing INT 14h IRET", handler, end)
    locate([bytes.fromhex("b0 20 e6 08 e6 00")], "missing slave/master EOI", handler, iret)

    # MOV DX,0188 / OUT / INC DX twice / MOV AL,AH (either encoding) / OUT / RET.
    opna = locate([bytes.fromhex(f"ba 88 01 ee 42 42 {move} ee c3")
                   for move in ("88 e0", "8a c4")], "missing OPNA port writes", 0, end)

    def fm_writes(values, start, stop, message):
        for address in offsets:
            if not start <= address < stop:
                continue
            cursor = address
            for value in values:
                if instructions.get(cursor) != b"\xb8" + value.to_bytes(2, "little"):
                    break
                call = instructions.get(cursor + 3, b"")
                if len(call) != 3 or call[0] != 0xe8:
                    break
                cursor += 6
                if cursor > stop or cursor + int.from_bytes(call[1:], "little", signed=True) != opna:
                    break
            else:
                return
        fail(message, start, stop)

    for value in (0x0229, 0xdd26, 0x0a27):
        fm_writes([value], 0, hlt, f"missing FM write {value:04x}")
    for value in (0xd626, 0x2a27, 0x2027):
        fm_writes([value], handler, iret, f"missing FM write {value:04x}")
    fm_writes([0x3027, 0x0029, 0x0028], 0, hlt, "missing shutdown FM writes")


if __name__ == "__main__":
    main(lambda config: None, verify)
