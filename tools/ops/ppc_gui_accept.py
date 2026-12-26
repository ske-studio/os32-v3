#!/usr/bin/env python3
"""Run the M2 PowerMac GUI guest trial against a PPC_GUI_TRIAL=m2 ISO."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import time

from PIL import Image, ImageChops

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'ppc'))
from run import QMP, ROM, require


class Trial:
    def __init__(self, out, process, result):
        self.out = out
        self.process = process
        self.result = result
        self.offset = 0
        self.q = QMP(process, time.monotonic() + 180)

    def wait(self, predicate, label, seconds=20):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if self.process.poll() is not None:
                raise RuntimeError(f'QEMU exited during {label}')
            value = predicate()
            if value:
                return value
            time.sleep(.05)
        raise RuntimeError(f'timeout waiting for {label}')

    def seen(self, pattern, seconds=20):
        def find():
            trace = (self.out / 'serial.log').read_text(errors='replace')
            match = re.search(pattern + r'(?=\n)', trace[self.offset:])
            if 'C-GUI PROBE FAILED' in trace:
                raise RuntimeError('guiprob failed, see serial.log')
            return match

        match = self.wait(find, pattern, seconds)
        self.offset += match.end()
        self.result['steps'].append(match[0])
        print(match[0], flush=True)
        return tuple(map(int, match.groups()))

    def key(self, code, down):
        data = {'down': down, 'key': {'type': 'qcode', 'data': code}}
        self.q.call('input-send-event', {'events': [{'type': 'key', 'data': data}]})

    def type_line(self, text):
        names = {' ': 'spc', '.': 'dot', '/': 'slash', '\n': 'ret'}
        for char in text + '\n':
            key = {'type': 'qcode', 'data': names.get(char, char)}
            self.q.call('send-key', {'keys': [key], 'hold-time': 80})
            time.sleep(.16)

    def capture(self, name):
        path = self.out / (name + '.png')
        self.q.call('screendump', {'filename': str(path), 'format': 'png'})
        with Image.open(path) as image:
            require(image.size == (800, 600), 'unexpected framebuffer size')
            return image.convert('RGB')

    def check(self, name, samples, region=None, pointer=False):
        def matches():
            image = self.capture(name)
            pixels = {f'{x},{y}': image.getpixel((x, y)) for x, y in samples}
            self.result['pixels'][name] = pixels
            if region:
                x, y, expected = region
                box = (x, y, x + expected.width, y + expected.height)
                diff = ImageChops.difference(image.crop(box), expected)
                if pointer:
                    # The stationary WM cursor is 10x16 at (319,199).
                    diff.paste(0, (319 - x, 199 - y, 329 - x, 215 - y))
                pixels.update(box=box, diff=diff.getbbox())
                if pixels['diff']:
                    return False
            return all(image.getpixel(point) == color for point, color in samples.items())
        self.wait(matches, name + ' pixels', 3)

    def prompt(self, name, top, reference=None):
        # Seven 8x16 cells ("OS32:/$"), excluding the blinking cursor.
        previous = None

        def visible():
            nonlocal previous
            image = self.capture(name)
            glyphs = image.crop((0, top, 56, top + 16))
            # プロンプトは黒地に、文字の 8 色のどれか。
            colors = {c for _, c in glyphs.getcolors(8) or []}
            if (0, 0, 0) not in colors or len(colors) < 2 or any(v not in (0, 255) for c in colors for v in c):
                return None
            if reference is None:
                # Output arrives a cell at a time. Require ink above the
                # underline cursor in all seven cells and a stable capture.
                if any(not glyphs.crop((x, 0, x + 8, 14)).getbbox()
                       for x in range(0, 56, 8)):
                    return None
                if glyphs != previous:
                    previous = glyphs
                    return None
            elif glyphs != reference:
                return None
            self.result['pixels'][name] = {'prompt_y': top}
            return glyphs
        return self.wait(visible, name + ' prompt')

    def run(self):
        white, black = (255, 255, 255), (0, 0, 0)
        self.seen(r'Loading /bin/gshell\.bin', 60)
        x, y, w, h = self.seen(r'M2 CREATE (\d+) (\d+) (\d+) (\d+)')
        self.seen('M2 PAINT')
        require((x, y, w, h) == (232, 170, 176, 74), 'initial client geometry')
        blue = (0, 0, 136)
        client = Image.new('RGB', (w, h), white)
        square = (32, 32, 64, 64)
        self.check('paint', {(x - 2, y - 20): black, (x + 100, y - 10): blue},
                   (x, y, client), pointer=True)
        self.key('a', True)
        self.seen('M2 CLIP')
        client.paste(blue, square)
        self.check('clip', {}, (x, y, client), pointer=True)
        self.key('a', False)
        self.seen('M2 PARTIAL COMMIT')
        client.paste(black, square)
        self.check('partial', {}, (x, y, client), pointer=True)
        self.key('a', True)
        rect = self.seen(r'M2 RESIZE (\d+) (\d+) (\d+) (\d+)')
        self.key('a', False)
        require(rect == (x, y, 240, 120), 'resize geometry')
        client = Image.new('RGB', (240, 120), white)
        frame = {(x + 241, y + 119): black}
        self.check('resize', frame, (x, y, client), pointer=True)
        self.wait(lambda: any(m['current'] and m['name'] == 'QEMU HID Mouse'
                              for m in self.q.call('query-mice')), 'USB mouse')
        button = {'type': 'btn', 'data': {'button': 'left', 'down': True}}
        self.q.call('input-send-event', {'events': [button]})
        self.seen('M2 HELD')
        self.seen('M2 REDRAW')
        client.paste(black, square)
        self.check('redraw', frame, (x, y, client), pointer=True)
        self.q.call('device_del', {'id': 'mouse'})
        self.seen(r'USB DETACH addr=\d+')
        self.seen(r'USB RELEASE kind=1 src=\d+')
        self.seen('M2 GONE')
        self.key('ctrl', True)
        time.sleep(.15)
        self.key('pause', True)
        self.seen('M2 STOP ABORTED')
        self.key('pause', False)
        self.key('ctrl', False)
        desktop = Image.new('RGB', (244, 142), (0, 136, 168))
        self.check('stop', {}, (x - 2, y - 20, desktop), pointer=True)
        self.key('a', True)
        self.seen('M2 DESKTOP ACK')
        self.key('a', False)
        self.seen('C-GUI completed m2')
        self.seen(r'/bin/gshell\.bin returned 0')
        self.seen(r'Loading /sys/shell\.bin')
        # gshell hands off to the remote shell. ESC returns to local input.
        self.check('remote', {(265, 77): (0, 255, 255), (265, 78): black})
        self.key('esc', True)
        time.sleep(.12)
        self.key('esc', False)
        prompt = self.prompt('shell', 112)
        self.type_line('/bin/guiprob.bin full')
        self.seen('M2 FULLSCREEN')
        # The first 64 rows are reserved for the boot indicator.
        screen = Image.new('RGB', (800, 600), white)
        screen.paste(black, (200, 150, 600, 450))
        self.check('fullscreen', {}, (0, 64, screen.crop((0, 64, 800, 600))))
        self.key('x', True)
        self.seen('M2 CLOSED')
        self.key('x', False)
        self.prompt('closed', 112, prompt)
        self.key('z', True)
        self.seen('M2 LEAVING')
        self.key('z', False)
        self.type_line('/bin/guiprob.bin cui')
        self.seen('M2 CUI')
        self.prompt('cui', 176, prompt)


def accept(iso, cpu, out):
    out.mkdir(parents=True, exist_ok=False)
    cmd = ['qemu-system-ppc', '-M', 'mac99', '-cpu', cpu, '-m', '128M',
           '-accel', 'tcg', '-bios', str(ROM), '-cdrom', str(iso), '-boot', 'd',
           '-prom-env', r'boot-device=cd:,\PPCKERN.ELF', '-prom-env', 'auto-boot?=true',
           '-g', '800x600x8', '-display', 'none', '-monitor', 'none', '-qmp', 'stdio',
           '-serial', 'file:' + str(out / 'serial.log'), '-serial', 'null', '-nic', 'none',
           '-usb', '-device', 'usb-kbd,id=kbd', '-device', 'usb-mouse,id=mouse',
           '-icount', 'shift=auto', '-no-reboot']
    result = dict(cpu=cpu, command=cmd, steps=[], pixels={}, passed=False)
    try:
        result['sha256'] = hashlib.sha256(iso.read_bytes()).hexdigest()
        with (out / 'qemu.log').open('w') as err, subprocess.Popen(
                cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=err) as process:
            trial = None
            try:
                trial = Trial(out, process, result)
                trial.run()
                trial.q.call('quit')
                require(process.wait(timeout=5) == 0, 'QEMU exit status')
                result['passed'] = True
            except Exception:
                if trial and process.poll() is None:
                    try:
                        trial.capture('failure')
                    except Exception:
                        pass
                raise
            finally:
                if process.poll() is None:
                    process.kill()
    except Exception as exc:
        result['error'] = str(exc)
    (out / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    print(cpu, result.get('error', 'PASS'), out, flush=True)
    return result['passed']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--cpu', choices=('7450', '7455'))
    args = parser.parse_args()
    cpus = [args.cpu] if args.cpu else ['7450', '7455']
    results = [accept(args.iso.resolve(), cpu, args.out.resolve() / cpu) for cpu in cpus]
    return int(not all(results))


if __name__ == '__main__':
    sys.exit(main())
