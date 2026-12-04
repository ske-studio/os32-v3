"""Exercise display measurement arithmetic with clipped, repeated writes."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import run_host
from tests.support.media import Failure, main
from tools.gfx_measure import compare, summary, s1, g5m, retry, serial_trace


def verify_compare():
    lines = []
    for i in range(50):
        lines.extend([f'GXT1 begin {i}', 'GXT1 0 0 0 0 0 0 0 0',
                      'GXT1 1 0 0 0 2 1 0 0', 'GXT1 2 1 0 0 2 1 2 0',
                      'GXT1 7 1 0 0 2 1 0 0', 'GXT1 pixels 0203 0203',
                      f'GXT1 end {i}', f'GOP1 move {i} 10 2 1 0'])
    current = serial_trace(lines, [2, 1], 'INDEX8')
    current.update(machine='pc98-pegc', initial='fixture', inputs=[['move', i] for i in range(50)])
    # The decoder before S1 cleanup used this name for the same estimate.
    base = dict(current, samples=[
        dict(sample, restore_rect_estimate_bytes=sample['restore_bytes'])
        for sample in current['samples']
    ])
    for sample in base['samples']:
        del sample['restore_bytes']
    for before, after in ((current, current), (base, base), (base, current)):
        result = compare(dict(before=before, after=after))
        if (not result['passed'] or result['target'] or
                any((result[key]['P'], result[key]['T'], result[key]['bytes'],
                     result[key]['extra'], result[key]['diff']) != (100, 100, 100, 100, 0)
                    for key in ('baseline', 'replay'))):
            raise Failure('INDEX8 compare with current or pre-cleanup JSON')


def verify(config):
    for flags in ([], ['-DKDEBUG_MEASURE']):
        run_host('display_readers', [],
                 {1: 'HAL skipped drawing or shutdown', 2: 'HAL reported a missing sample',
                  3: 'PowerMac probe accepted wrong display statistics'},
                 cflags=['-Isdk/include/os32', *flags])
    for flags in (['-DEXPECT_FRAMES=0'], ['-DKDEBUG_MEASURE', '-DGFX_MEASURE_DIAG', '-DEXPECT_FRAMES=2']):
        run_host('gfx_packed_retry', ['sys/hal/gfx/gfx_present.c'],
                 {1: 'failed packed present lost dirty', 2: 'incorrect transfer observation mode'},
                 gc_sections=True, cflags=['-D__cdecl=', *flags])
    capture = run_host('gfx_snapshot', [], {1: 'scan bank, scroll or reference pixels'},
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
        if sample['restore_bytes'] != expected:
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
    verify_compare()


if __name__ == '__main__':
    main(lambda config: None, verify)
