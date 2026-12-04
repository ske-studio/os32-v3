"""Summarize one machine/operation S1 trace or one Ra266 G5m sweep."""
import argparse
from collections import defaultdict
import json
import math
import re
import struct


def percentile(values, percent):
    return sorted(values)[math.ceil(len(values) * percent / 100) - 1]


def union_pixels(rectangles, width, height):
    rows = defaultdict(list)
    for x, y, w, h in rectangles:
        left, right = max(0, x), min(width, x + w)
        if left < right:
            for row in range(max(y, 0), min(y + h, height)):
                rows[row].append((left, right))
    pixels = 0
    for spans in rows.values():
        end = 0
        for left, right in sorted(spans):
            pixels += max(0, right - max(left, end))
            end = max(end, right)
    return pixels


def s1(run):
    """Coordinates are final-surface pixels. Plane writes carry actual bytes."""
    result = []
    for sample in run['samples']:
        transferred = written = 0
        stages = defaultdict(int)
        for frame in sample['frames']:
            for name in ('draw', 'raw', 'snap', 'merge', 'present'):
                stages[name] += union_pixels(frame[name], *run['size'])
            for write in frame['writes']:
                size = write['bytes']
                if size < 0:
                    raise ValueError('negative transfer')
                if run['format'] == 'PLANAR4':
                    if write['plane'] not in range(4) or write['page'] < 0:
                        raise ValueError('invalid plane write')
                    transferred += 2 * size
                elif run['format'] == 'INDEX8':
                    transferred += size
                else:
                    raise ValueError('unsupported format')
                written += size
        result.append(dict(P=stages['draw'], T=transferred, bytes=written, stages=dict(stages)))
    return result


def summary(run):
    groups = defaultdict(list)
    for sample, row in zip(run['samples'], s1(run)):
        groups['all'].append((sample, row))
        if 'direction' in sample:
            groups[sample['direction']].append((sample, row))
    result = {}
    for name, entries in groups.items():
        times = [sample['us'] for sample, _ in entries if not sample['rc']]
        totals = {key: sum(row[key] for _, row in entries) for key in ('P', 'T', 'bytes')}
        result[name] = dict(**totals, valid=len(times), failed=len(entries) - len(times),
                            ratio=totals['T'] / totals['P'] if totals['P'] else None,
                            commits=sum(sample['commits'] for sample, _ in entries),
                            hw_ops=sum(sample['hw_ops'] for sample, _ in entries),
                            p50=percentile(times, 50) if times else None,
                            p95=percentile(times, 95) if times else None)
    return result


def compare(pair):
    """Compare deterministic baseline/replay inputs and raw INDEX8 scan snapshots."""
    before, after = pair['before'], pair['after']
    if 'points' in before or 'points' in after:
        return {name: lower(pair['on'], pair[name], pair[name + '_pixels'], pair['reference'], after=name == 'after')
                for name in ('before', 'after')}
    for key in ('machine', 'operation', 'size', 'format', 'initial', 'inputs'):
        if before[key] != after[key]:
            raise ValueError('different replay ' + key)
    baseline, replay = s1(before), s1(after)
    if len(baseline) != 50 or len(replay) != 50 or len(before['inputs']) != 50:
        raise ValueError('expected 50 measured inputs after warmup')
    # Timing/geometry and full pixel readback can come from separate replays.
    images = [pair.get('before_pixels', before), pair.get('after_pixels', after)]
    reference = pair.get('reference')
    for capture in [*images, *([reference] if reference is not None else [])]:
        for key in ('machine', 'operation', 'size', 'format', 'initial', 'inputs'):
            if capture[key] != before[key]:
                raise ValueError('different pixel replay ' + key)
        if len(capture['samples']) != len(baseline):
            raise ValueError('incomplete pixel replay')
    p = sum(s['P'] for s in baseline)
    summary = []
    for (run, rows), capture in zip(((before, baseline), (after, replay)), images):
        times = []
        diff = failures = extra = 0
        for i, (sample, row) in enumerate(zip(run['samples'], rows)):
            image = capture['samples'][i]
            failures += bool(sample['rc'] or image['rc'])
            oracle = reference['samples'][i] if reference is not None else image
            failures += bool(oracle['rc'])
            if len(image['frames']) != len(sample['frames']) or len(oracle['frames']) != len(image['frames']):
                raise ValueError('different flip count in pixel replay')
            times.append(sample['us'])
            for timing, frame, full in zip(sample['frames'], image['frames'], oracle['frames']):
                if timing['present'] != frame['present']:
                    raise ValueError('different present in pixel replay')
                actual = bytes.fromhex(frame['scan'])
                expected = bytes.fromhex(full['scan'] if reference is not None else frame['reference'])
                if len(actual) != len(expected) or len(actual) != run['size'][0] * run['size'][1]:
                    raise ValueError('incomplete flip snapshot')
                diff += sum(a != b for a, b in zip(actual, expected))
            # Older JSON used restore_bytes for rectangle area, including equal bytes.
            necessary = sample.get('restore_required_bytes')
            if necessary is None:
                extra = None
                continue
            if not 0 <= necessary <= row['bytes']:
                raise ValueError('invalid page restoration bytes')
            if extra is not None:
                extra += row['bytes'] - necessary
        t = sum(s['T'] for s in rows)
        summary.append(dict(P=sum(s['P'] for s in rows), T=t, ratio=t/p if p else None,
                            bytes=sum(s['bytes'] for s in rows), extra=extra, diff=diff,
                            failed=failures, p50=percentile(times, 50), p95=percentile(times, 95)))
    base, new = summary
    target = bool(p and 2 * base['T'] > 3 * p)
    valid = not any(s['diff'] or s['failed'] for s in summary)
    passed = valid
    if not p:
        passed = valid and new['extra'] == 0
    elif target:
        passed = valid and 2 * new['T'] <= 3 * p and new['bytes'] < base['bytes']
    return dict(baseline=base, replay=new, target=target, passed=passed)


def g5m(run):
    """Only measured shapes observed at the public entry may enter the table."""
    groups = defaultdict(lambda: defaultdict(dict))
    observed = {tuple(shape) for shape in run['observed']}
    rows = run['groups']
    valid = bool(rows) and run.get('completed_groups') == len(rows)
    for row in rows:
        valid &= (row['rc'] == row['diff'] == row['guard_diff'] == 0
                  and row['count'] == 100 and row['us'] >= 0)
        shape = tuple(row[key] for key in ('direction', 'w', 'h', 'pitch', 'offset'))
        if shape not in observed:
            continue
        route, group = row['route'], row['group']
        if route not in ('cpu', 'm2mf') or group not in range(51):
            raise ValueError('invalid group')
        samples = groups[shape][route]
        if group in samples:
            raise ValueError('duplicate group')
        samples[group] = row['us']
    answer = {}
    for direction in ('put', 'get'):
        candidates = []
        for shape in sorted(observed):
            if shape[0] != direction:
                continue
            stats = {}
            for route, samples in groups[shape].items():
                if len(samples) == 51 and None not in samples.values():
                    values = [samples[i] for i in range(1, 51)]
                    stats[route] = [percentile(values, p) for p in (50, 95)]
            win = len(stats) == 2 and all(a < b for a, b in zip(stats['m2mf'], stats['cpu']))
            candidates.append((shape[1] * shape[2], shape, win, stats))
        last_loss = max((size for size, _, win, _ in candidates if not win), default=-1)
        allowed = [(size, shape) for size, shape, win, _ in candidates if valid and win and size > last_loss]
        answer[direction] = dict(threshold=min((s for s, _ in allowed), default=None),
                                 shapes=[shape[1:] for _, shape in allowed], measured=candidates)
    return answer


def retry(run):
    """The packed fault replay only passes after the failed area is resent."""
    pending = None
    failures = recovered = 0
    for sample in run['samples']:
        for frame in sample['frames']:
            if 'failed' in frame:
                failures += 1
                pending = frame['failed']
            elif pending is not None:
                draws = frame['present']
                if union_pixels(draws + [pending], *run['size']) != union_pixels(draws, *run['size']):
                    return dict(passed=False, failures=failures, recovered=recovered)
                scan = bytes.fromhex(frame['scan'])
                if len(scan) != math.prod(run['size']) or scan != bytes.fromhex(frame['reference']):
                    return dict(passed=False, failures=failures, recovered=recovered)
                pending = None
                recovered += 1
    return dict(passed=failures == recovered == 1, failures=failures, recovered=recovered)


def plane_totals(values, page):
    if page not in (0, 1) or min(values) < 0:
        raise ValueError('invalid page or plane totals')
    return [dict(plane=plane, page=page, bytes=n) for plane, n in enumerate(values)]


def serial_trace(lines, size, pixel_format):
    """Decode a single P0a operation or a G5m sweep from its serial capture."""
    samples, observed, groups = [], defaultdict(int), []
    active = pending = frame = None
    operation = mapping = completed_groups = timeout_ticks = None
    for line in lines:
        fields = line.strip().split()
        if not fields:
            continue
        if fields[0] == 'GXT1':
            if fields[1] == 'pixels':
                if active is None or frame is None or 'scan' in frame:
                    raise ValueError('pixel snapshot outside a flip')
                for key, encoded in zip(('scan', 'reference'), fields[2:], strict=True):
                    runs = bytes.fromhex(encoded)
                    if len(runs) % 2 or 0 in runs[::2] or sum(runs[::2]) != size[0] * size[1]:
                        raise ValueError('incomplete flip pixels')
                    frame[key] = b''.join(bytes([value]) * count for count, value in
                                          zip(runs[::2], runs[1::2])).hex()
                continue
            if fields[1] == 'overflow':
                raise ValueError('incomplete trace: event buffer overflow')
            if fields[1] == 'begin':
                if active is not None or pending is not None or int(fields[2]) != len(samples):
                    raise ValueError('missing or out-of-order input')
                active, frame = [], None
                continue
            if fields[1] == 'end':
                if active is None or int(fields[2]) != len(samples):
                    raise ValueError('unmatched input end')
                pending, active = active, None
                continue
            kind, _, x, y, w, h, n, detail = map(int, fields[1:])
            if kind in (5, 6):
                observed[('put' if kind == 5 else 'get', w, h, n, detail)] += 1
            elif active is not None:
                rect = [x, y, w, h]
                if kind == 0:
                    frame = dict(draw=[], raw=[], snap=[], merge=[], present=[],
                                 previous=[], writes=[])
                    active.append(frame)
                elif frame is None:
                    raise ValueError('rectangle outside a present')
                elif kind == 1:
                    frame['present'].append(rect)
                    frame['draw'].append(rect)
                elif kind == 8:
                    frame['failed'] = rect
                elif kind == 7:
                    if frame.get('plane_totals') and (frame['writes'][0]['page'] != detail or
                            sum(write['bytes'] for write in frame['writes']) != n):
                        raise ValueError('flip disagrees with plane totals')
                    frame['page'] = detail
                elif kind == 4:
                    frame['previous'].append(rect)
                elif kind == 2 and pixel_format == 'INDEX8':
                    frame['writes'].append(dict(rect=rect, bytes=n))
                elif kind == 13 and pixel_format == 'PLANAR4':
                    if frame['writes'] or 'page' in frame:
                        raise ValueError('duplicate transfer observation')
                    frame['plane_totals'] = True
                    frame['writes'] = plane_totals(rect, detail)
                elif kind == 3 and pixel_format == 'PLANAR4':
                    if frame.get('plane_totals'):
                        raise ValueError('mixed transfer observations')
                    for plane in range(4):
                        frame['writes'].append(dict(rect=rect, bytes=n, plane=plane, page=detail))
                else:
                    raise ValueError('unexpected rectangle type or pixel format')
        elif fields[0] == 'GOP1' and fields[2:3] == ['timeout_ticks']:
            if len(fields) != 4 or operation is not None or int(fields[3]) <= 0:
                raise ValueError('invalid GOP1 timeout')
            operation = fields[1]
            timeout_ticks = int(fields[3])
        elif fields[0] == 'GOP1' and len(fields) >= 3 and fields[2].isdigit():
            if pending is None or int(fields[2]) != len(samples):
                raise ValueError('missing input trace')
            if operation is not None and operation != fields[1]:
                raise ValueError('mixed operations')
            operation = fields[1]
            direction = fields[7:]
            if len(fields) < 7 or (direction and (operation != 'scroll' or direction not in (['D'], ['U']))):
                raise ValueError('invalid GOP1 sample')
            written = sum(w['bytes'] for f in pending for w in f['writes'])
            if written != int(fields[4]):
                raise ValueError('trace disagrees with present_bytes')
            restore = sum((union_pixels(f['previous'] + f['draw'], *size) -
                           union_pixels(f['draw'], *size)) // 2 for f in pending)
            samples.append(dict(frames=pending, us=0 if fields[3] == 'FAILED' else int(fields[3]),
                                rc=int(fields[3] == 'FAILED' or any('failed' in f for f in pending)),
                                commits=int(fields[5]),
                                hw_ops=int(fields[6]), restore_rect_estimate_bytes=restore))
            if direction:
                samples[-1]['direction'] = direction[0]
            pending = None
        elif fields[:2] == ['G5M1', 'map']:
            if mapping is not None:
                raise ValueError('multiple benchmark sessions')
            mapping = dict(attribute=fields[2], pitch=int(fields[3]),
                           offset=int(fields[4]), span=int(fields[5]))
        elif fields[:2] == ['G5M1', 'done']:
            if mapping is None or completed_groups is not None or len(fields) != 3:
                raise ValueError('unexpected G5m completion')
            completed_groups = int(fields[2])
        elif fields[:2] == ['G5M1', 'invalid']:
            raise ValueError('G5m preflight transfer failed')
        elif fields[0] == 'G5M1':
            if mapping is None or mapping['attribute'] != 'WC':
                raise ValueError('missing WC mapping')
            if completed_groups is not None:
                raise ValueError('group after G5m completion')
            direction, w, h, pitch, offset, route, index, count, us, rc, diff, guard, sync = fields[1:]
            groups.append(dict(direction=direction, w=int(w), h=int(h), pitch=int(pitch),
                               offset=int(offset), route=route, group=int(index), count=int(count),
                               us=int(us), rc=int(rc), diff=int(diff), guard_diff=int(guard),
                               sync=int(sync)))
    if active is not None or pending is not None:
        raise ValueError('truncated input')
    return dict(size=size, format=pixel_format, operation=operation, timeout_ticks=timeout_ticks, samples=samples,
                observed=sorted(observed), observed_counts=[[*key, observed[key]] for key in sorted(observed)],
                groups=groups, mapping=mapping, completed_groups=completed_groups)


def s1_decode(lines, size):
    """Keep RLE evidence compact; feed only production windows to the GOP1 decoder."""
    measured, points, clocks, markers = [], [], [], []
    method = None
    timing_mode = None
    phases = []
    cycle = 0
    initial_clock = route = next_commit = None
    commits = []
    window = None
    started = done = False
    last = None
    writes = []
    planes = rect_kind = None
    sequence = 0
    boundary = 0
    windows = [*range(0x4000, 0x400a), *range(50)]
    for line in lines:
        f = line.split()
        if not f:
            continue
        if f[:2] == ['S1', 'start']:
            if started:
                raise ValueError('duplicate session')
            started = int(f[2])
        elif f[:2] == ['S1', 'method']:
            if not started or done or method is not None or int(f[2]) not in range(8):
                raise ValueError('invalid replay method')
            method = int(f[2])
        elif f in (['S1', 'record'], ['S1', 'replay']):
            if not started or done or route:
                raise ValueError('unexpected clock route')
            route = f[1]
        elif f[:2] == ['S1', 'done']:
            if list(map(int, f[2:])) != [sequence, next_commit]:
                raise ValueError('session totals mismatch')
            if done or window is not None or boundary != len(windows):
                raise ValueError('incomplete windows')
            done = True
        elif f[:2] == ['S1', 'cycle']:
            if int(f[2]) <= cycle or not started or done:
                raise ValueError('cycle sequence')
            cycle = int(f[2])
        elif f[:2] == ['S1', 'initial-clock'] and initial_clock is None:
            initial_clock = ' '.join(f[2:])
        elif f[:2] == ['S1', 'clock']:
            if not started or done or not cycle or (clocks and clocks[-1][0] >= cycle):
                raise ValueError('invalid clock cycle')
            clocks.append([cycle, int(f[2])])
        elif f[:1] == ['S1']:
            raise ValueError('invalid session marker')
        elif f[:2] == ['GXT1', 'overflow'] and started and not done:
            raise ValueError('trace overflow')
        elif f[0] == 'GXT1' and started and not done:
            if f[1] in ('begin', 'end'):
                index = int(f[2])
                if boundary >= len(windows) or index != windows[boundary]:
                    raise ValueError('input sequence')
                if f[1] == 'begin' and window is None:
                    window = index
                elif f[1] == 'end' and window == index:
                    boundary += 1
                    window = None
                else:
                    raise ValueError('input boundary')
                markers.append([cycle, f[1], index])
                if index < 50:
                    measured.append(line)
            elif f[1] == 'pixels':
                if last is None or 'image' in last or len(f) != 4:
                    raise ValueError('unpaired snapshot')
                last['image'] = f[2:]
            else:
                kind, commit, display, origin, w, h, count, page = map(int, f[1:])
                last = None
                if kind == 9:
                    next_commit = commit
                if kind == 0:
                    if commit != next_commit:
                        raise ValueError('commit sequence')
                    next_commit = (commit + 1) & 0xffffffff
                    commits.append([window, cycle, commit])
                if kind in (11, 7, 12) and commit != next_commit:
                    raise ValueError('flip commit mismatch')
                if kind in (7, 9, 10, 11, 12):
                    if [w, h] != size or not 0 <= origin < h or page not in (0, 1):
                        raise ValueError('invalid scan geometry')
                    if kind == 11:
                        sequence += 1
                    if kind != 7 and count != sequence:
                        raise ValueError('skipped or duplicate flip')
                    last = dict(key=[kind, commit, display, origin, page, cycle, window])
                    if kind == 7:
                        if ((method is not None or rect_kind == 14) and planes is None or
                                rect_kind == 3 and planes is not None):
                            raise ValueError('missing or mixed plane totals')
                        rect_kind = None
                        if planes is not None:
                            values = [p['bytes'] for p in planes]
                            if (planes[0]['page'] != page or sum(values) != count or
                                    not method and (method is None or started in (2, 3) or writes) and
                                    values != [sum(w*h//8 for _, _, w, h, _ in writes)]*4):
                                raise ValueError('flip transfer byte count mismatch')
                            last['plane_bytes'] = values
                            planes = None
                        elif count != sum(w*h//2 for _, _, w, h, _ in writes):
                            raise ValueError('flip transfer byte count mismatch')
                        last['writes'], writes = writes, []
                    points.append(last)
                elif kind in (15, 16):
                    post = points[-1]
                    if post['key'][:2] != [12, commit] or method is None:
                        raise ValueError('unpaired transfer cost')
                    if kind == 15:
                        if page != post['key'][4] or 'cost' in post or min(display, origin, w, h, count) < 0:
                            raise ValueError('invalid transfer cost')
                        post['cost'] = dict(compared=display, spans=origin, prepare_us=w,
                                            compare_us=h, copy_us=count)
                    else:
                        c = post.get('cost', {})
                        if (display != method or origin or h or w not in (0, started) or
                                timing_mode not in (None, w) or
                                'transfer_us' in c or 'copy_us' not in c or
                                c['prepare_us'] + c['compare_us'] + c['copy_us'] > count):
                            raise ValueError('invalid transfer timing')
                        timing_mode = w
                        if w in (1, 2, 3) and any(c[k] for k in ('prepare_us', 'compare_us', 'copy_us')):
                            raise ValueError('unexpected transfer breakdown')
                        c.update(transfer_us=count, flip_us=page)
                elif kind == 13:
                    if planes is not None or commit != next_commit:
                        raise ValueError('duplicate or misplaced plane totals')
                    planes = plane_totals([display, origin, w, h], page)
                elif kind in (3, 14):
                    if rect_kind not in (None, kind) or commit != next_commit or page not in (0, 1):
                        raise ValueError('mixed or misplaced copy rectangles')
                    rect_kind = kind
                    expected_count = w*h//8 if kind == 3 else 0
                    if count != expected_count or not (0 <= display < size[0] and 0 < w <= size[0]-display
                            and display % 16 == w % 16 == 0 and 0 <= origin < size[1] and 0 < h <= size[1]):
                        raise ValueError('invalid plane transfer')
                    writes.append([display, origin, w, h, page])
                if (kind < 9 or kind == 13) and window is not None and window < 50:
                    measured.append(line)
        elif f[0] == 'GOP-phase':
            index, wm, client, halt, present = map(int, f[1:])
            if index != len(phases) or min(wm, client, halt, present) < 0:
                raise ValueError('invalid input timing')
            phases.append(dict(wm_us=wm, client_us=client, halt_us=halt, present_us=present))
        elif f[0] == 'GOP1':
            if 'warm' in f and 'FAILED' in f:
                raise ValueError('warmup failed')
            measured.append(line)
    if not done or not started or not initial_clock or not route or writes or planes is not None:
        raise ValueError('incomplete session')
    run = serial_trace(measured, size, 'PLANAR4')
    kinds = [point['key'][0] for point in points]
    if kinds != [9, 10] + [11, 7, 12] * sequence:
        raise ValueError('incomplete flip observations')
    for sample in run['samples']:
        if sample['commits'] != len(sample['frames']):
            raise ValueError('GOP1 commit count mismatch')
    if method is not None:
        if any('transfer_us' not in p.get('cost', {}) for p in points if p['key'][0] == 12):
            raise ValueError('incomplete transfer costs')
        if started == 5 or timing_mode == 0:
            for sample, phase in zip(run['samples'], phases, strict=True):
                if not sample['rc'] and sum(phase.values()) != sample['us']:
                    raise ValueError('input phase sum disagrees with GOP1')
                sample['phase'] = phase
        elif phases:
            raise ValueError('unexpected input phase breakdown')
        if started == 1 and timing_mode == 1 and any(p.get('writes') for p in points):
            raise ValueError('rectangle observations in outer timing run')
        run['timing'] = {1: 'outer', 5: 'detail'}.get(timing_mode, 'legacy' if timing_mode == 0 else None)
        run['method'] = method
    run.update(route=route, commits=commits, mode=started, points=points, markers=markers, clocks=clocks, cycles=cycle, initial_clock=initial_clock)
    return run


def planar_bounds(d, h, e):
    """Count changed plane bytes, aligned plane words and four-plane words."""
    if len(d) != len(h) or len(d) != len(e) or len(d) % 16:
        raise ValueError('incomplete planar words')
    length = len(d)
    d, h, e = (int.from_bytes(v, 'little') for v in (d, h, e))
    diff, new = d ^ e, h ^ e
    r, n = diff & ~new, diff & new
    result = {}
    for name, pixels, unit in [('byte', 8, 1), ('word', 16, 2), ('group', 16, 8)]:
        mask = int.from_bytes((b'\x0f' + bytes(pixels - 1)) * (length // pixels), 'little')
        def occupied(bits):
            for stride in (1, 2, 4, 8):
                if stride < pixels:
                    bits |= bits >> (8 * stride)
            bits &= mask
            if name == 'group':
                bits = (bits | bits >> 1 | bits >> 2 | bits >> 3) & (mask // 15)
            return bits
        a, b = occupied(r), occupied(n)
        restore, draw, mixed = ((v.bit_count() * unit) for v in (a & ~b, b & ~a, a & b))
        result[name] = dict(total=restore + draw + mixed, restore_only=restore,
                            draw_only=draw, mixed=mixed, restore=restore + mixed, draw=draw + mixed)
        result[name]['plane_bytes'] = ([result[name]['total'] // 4] * 4 if name == 'group' else
                                       [((a | b) & ((mask // 15) << p)).bit_count() * unit for p in range(4)])
    return result


def costs(run):
    timing = run.get('timing')
    if timing not in ('outer', 'detail', 'legacy') or 'method' not in run or len(run['samples']) != 50:
        raise ValueError('expected 50 timing inputs with transfer costs')
    pages = defaultdict(list)
    if any(s['rc'] for s in run['samples']):
        raise ValueError('failed timing input')
    inputs = [dict(s.get('phase', {}), input_us=s['us'], transfer_us=0, flip_us=0) for s in run['samples']]
    for j, point in enumerate(run['points']):
        kind, _, _, _, page, _, window = point['key']
        if kind != 12 or window is None or window >= 50:
            continue
        c = point['cost'].copy()
        if timing == 'outer':
            for key in ('prepare_us', 'compare_us', 'copy_us'):
                del c[key]
        written = sum(run['points'][j-1]['plane_bytes'])
        pages[page].append(dict(c, vram_write=written, vram_read=c['compared'],
                                ram_read=written+c['compared'], ram_write=0))
        row = inputs[window]
        row['transfer_us'] += c['transfer_us']
        row['flip_us'] += c['flip_us']
        if timing != 'outer':
            row['present_us'] -= c['transfer_us'] + c['flip_us']
            if row['present_us'] < 0:
                raise ValueError('kernel time exceeds measured present calls')
    def percentiles(rows):
        return {k: [percentile([r[k] for r in rows], q) for q in (50, 95)] for k in rows[0]}
    return dict(method=run['method'], timing=timing, operation=run['operation'], inputs=inputs,
                input_p50_p95=percentiles(inputs), summary=summary(run),
                pages={p: dict(totals={k: sum(r[k] for r in rows) for k in rows[0]},
                               flip_p50_p95=percentiles(rows)) for p, rows in pages.items()})


def initial_seconds(display):
    match = re.fullmatch(r'([01][0-9]|2[0-3]):([0-5][0-9])', display or '')
    if match:
        hour, minute = map(int, match.groups())
    else:
        match = re.fullmatch(r'([1-9]|1[0-2]):([0-5][0-9]) (AM|PM)', display or '')
        if not match:
            raise ValueError('invalid initial clock display')
        hour = int(match[1]) % 12 + 12 * (match[3] == 'PM')
        minute = int(match[2])
    return hour * 3600 + minute * 60


def clock_file(run):
    if run['route'] != 'record':
        raise ValueError('expected a recorded clock')
    start = initial_seconds(run.get('initial_clock'))
    return (struct.pack('<4sI', b'S1C1', start) +
            b''.join(struct.pack('<II', cycle, epoch) for cycle, epoch in run['clocks']))


def lower(recorded, before, pixels, reference, after=False):
    if recorded.get('route') != 'record' or recorded.get('mode') != 1:
        raise ValueError('expected before recording as baseline')
    runs = [before, pixels, reference]
    for field in ('operation', 'inputs', 'size', 'format', 'machine', 'initial'):
        if any(run[field] != recorded[field] for run in runs):
            raise ValueError('different run identity')
    if before['mode'] not in (1, 5) or [pixels['mode'], reference['mode']] != [2, 3]:
        raise ValueError('incorrect capture modes')
    if [r['route'] for r in runs] != ['replay' if after else 'record', 'replay', 'replay']:
        raise ValueError('incorrect clock route')
    initial_seconds(recorded.get('initial_clock'))
    keys = [p['key'] for p in recorded['points']]
    for run in runs:
        if ([p['key'] for p in run['points']] != keys or
            any(run[k] != recorded[k] for k in ('commits', 'markers', 'clocks', 'cycles', 'initial_clock'))):
            raise ValueError('different flip or clock sequence')
    def baseline(run):
        if len(run['samples']) != 50 or any(s['rc'] for s in run['samples']):
            raise ValueError('incomplete production inputs')
        return [(r['P'], [f['page'] for f in s['frames'] if 'page' in f])
                for s, r in zip(run['samples'], s1(run))]
    base = baseline(recorded)
    if any(baseline(run) != base for run in runs):
        raise ValueError('different input P or pages')
    method = before.get('method', 0)
    if method != pixels.get('method', 0) or reference.get('method', 0):
        raise ValueError('different pixel replay method')
    width, height = recorded['size']
    def image(point):
        pair = []
        for encoded in point['image']:
            raw = bytes.fromhex(encoded)
            if len(raw) % 2 or 0 in raw[::2] or sum(raw[::2]) != width * height or max(raw[1::2]) > 15:
                raise ValueError('invalid plane image')
            pair.append(b''.join(bytes([v]) * n for n, v in zip(raw[::2], raw[1::2])))
        return pair
    banks, rows = {}, []
    expected = None
    kinds = [key[0] for key in keys]
    if kinds[:2] != [9, 10] or kinds[2:] != [11, 7, 12] * ((len(keys)-2)//3):
        raise ValueError('missing flip observation')
    for i, (kind, commit, display, origin, page, cycle, window) in enumerate(keys):
        if kind == 7:
            continue
        scan, client = image(pixels['points'][i])
        ref, ref_client = image(reference['points'][i])
        if client != ref_client or (kind != 11 and scan != ref):
            raise ValueError('reference pixel difference')
        offset = width * origin
        physical = scan[-offset:] + scan[:-offset] if offset else scan
        if kind in (9, 10):
            if (page in banks or (kind == 9 and (display != page or scan != client)) or
                (kind == 10 and (display != visible or client != expected))):
                raise ValueError('invalid initial pages')
            banks[page] = physical
            if kind == 9:
                expected, visible = scan, page
        elif kind == 11:
            if page != visible ^ 1 or display != visible or banks[page] != physical:
                raise ValueError('incorrect pre-store page')
            bounds = planar_bounds(scan, expected, client)
            if window is not None and window < 50 and base[window][0] == 0 and bounds['byte']['draw']:
                raise ValueError('new drawing in zero-P input')
            target, pre = scan, client
        else:
            prekey, flip = keys[i-2:i]
            if (prekey[1:2]+prekey[3:] != keys[i][1:2]+keys[i][3:] or
                flip[1:2]+flip[3:] != keys[i][1:2]+keys[i][3:] or
                display != page or scan != client or scan != pre):
                raise ValueError('incorrect post-flip pixels or position')
            writes = pixels['points'][i-1]['writes']
            if (reference['points'][i-1]['writes'] != [[0, origin, width, height, page]] or
                    before.get('timing') not in ('outer', 'detail') and writes != before['points'][i-1]['writes'] or
                    any(w[-1] != page for w in writes)):
                raise ValueError('incorrect reference or target writes')
            flip_point = pixels['points'][i-1]
            actual = flip_point.get('plane_bytes')
            if actual != before['points'][i-1].get('plane_bytes'):
                raise ValueError('different plane totals in timing and pixel runs')
            written = sum(actual) if actual is not None else sum(w*h//2 for _, _, w, h, _ in writes)
            rows.append(dict(input=window, cycle=cycle, commit=commit, flip=(i-1)//3,
                             display=display, page=page, origin=origin, bytes=written, plane_bytes=actual,
                             restore_required_bytes=bounds['byte']['restore'], bounds=bounds,
                             P=base[window][0] if window is not None and window < 50 else None))
            if method:
                if actual is None or writes:
                    raise ValueError('missing sparse transfer totals')
                grain = 'group' if method in (1, 2, 5) else 'word' if method in (3, 6) else 'byte'
                if any(a < b for a, b in zip(actual, bounds[grain]['plane_bytes'], strict=True)):
                    raise ValueError('plane totals below pixel lower bound')
                if rows[-1]['P'] == 0:
                    # Each plane byte is visited once; the validated POST proves coverage.
                    rows[-1]['stores'] = {grain: dict(missing=0, duplicate=0,
                        outside=written-bounds[grain]['restore'])}
            elif rows[-1]['P'] == 0:
                covered = bytearray(width*height)
                for x, physical_y, w, h, _ in writes:
                    for dy in range(h):
                        start = (physical_y + dy - origin) % height * width + x
                        covered[start:start+w] = bytes([1])*w
                unique = sum(covered)//2
                remaining = bytes(e if hit else d for e, d, hit in zip(client, target, covered))
                missing = planar_bounds(remaining, client, client)
                rows[-1]['stores'] = {g: dict(missing=missing[g]['total'], duplicate=written-unique,
                    outside=unique-bounds[g]['restore']+missing[g]['total']) for g in bounds}
            expected, visible, banks[page] = scan, page, physical
    totals = {}
    denominator = sum(p for p, _ in base)
    for name in ('byte', 'word', 'group'):
        totals[name] = {}
        for interval in ('production', 'outside', 'warmup', 'gap'):
            selected = [row['bounds'][name] for row in rows if (row['P'] is not None) == (interval == 'production')]
            if interval in ('warmup', 'gap'):
                selected = [row['bounds'][name] for row in rows if row['P'] is None and
                            (row['input'] is None) == (interval == 'gap')]
            sums = {k: sum(row[k] for row in selected) for k in ('total','restore_only','draw_only','mixed','restore','draw')}
            if interval == 'production' and denominator:
                sums.update({k+'_ratio': 2*sums[k]/denominator for k in ('total', 'restore')})
            totals[name][interval] = sums
    return dict(operation=recorded['operation'], machine=recorded['machine'], initial=recorded['initial'],
                P=denominator, flips=rows, totals=totals)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stage', choices=['s1', 'costs', 'compare', 'summary', 'g5m', 'decode', 'retry', 's1decode', 'clock', 'lower'])
    parser.add_argument('trace', type=argparse.FileType('r'))
    parser.add_argument('--machine', help='machine and video configuration for replay comparison')
    parser.add_argument('--initial', help='identifier of the saved initial state and input script')
    parser.add_argument('--size', type=int, nargs=2, metavar=('WIDTH', 'HEIGHT'))
    parser.add_argument('--format', choices=['PLANAR4', 'INDEX8'])
    parser.add_argument('--runs', nargs=3, type=argparse.FileType('r'), metavar=('BEFORE','PIXELS','REFERENCE'))
    parser.add_argument('--after', action='store_true', help='require replay in the timing run')
    args = parser.parse_args()
    if args.stage == 'clock':
        import sys
        sys.stdout.buffer.write(clock_file(json.load(args.trace)))
        raise SystemExit
    if args.stage == 'lower':
        if not args.runs:
            parser.error('lower requires --runs BEFORE PIXELS REFERENCE')
        print(json.dumps(lower(*(json.load(f) for f in [args.trace, *args.runs]), after=args.after)))
        raise SystemExit
    if args.stage in ('decode', 's1decode'):
        if not args.size or min(args.size) <= 0 or not args.format:
            parser.error('decode requires --size WIDTH HEIGHT and --format')
        run = (s1_decode(args.trace, args.size) if args.stage == 's1decode' else
               serial_trace(args.trace, args.size, args.format))
        if args.machine and args.initial:
            run.update(machine=args.machine, initial=args.initial,
                       inputs=[[run['operation'], i] + ([sample['direction']] if 'direction' in sample else [])
                               for i, sample in enumerate(run['samples'])])
        print(json.dumps(run))
        raise SystemExit
    print(json.dumps({'s1': s1, 'costs': costs, 'summary': summary, 'compare': compare, 'g5m': g5m, 'retry': retry}[args.stage](json.load(args.trace)), indent=2))
