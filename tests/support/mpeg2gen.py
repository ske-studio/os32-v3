"""MEDIA_STAGE8_DESIGN §7. H.262 elementary streams with DC-only blocks."""
from pathlib import Path
import sys

# Tables B-12 and B-13. All samples fit in eight bits.
DC = (("100", "00", "01", "101", "110", "1110", "11110", "111110", "1111110"),
      ("00", "01", "10", "110", "1110", "11110", "111110", "1111110", "11111110"))


def packet(code, bits):
    size = (len(bits) + 7) // 8
    return b"\0\0\1" + bytes([code]) + int(bits.ljust(size*8, "0"), 2).to_bytes(size, "big")


def intra(kind, samples, dc, frame=False):
    bits = "1" if kind == 1 else "00011"
    if frame:
        bits += "1"  # field DCT
    for plane, sample in zip((0, 0, 0, 0, 1, 2), samples):
        diff = sample - dc[plane]
        dc[plane] = sample
        n = abs(diff).bit_length()
        bits += DC[bool(plane)][n]
        if n:
            bits += format(diff if diff > 0 else diff + (1 << n) - 1, f"0{n}b")
        bits += "10"
    return bits


def motion(delta):
    if not delta:
        return "1"
    code, residual = divmod(abs(delta)-1, 16)  # f_code = 5
    return ("01", "001")[code] + str(int(delta < 0)) + f"{residual:04b}"


def stripe(kind, k, parity, cols):
    dc = [128]*3
    pmv = [0, 0]
    bits = ""
    for x in range(cols):
        bits += "1"
        if kind == 1 or x == 0 or (kind == 3 and x == cols-1) or (k == 4 and not parity):
            phase = 2*x - (2*k + parity)
            y = [48 + 72*((phase+i) % 3) for i in (0, 1, 1, 2)]
            bits += intra(kind, y + [96, 160], dc)
            pmv = [0, 0]
            continue
        dc = [128]*3
        if k in (1, 5):
            # Upper half points one field back, lower half two fields back.
            bits += "00110"
            for i, dx in enumerate((-16, -32)):
                bits += str(parity ^ (1-i)) + motion(dx-pmv[i]) + "1"
                pmv[i] = dx
        elif k == 2:
            # dmvector (0, -e) cancels the vertical parity offset.
            bits += "00111" + motion(-32-pmv[0]) + "01" + ("11" if parity else "10")
            pmv = [-32, -32]
        elif kind == 2:
            bits += "00101" + str(parity ^ 1) + motion(-16-pmv[0]) + "1"
            pmv = [-16, -16]
        else:
            directions = 3 if x >= 2 else 1 + parity
            bits += {1: "0010", 2: "010", 3: "10"}[directions] + "01"
            for i, dx in enumerate((-32, 32)):
                if directions & (1 << i):
                    bits += str(parity) + motion(dx-pmv[i]) + "1"
                    pmv[i] = dx
    return bits


def band(kind, k, parity, cols, offset):
    dc = [128]*3
    bits = ""
    # P without motion, cbp 60. At scale 2 each escape adds about 6 or 12.
    residual = kind == 2 and not (k == 0 and parity)
    for x in range(cols):
        if residual and x >= cols//2:
            # Skip up to two blocks, always coding the end of the slice.
            if (cols-1-x) % 3:
                continue
            inc = min(3, x - cols//2 + 1)
            bits += ("1", "011", "010")[inc-1] + "00101" + str(parity) + "11"
            continue
        bits += "1"
        if residual:
            level = 47 if k == 4 else 23
            bits += "01" + "111" + ("000001000000" + f"{level:012b}" + "10")*4
        else:
            y = 40 + 6*(k + offset) if x < cols//2 else 128
            bits += intra(kind, [y]*4 + [128, 128], dc)
    return bits


def picture(k, parity, cols, rows, offset):
    kind = 1 if not k and not parity else 3 if k == 3 else 2
    header = f"{k:010b}{kind:03b}" + "1"*16 + "0111"*(kind-1) + "0"
    ext = "1000" + "0101"*4 + "00" + f"{1+parity:02b}" + "0"*10
    data = packet(0, header) + packet(0xb5, ext)
    stripes = stripe(kind, k, parity, cols)
    for row in range(rows):
        body = stripes if row < rows-1 else band(kind, k, parity, cols, offset)
        data += packet(row+1, "000010" + body)
    return data


def frame_picture(k, top):
    kind = 2 if k else 1
    header = f"{k:010b}{kind:03b}" + "1"*16 + "0111"*(kind-1) + "0"
    ext = "1000" + "0101"*4 + "0011" + str(top) + "0"*9
    data = packet(0, header) + packet(0xb5, ext)
    for row in range(4):
        dc = [128]*3
        bits = "000010"
        for x in range(4):
            bits += "1"
            if k and x >= 2 and row < 2:
                # Both outputs share dmvector (0, +1).
                bits += "00111" + motion(-32 if x == 2 else 0) + "0110"
                continue
            if row < 2:
                phase = 2*x - 2*k + row
                y = [48 + 72*((phase+i) % 3) for i in ((0, 1, -1, 0) if top else (-1, 0, 0, 1))]
                uv = [96, 160]
            else:
                y = [40 + 6*k if x < 2 else 128]*4
                uv = [128, 128]
            bits += intra(kind, y + uv, dc, frame=True)
        data += packet(row+1, bits)
    return data


def stream(missing=False, large=False, frames=False, groups=None, flash=False):
    w, h = (720, 480) if large else (64, 48)
    seq = f"{w:012b}{h:012b}00100101{262143:018b}1{112:010b}000"
    data = bytearray(packet(0xb3, seq) + packet(0xb5, "0001010010000010000" + "0"*12 + "1" + "0"*16))
    if groups is None:
        groups = 150 if large else 2
    for group in range(groups):
        data += packet(0xb8, "0"*12 + "1" + "0"*12 + "10")
        if frames:
            data += frame_picture(0, 1-group) + frame_picture(1, 1-group)
            continue
        offset = 28 if flash and group == groups-1 else 6*(group % 2)
        for k in (0, 1, 2, 4, 3, 5):
            for parity in range(2):
                if missing and not group and k == 1 and not parity:
                    continue
                data += picture(k, parity, w//16, (h+31)//32, offset)
    return bytes(data) + b"\0\0\1\xb7"


def pes(code, data, pts=None, scrambled=False):
    if pts is not None:
        stamp = ((2 << 36) | (pts >> 30) << 33 | (pts >> 15 & 32767) << 17 |
                 (pts & 32767) << 1 | 0x100010001)
        data = bytes((0x90 if scrambled else 0x80, 0x80, 5)) + stamp.to_bytes(5, "big") + data
    return b"\0\0\1" + bytes([code]) + len(data).to_bytes(2, "big") + data


def square(bits, rate, ch):
    # One millisecond. Nonzero low bits must disappear in the 16-bit output.
    low = bytes([0x55]) * ((bits - 16)*ch//4)
    return b"".join((level.to_bytes(2, "big")*(2*ch) + low)*(rate//4000)
                    for level in (0xc000, 0x4000))


def vob(video, frames=12, bits=0, rate=48000, ch=2, second=False, mark=None, start=0, flash=False):
    pack = bytes.fromhex("000001ba 440004000401 0189c3f8")
    data = bytearray(pack + pes(0xbf, bytes(16)) + pes(0xbd, bytes.fromhex("80000020") + bytes(8)))
    fixture = Path(__file__).parent / "fixtures/media"
    tracks = []
    if bits:
        fmt = ((bits-16) << 4) | (16 if rate == 96000 else 0) | (ch-1)
        head = bytes((0xa0, 1, 0, 4, 0, fmt, 128))
        period = square(bits, rate, ch)
        ms = 5 if len(period) <= 400 else 2
        tracks.append((head, period*ms, len(period)*ms, 90*ms))
    else:
        for sub, name, size in ([(0x81, "s51", 896)] if second else []) + [(0x80, "st", 384)]:
            sound = (fixture / (name + ".ac3")).read_bytes()
            tracks.append((bytes((sub, 1, 0, 1)), sound, size, 2880))
    # A pair of field pictures per presentation time, in coding order.
    cuts = [0]
    pos = 0
    for i in range(frames):
        pos = video.index(b"\0\0\1\0", pos) + 4
        pos = video.index(b"\0\0\1\0", pos) + 4
        if i+1 < frames:
            cuts.append(video.index(b"\0\0\1\xb8" if i%6 == 5 else b"\0\0\1\0", pos))
    cuts.append(len(video))
    tick = 0
    for i in range(frames):
        data += pack
        pts = start + (i//6*6 + (0, 1, 2, 4, 3, 5)[i%6])*3000
        payload = video[cuts[i]:cuts[i+1]]
        # Repeat the sequence header at the split so either half opens alone.
        if i == frames//2 and frames == 900:
            payload = video[:video.index(b"\0\0\1\xb8")] + payload
        data += pes(0xe0, payload, pts, mark == i)
        while tick < (i+1)*3000:
            for head, sound, size, step in tracks:
                at = tick//step*size % len(sound)
                block = sound[at:at+size]
                if flash and (frames-12)*3000 <= tick < (frames-6)*3000:
                    block = bytes(size)
                data += pes(0xbd, head + block, start + tick)
            tick += step
    return bytes(data)


def write_samples(out):
    out.mkdir(parents=True, exist_ok=True)
    movie = vob(stream(large=True), 900)
    (out / "fields.vob").write_bytes(movie)
    (out / "locked.vob").write_bytes(vob(stream(), mark=0))
    # Each two-second cell starts with its own sequence header.
    with (out / "join.vob").open("wb") as f:
        for cell in range(11):
            flash = cell == 10
            video = stream(groups=10, flash=flash)
            f.write(vob(video, 60, bits=24, start=(cell%2)*5400000, flash=flash))
    split = movie.rindex(b"\0\0\1\xba", 0, movie.rindex(b"\0\0\1\xb3"))
    (out / "part1.vob").write_bytes(movie[:split])
    (out / "part2.vob").write_bytes(movie[split:])


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--out":
        write_samples(Path(sys.argv[2]))
    else:
        Path(sys.argv[1]).write_bytes(stream(large=True))
