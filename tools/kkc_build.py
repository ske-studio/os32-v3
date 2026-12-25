#!/usr/bin/env python3
"""Mozc の抽出行から KKD1 と KKC1 を作る。"""
import argparse
from collections import Counter
import lzma
from pathlib import Path
from struct import pack
from zlib import crc32

DEFAULT_INPUT = Path(__file__).resolve().parents[1] / 'assets/mozc'
CONNECTION = 'connection_single_column.txt.xz'


def read_bos(input_dir):
    with lzma.open(input_dir / CONNECTION, 'rt') as lines:
        nid = int(next(lines))
        return [int(next(lines)) for _ in range(nid)]


def mozc_rows(input_dir, max_yomi_bytes):
    for part in ('c6500', 'keep'):
        path = input_dir / f'dictionary_oss.{part}.tsv.xz'
        with lzma.open(path, 'rt', encoding='utf-8') as lines:
            for line in lines:
                y, left, right, raw, k = line.rstrip('\n').split('\t')[:5]
                cost = int(raw)
                if part == 'c6500' and cost > 6000:
                    continue
                if len(y.encode()) > max_yomi_bytes or len(k.encode()) > 31:
                    continue
                try:
                    y.encode('cp932')
                    k.encode('cp932')
                except UnicodeEncodeError:
                    continue
                yield y, k, int(left), int(right), cost


BLOCK = 1024
HEADER = 128
MAX_KEY = 12
SCALE = 64
INDEPENDENT = set('名詞 動詞 形容詞 副詞 連体詞 接続詞 感動詞 接頭詞 フィラー 記号 その他'.split())


def encode_key(yomi):
    key = bytearray()
    for c in yomi:
        if c == 'ー':
            key.append(0x57)
        elif 'ぁ' <= c <= 'ゖ':
            key.append(ord(c) - 0x3040)
        else:
            return None
    return bytes(key)


def words(source, nid):
    best = {}
    for y, k, left, right, cost in mozc_rows(source, MAX_KEY * 3):
        if len(y) > MAX_KEY:
            continue
        key = encode_key(y)
        if not key:
            continue
        surface = k.encode()
        if len(surface) > 6 * len(key) or not (0 <= left < nid and 0 <= right < nid):
            raise ValueError((y, k, left, right))
        item = key, surface, left, right
        best[item] = min(cost, best.get(item, cost))
    for key, surface, left, right in sorted(best):
        cost = best[key, surface, left, right]
        ids = pack('<H', left | 0x8000) if left == right else pack('<HH', left, right)
        yield key, bytes([len(surface)]) + surface + ids + pack('<H', cost)


def dictionary(source, bos, stamp):
    offsets, heap, data = bytearray(), bytearray(), bytearray()
    block = bytearray()
    previous = b''
    count = span = 0
    for key, word in words(source, len(bos)):
        common = 0
        while common < min(len(previous), len(key)) and previous[common] == key[common]:
            common += 1
        extra = 0 if key == previous else 3 + len(key) - common
        if len(block) + extra + len(word) >= BLOCK:
            data.extend((block + b'\xff').ljust(BLOCK, b'\0'))
            block.clear()
            common = 0
        if not block:
            offsets.extend(pack('<H', len(heap)))
            heap.append(len(key))
            heap.extend(key)
        if not block or key != previous:
            span = span + 1 if key == previous else 1
            if span > 2:
                raise ValueError('reading spans more than two blocks')
            block.extend((common, len(key) - common))
            block.extend(key[common:])
            count_at = len(block)
            block.append(0)
        block[count_at] += 1
        block.extend(word)
        previous = key
        count += 1
    if block:
        data.extend((block + b'\xff').ljust(BLOCK, b'\0'))
    idx = HEADER + 2 * len(bos)
    data_off = (idx + len(offsets) + len(heap) + BLOCK - 1) // BLOCK * BLOCK
    header = pack('<4s4H5I48s48s', b'KKD1', 1, 1, len(offsets)//2, idx,
                  idx + len(offsets), len(heap), data_off, count, stamp,
                  b'mozc-oss', b'snapshot-2026-12-23')
    head = header + pack(f'<{len(bos)}H', *bos) + offsets + heap
    print(f'{count} words, {len(data)//BLOCK} blocks, {len(offsets)+len(heap)} index bytes, '
          f'{len(head)} resident bytes')
    return head.ljust(data_off, b'\0') + data


def flags(fields):
    pos, sub = fields[:2]
    return ((pos in INDEPENDENT and sub not in ('非自立', '接尾'))
            | (pos == '接頭詞') << 1
            | (pos == '名詞' and sub == '数') << 2
            | (pos == '名詞' and sub == 'サ変接続') << 3
            | (pos == '動詞' and sub == '自立' and 'サ変' in fields[4]) << 4)


def connection(source, ids, stamp):
    tags = []
    for line in ids.decode().splitlines():
        i, tag = line.split(' ', 1)
        if int(i) != len(tags):
            raise ValueError(line)
        tags.append(tag)
    n = len(tags)
    header = pack('<4s7H2xI24s16x', b'KKC1', 1, 1, n, SCALE,
                  tags.index('名詞,一般,*,*,*,*,*'), tags.index('名詞,数,*,*,*,*,*'),
                  3000, stamp, b'mozc-oss')
    kinds = bytes(flags(tag.split(',')) for tag in tags)
    rows, bits, ranks, values = (bytearray() for _ in range(4))
    with lzma.open(source / CONNECTION) as lines:
        if int(next(lines)) != n:
            raise ValueError('id count')
        for _ in range(n):
            row = [max(0, min(255, (int(next(lines)) + SCALE//2) // SCALE)) for _ in range(n)]
            default = Counter(row).most_common(1)[0][0]
            start = len(values)
            rows.extend(pack('<IB', start, default))
            mask = 0
            for col, value in enumerate(row):
                if col % 64 == 0:
                    ranks.extend(pack('<H', len(values) - start))
                if value != default:
                    mask |= 1 << col
                    values.append(value)
            bits.extend(mask.to_bytes(4 * ((n + 31)//32), 'little'))
        if lines.read(1):
            raise ValueError('extra cells')
    print(f'{n} rows, {len(values)} exceptions')
    return header + kinds + rows + bits + ranks + values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('-i', type=Path, default=DEFAULT_INPUT)
    parser.add_argument('-o', type=Path, nargs=2, required=True, metavar=('DIC', 'CON'))
    args = parser.parse_args()
    ids = (args.i / 'id.def').read_bytes()
    stamp = crc32(ids)
    args.o[0].write_bytes(dictionary(args.i, read_bos(args.i), stamp))
    args.o[1].write_bytes(connection(args.i, ids, stamp))


if __name__ == '__main__':
    main()
