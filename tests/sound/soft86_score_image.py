"""Check the guest IPL's basic-bank register program after assembly."""
from pathlib import Path
import re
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
    if len(program) != 77*2*8*1024 or any(program[1024:]):
        raise Failure("invalid IPL geometry")
    program = program[:1024]
    # The IPL uses the left-only, single-carrier sndl_test patch.
    tone = bytes.fromhex("30 01 40 0c 50 1f 80 0f b0 07 b4 80 a4 22 a0 69 28 10")
    if program.count(tone) != 1:
        raise Failure("missing left tone")
    # Decode only code, up to the start of the instrument table.
    listing = subprocess.run(["ndisasm", "-b16", "-"], input=program[:program.index(tone)],
                             stdout=subprocess.PIPE, check=True).stdout.decode()
    instructions = {}
    for line in listing.splitlines():
        address, _, instruction = line.split(None, 2)
        instructions[int(address, 16)] = instruction
    code = list(instructions.values())

    def locate(sequence, message, body):
        for i in range(len(body) - len(sequence) + 1):
            if body[i:i + len(sequence)] == sequence:
                return i
        raise Failure(message)

    opna = locate(["mov dx,0x188", "out dx,al", "inc dx", "inc dx", "mov al,ah",
                   "out dx,al", "ret"], "missing OPNA port writes", code)
    call = f"call {list(instructions)[opna]:#x}"
    vector = next((i for i, ins in enumerate(code[:-1])
                   if re.fullmatch(r"mov word \[0x50\],0x[0-9a-f]+", ins)
                   and code[i + 1] == "mov word [0x52],cs"), None)
    if vector is None:
        raise Failure("invalid INT 14h vector")
    handler = int(code[vector].split(",")[1], 16)
    addresses = list(instructions)
    if handler not in instructions or code[addresses.index(handler):][:2] != ["push ax", "push dx"]:
        raise Failure("invalid INT 14h handler")
    isr = code[addresses.index(handler):]
    isr = isr[:isr.index("iret") + 1]
    locate(["mov al,0x20", "out byte 0x8,al", "out byte 0x0,al"],
           "missing slave/master EOI", isr)
    foreground = code[:code.index("hlt")]
    for value, body in ((0x0229, foreground), (0xdd26, foreground), (0x0a27, foreground),
                        (0xd626, isr), (0x2a27, isr), (0x2027, isr)):
        locate([f"mov ax,{value:#x}", call], f"missing FM write {value:04x}", body)
    locate(["mov ax,0x3027", call, "mov ax,0x29", call, "mov ax,0x28", call],
           "missing shutdown FM writes", foreground)


if __name__ == "__main__":
    main(lambda config: None, verify)
