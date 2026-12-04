"""Exercise display measurement arithmetic with clipped, repeated writes."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import run_host
from tests.support.media import Failure, main
from tools.gfx_measure import summary, s1, g5m, retry, serial_trace


def verify_s1():
    from copy import deepcopy
    from tools.gfx_measure import lower, planar_bounds
    for d, mixed in [(0, 1), (1, 0), (3, 0)]:
        # One plane byte has numerical values D, H=2 and E=3.
        def pix(v):
            return bytes((v >> bit) & 1 for bit in range(16))
        bounds = planar_bounds(pix(d), pix(2), pix(3))
        for name, weight in [('byte', 1), ('word', 2), ('group', 8)]:
            if bounds[name]['restore'] != weight * (d != 3) or bounds[name]['mixed'] != weight * mixed:
                raise Failure('bitwise planar restoration')
    dark, lit, stale = '1000', '01010f00', '01060f00'
    # A complete serial session, including an unmeasured clock flip between inputs.
    from tools.gfx_measure import s1_decode
    def session(mode, damage=None, totals=False, timed=False, method=0, zero_p=False):
        lines = [f'S1 start {mode}', 'S1 replay' if mode != 1 or method else 'S1 record', 'S1 initial-clock 08:40']
        if timed or method:
            lines.insert(1, f'S1 method {method}')
        def stores(commit):
            if not method:
                return [2]*4
            correct = {1: [1, 1, 1, 0], 2: [1, 0, 0, 0], 3: [0, 0, 0, 0]}
            if commit == 2 and damage == 'short store':
                return [0]*4
            if commit == 2 and damage == 'wrong store plane':
                return [0, 1, 0, 0]
            return correct[commit]
        def event(kind, commit, display, page, count, pixels=None):
            if kind == 3 and totals:
                if not method and damage != 'missing geometry':
                    lines.append(f'GXT1 14 {commit} {display} 0 16 1 0 {page}')
                if damage != 'missing totals':
                    planes = ' '.join(map(str, stores(commit)))
                    lines.append(f'GXT1 13 {commit} {planes} 0 {page}')
                return
            lines.append(f'GXT1 {kind} {commit} {display} 0 16 1 {count} {page}')
            if pixels and mode != 1:
                lines.append('GXT1 pixels ' + ' '.join(pixels))
                lines.append('GXT-pixel-waits 1')
            if method and kind == 12:
                lines.extend([f'GXT1 15 {commit} 0 0 0 0 0 {page}',
                              f'GXT1 16 {commit} {method} 0 {mode} 0 0 0'])
            elif timed and kind == 12:
                lines.extend([f'GXT1 15 {commit} 0 4 0 0 1 {page}',
                              f'GXT1 16 {commit} 0 0 {5 if mode == 5 else 0} 0 1 0'])
        event(9, 0, 0, 0, 0, (dark, dark))
        event(10, 0, 0, 1, 0, (stale, dark))
        lines.extend(['S1 cycle 1', 'S1 clock 123'])
        for index in [*range(0x4000, 0x400a), *range(50)]:
            if index == 0:
                for seq, page, old, new in [(1,1,stale,lit), (2,0,dark,lit)]:
                    lines.append(f'S1 cycle {seq + 1}')
                    if seq == 2:
                        lines.append('GXT1 begin 0')
                    lines.append(f'GXT1 0 {seq-1} 0 0 0 0 0 0')
                    if seq != 2 or not zero_p:
                        lines.append('GXT1 1 0 0 0 16 1 0 0')
                    event(11, seq, page^1, page, seq, (old, new))
                    event(3, seq, 0, page, 2)
                    event(7, seq, 0, page, sum(stores(seq)))
                    event(12, seq, page, page, seq, (new, new))
            else:
                lines.append(f'GXT1 begin {index}')
            lines.append(f'GXT1 end {index}')
            if index < 50:
                if timed:
                    lines.append(f'GOP-phase {index} {int(index != 0)} 0 0 {int(index == 0)}')
                lines.append(f'GOP1 char {index} 1 {sum(stores(2)) if index == 0 else 0} {int(index == 0)} 0')
        lines.append('GXT1 0 2 0 0 0 0 0 0')
        if damage != 'tail':
            event(11, 3, 0, 1, 3, (lit, lit))
            if damage != 'gap rectangle':
                event(3, 3, 0, 1, 2)
            event(7, 3, 0, 1, sum(stores(3)))
            if damage != 'post':
                event(12, 3, 1, 1, 3, (lit, lit))
        lines.append('S1 done 3 3')
        if damage == 'duplicate clock':
            lines.insert(lines.index('S1 clock 123'), 'S1 clock 123')
        elif damage == 'late clock':
            lines.append('S1 clock 124')
        elif damage == 'reverse clock':
            lines[-1:-1] = ['S1 cycle 1', 'S1 clock 123']
        elif damage == 'commit count':
            lines[lines.index('GOP1 char 0 1 8 1 0')] = 'GOP1 char 0 1 8 3 0'
        return dict(s1_decode(lines, [16,1]), inputs=list(range(50)), machine='pc98', initial='fixture')
    before, pixels, reference = (session(mode) for mode in (1, 2, 3))
    for run in (before, pixels, reference):
        timing = summary(run)['all']
        if (timing['valid'], timing['p50'], timing['p95']) != (50, 1, 1):
            raise Failure('production timing included snapshot waits')
    from tools.gfx_measure import clock_file
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / 'clock'
        (exe.parent / 'record.bin').write_bytes(clock_file(before))
        subprocess.run(['rustc', '--edition=2021', 'tests/support/fixtures/gfx2/s1_initial_clock.rs',
                        '-o', exe], check=True)
        guest = subprocess.run([exe], cwd=tmp, capture_output=True, text=True)
        if guest.returncode:
            raise Failure(guest.stderr)
    for display, seconds in [('12:00 AM', 0), ('12:00 PM', 43200), ('9:59 PM', 79140)]:
        if clock_file(dict(before, initial_clock=display, clocks=[])) != b'S1C1' + seconds.to_bytes(4, 'little'):
            raise Failure('invalid initial-only replay')
    try:
        clock_file(dict(before, initial_clock=None))
    except ValueError:
        pass
    else:
        raise Failure('accepted missing initial display')
    try:
        lower(before, before, dict(pixels, initial_clock='08:41'), reference)
    except ValueError:
        pass
    else:
        raise Failure('accepted different initial display')
    for damage in ('gap rectangle', 'post', 'tail', 'duplicate clock', 'late clock', 'reverse clock', 'commit count'):
        try:
            session(1, damage)
        except ValueError:
            continue
        raise Failure('accepted ' + damage)
    try:
        lower(before, before, pixels, reference, after=True)
    except ValueError:
        pass
    else:
        raise Failure('accepted recording as after')
    after = dict(before, route='replay')
    lower(before, after, pixels, reference, after=True)
    try:
        lower(dict(before, initial_clock='08:39'), after, pixels, reference, after=True)
    except ValueError:
        pass
    else:
        raise Failure('accepted different recorded initial display')
    result = lower(before, before, pixels, reference)['totals']['byte']
    if result['outside']['restore'] != 2 or result['production']['restore'] != 1 or result['production']['draw_only']:
        raise Failure('outside window lower bound')
    if before['clocks'] != [[1, 123]]:
        raise Failure('serial clock replay or interval')
    for problem in ('clock', 'missing', 'page', 'origin', 'client'):
        damaged = deepcopy(reference)
        p = damaged['points'][-1]
        if problem == 'clock':
            p['image'][0] = dark
        elif problem == 'missing':
            damaged['points'].append(deepcopy(p))
        elif problem == 'page':
            p['key'][4] ^= 1
        elif problem == 'origin':
            p['key'][3] += 1
        else:
            p['image'][1] = dark
        try:
            lower(before, before, pixels, damaged)
        except ValueError:
            continue
        raise Failure('accepted different ' + problem)

    timed, readback, full = (session(mode, totals=True) for mode in (1, 2, 3))
    observed = lower(before, dict(timed, route='replay'), readback, full, after=True)
    if any(f['plane_bytes'] != [2]*4 or f['bytes'] != 8 for f in observed['flips']):
        raise Failure('missing per-flip plane totals')
    for damage in ('missing totals', 'missing geometry'):
        try:
            session(1, damage, totals=True)
        except ValueError:
            continue
        raise Failure('accepted ' + damage)

    from tools.gfx_measure import costs
    for zero_p in (False, True):
        recorded, ref = (session(mode, zero_p=zero_p) for mode in (1, 3))
        outer, images = (session(mode, totals=True, method=4, zero_p=zero_p) for mode in (1, 2))
        row = lower(recorded, outer, images, ref, after=True)['flips'][1]
        if row['bytes'] != 1 or (zero_p and row['stores']['byte'] != dict(missing=0, duplicate=0, outside=0)):
            raise Failure('incorrect sparse pixel lower bound')
        for damage in ('short store', 'wrong store plane'):
            undercount, undercount_images = (
                session(mode, damage, totals=True, method=4, zero_p=zero_p) for mode in (1, 2))
            try:
                lower(recorded, undercount, undercount_images, ref, after=True)
            except ValueError as exc:
                if str(exc) != 'plane totals below pixel lower bound':
                    raise
            else:
                raise Failure('accepted stores below independent pixel lower bound')
    outer_table = costs(outer)
    if outer_table['timing'] != 'outer' or 'copy_us' in outer_table['pages'][0]['totals']:
        raise Failure('outer timing contains inner timing')
    table = costs(session(5, totals=True, timed=True))
    page = table['pages'][0]['totals']
    if (table['timing'], page['vram_write'], page['ram_read'], page['spans'],
            table['inputs'][0]['present_us'], table['input_p50_p95']['input_us']) != ('detail', 8, 8, 4, 0, [1, 1]):
        raise Failure('incorrect transfer cost or nested timing')


def verify(config):
    run_host('planar_measure', ['sys/platform/pc98/video/gfx_vram.c', 'sys/hal/gfx/gfx_dirty.c'],
             {4: 'incorrect device plane totals', 5: 'incorrect sparse copy or plane count',
              6: 'nonuniform outer clock reads', 7: 'sparse scan charged to copy',
              8: 'external candidate did not run with trace off',
              9: 'device count below independent pixel lower bound'}, gc_sections=True,
             cflags=['-D__cdecl=', '-DKDEBUG_MEASURE', '-DGFX_MEASURE_DIAG'])
    for flags in ([], ['-DKDEBUG_MEASURE']):
        run_host('display_readers', [],
                 {1: 'HAL skipped drawing or shutdown', 2: 'HAL reported a missing sample',
                  3: 'PowerMac probe accepted wrong display statistics'},
                 cflags=['-Isdk/include/os32', *flags])
    for flags in (['-DEXPECT_FRAMES=0'], ['-DKDEBUG_MEASURE', '-DGFX_MEASURE_DIAG', '-DEXPECT_FRAMES=2']):
        run_host('gfx_packed_retry', ['sys/hal/gfx/gfx_present.c'],
                 {1: 'failed packed present lost dirty', 2: 'incorrect transfer observation mode'},
                 gc_sections=True, cflags=['-D__cdecl=', *flags])
    capture = run_host('gfx_snapshot', [], {1: 'scan bank, scroll or reference pixels', 2: 'wrong selected bank or failed restore'},
             gc_sections=True, cflags=['-D__cdecl='], capture_stdout=True)
    lines = ['GXT1 begin 0', 'GXT1 0 1 0 0 0 0 0 0', 'GXT1 7 1 0 0 640 400 0 1',
             *capture.decode().splitlines(), 'GXT1 end 0', 'GOP1 desktop 0 37 0 1 0']
    try:
        decoded = serial_trace(lines, [640, 400], 'PLANAR4')
        frame, = decoded['samples'][0]['frames']
        for offset, key in enumerate(('scan', 'reference')):
            if bytes.fromhex(frame[key]) != bytes((i + offset) % 16 for i in range(640 * 400)):
                raise ValueError(key)
        if not any(line.startswith('GXT-pixel-waits ') and int(line.split()[1]) > 1 for line in lines):
            raise ValueError('wait count')
    except (KeyError, ValueError) as exc:
        raise Failure('large snapshot lost on finite receiver') from exc
    frame = dict(draw=[[-2, 0, 6, 2], [2, 1, 8, 2]], raw=[], snap=[], merge=[], present=[],
                 writes=[dict(bytes=2, plane=p, page=1) for p in range(4)])
    sample, = s1(dict(size=[6, 2], format='PLANAR4', samples=[dict(frames=[frame, frame])]))
    if (sample['P'], sample['T'], sample['bytes']) != (20, 32, 16):
        raise Failure('clipped union or plane transfer')
    lines = ['GXT1 begin 0', 'GXT1 0 1 0 0 0 0 0 0',
             'GXT1 1 1 0 0 16 1 0 0', 'GXT1 3 1 0 0 16 1 2 1',
             'GXT1 7 1 0 0 32 2 0 1', 'GXT1 pixels 4001 4001',
             'GXT1 end 0', 'GOP1 move 0 37 8 1 0']
    decoded = serial_trace(lines, [32, 2], 'PLANAR4')
    if decoded['timeout_ticks'] is not None:
        raise Failure('legacy trace timeout')
    for ticks in (200, 1000):
        tagged = serial_trace([f'GOP1 move timeout_ticks {ticks}', *lines], [32, 2], 'PLANAR4')
        if tagged['timeout_ticks'] != ticks or tagged['samples'] != decoded['samples']:
            raise Failure('recorded timeout ticks')
    row, = s1(decoded)
    if (row['P'] != 16 or row['bytes'] != 8 or
            decoded['samples'][0]['frames'][0]['scan'] != '01' * 64):
        raise Failure('kernel present trace')
    unequal = lines.copy()
    unequal[3:5] = ['GXT1 13 1 0 1 2 5 0 1', 'GXT1 7 1 0 0 32 2 8 1']
    sample, = serial_trace(unequal, [32, 2], 'PLANAR4')['samples']
    if sample['frames'][0]['writes'] != [dict(page=1, plane=p, bytes=n)
                                         for p, n in enumerate([0, 1, 2, 5])]:
        raise Failure('incorrect per-plane totals')
    scroll = []
    for i, tail in enumerate(('20 8 1 0 D', '10 8 1 0 U', 'FAILED 8 1 0 U')):
        scroll.extend([f'GXT1 begin {i}', *lines[1:-2], f'GXT1 end {i}', f'GOP1 scroll {i} {tail}'])
    grouped = summary(serial_trace(scroll, [32, 2], 'PLANAR4'))
    if (set(grouped) != {'all', 'D', 'U'} or grouped['all']['P'] != 48
            or grouped['D']['p50'] != 20 or grouped['U']['p95'] != 10
            or grouped['U']['failed'] != 1 or set(summary(decoded)) != {'all'}):
        raise Failure('scroll direction summary')
    retry_log = ['GXT1 begin 0', 'GXT1 0 0 0 0 0 0 0 0', 'GXT1 8 0 0 0 2 1 0 0',
                 'GXT1 0 0 0 0 0 0 0 0', 'GXT1 1 0 0 0 2 1 0 0',
                 'GXT1 2 1 0 0 2 1 2 0', 'GXT1 7 1 0 0 2 1 0 0',
                 'GXT1 pixels 0203 0203', 'GXT1 end 0', 'GOP1 move 0 10 2 1 0']
    retried = serial_trace(retry_log, [2, 1], 'INDEX8')
    if not retry(retried)['passed']:
        raise Failure('retry pixels')
    retried['samples'][0]['frames'][1]['scan'] = '0300'
    if retry(retried)['passed']:
        raise Failure('retry pixels')
    shape = ['put', 8, 20, 15, 1]
    groups = [dict(direction='put', w=8, h=20, pitch=15, offset=1, route=route, group=i,
                   us=us, count=100, rc=0, diff=0, guard_diff=0)
              for route, us in [('cpu', 2), ('m2mf', 1)] for i in range(51)]
    run = dict(observed=[shape], groups=groups, completed_groups=len(groups))
    if g5m(run)['put']['shapes'] != [tuple(shape[1:])]:
        raise Failure('shape selection')
    for previous, expected in ((32, 8), (8, 4), (0, 0)):
        mixed = [*lines[:3], f'GXT1 4 1 {previous} 0 16 1 0 0',
                 'GXT1 3 1 0 0 48 1 6 1', 'GXT1 end 0', 'GOP1 move 0 37 24 1 0']
        sample, = serial_trace(mixed, [48, 1], 'PLANAR4')['samples']
        if sample['restore_rect_estimate_bytes'] != expected:
            raise Failure('mixed page restoration')
    groups[-1]['guard_diff'] = 1
    if g5m(run)['put']['shapes']:
        raise Failure('guard failure accepted')
    groups[-1]['guard_diff'] = 0
    rows = [f"G5M1 put 8 20 15 1 {r['route']} {r['group']} 100 {r['us']} 0 0 0 100"
            for r in groups]
    for tail in ([], ['G5M1 done 103'],
                 ['G5M1 get 8 20 15 1 m2mf 0 0 0 -1 0 0 0', 'G5M1 done 103']):
        log = ['G5M1 map WC 640 307200 10000', *rows, *tail]
        decoded = serial_trace(log, [640, 480], 'INDEX8')
        decoded['observed'] = [shape]
        if g5m(decoded)['put']['threshold'] is not None:
            raise Failure('incomplete or failed sweep accepted')

    verify_s1()


if __name__ == '__main__':
    main(lambda config: None, verify)
