#!/usr/bin/env python3
"""Mozc の読みと表記を OS32 の単文節辞書に変換する。"""
import argparse
from datetime import datetime, timezone
import hashlib
import lzma
import os
from pathlib import Path
import sqlite3
import struct

PAGE_SIZE = 1024
RESERVE_KB = 192
CACHE_PAGES = 16
DEFAULT_INPUT = Path(__file__).resolve().parents[1] / 'assets/mozc'
COST_LIMIT = {'S': 5500, 'M': 6000, 'L': 6500}
CONNECTION = 'connection_single_column.txt.xz'


def read_bos(input_dir):
    with lzma.open(input_dir / CONNECTION, 'rt') as lines:
        nid = int(next(lines))
        return [int(next(lines)) for _ in range(nid)]


def mozc_rows(input_dir, variant, max_yomi_bytes=31):
    for part in ('c6500', 'keep'):
        if part == 'keep' and variant == 'S':
            continue
        path = input_dir / f'dictionary_oss.{part}.tsv.xz'
        with lzma.open(path, 'rt', encoding='utf-8') as lines:
            for line in lines:
                y, left, right, raw, k = line.rstrip('\n').split('\t')[:5]
                cost = int(raw)
                if part == 'c6500' and cost > COST_LIMIT[variant]:
                    continue
                if len(y.encode()) > max_yomi_bytes or len(k.encode()) > 31:
                    continue
                try:
                    y.encode('cp932')
                    k.encode('cp932')
                except UnicodeEncodeError:
                    continue
                yield y, k, int(left), int(right), cost


def load_mozc(input_dir, variant):
    best = {}
    bos = read_bos(input_dir)
    for y, k, left, _, cost in mozc_rows(input_dir, variant):
        # 単語だけを打つので、文頭に来る時の連接コストを足して並べる
        cost += bos[left]
        best[y, k] = min(cost, best.get((y, k), cost))
    return sorted((y, k, 0, min(c + (20000 if k == y else 0), 60000))
                  for (y, k), c in best.items())


def dict_checksum(cur):
    digest = hashlib.sha256()
    for yomi, kanji, pos_id, cost in cur.execute(
            'SELECT yomi, kanji, pos_id, cost FROM dict '
            'ORDER BY yomi COLLATE BINARY, kanji COLLATE BINARY, pos_id, cost'):
        for value in (yomi, kanji):
            encoded = value.encode('utf-8')
            digest.update(struct.pack('>I', len(encoded)))
            digest.update(encoded)
        digest.update(struct.pack('>ii', pos_id, cost))
    return 'sha256:' + digest.hexdigest()


def create_db(entries, output_path, variant, input_dir):
    original = (input_dir / 'LICENSE').read_text(encoding='utf-8')
    if not original.strip():
        raise ValueError("empty Mozc license")
    epoch = int(os.environ.get('SOURCE_DATE_EPOCH', '0'))
    date = datetime.fromtimestamp(epoch, timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')
    if CACHE_PAGES * PAGE_SIZE > RESERVE_KB * 1024:
        raise ValueError('cache exceeds dictionary reservation')
    if os.path.exists(output_path):
        os.remove(output_path)

    conn = sqlite3.connect(output_path)
    cur = conn.cursor()

    cur.execute(f"PRAGMA page_size = {PAGE_SIZE}")
    cur.execute("PRAGMA user_version = 1")

    cur.execute("""
        CREATE TABLE dict (
            yomi TEXT NOT NULL, kanji TEXT NOT NULL, pos_id INTEGER, cost INTEGER,
            PRIMARY KEY(yomi, kanji)
        ) WITHOUT ROWID
    """)
    cur.executemany('INSERT INTO dict VALUES (?, ?, ?, ?)', entries)
    final_count = len(entries)
    checksum = dict_checksum(cur)
    metadata = {
        'format_version': '1', 'min_fep_version': '1',
        'dict_id': 'mozc-oss', 'kind': 'system', 'language': 'ja',
        'charset': 'UTF-8', 'variant': variant, 'source': 'Mozc',
        'source_version': 'snapshot-2026-12-23', 'license': original, 'attribution': original,
        'build_tool': 'fep_to_sqlite.py/2', 'build_date': date,
        'entry_count': str(final_count), 'pos_table_version': '1',
        'cost_scale': 'mozc-raw-kana-v1',
        'mem_reserve_kb': str(RESERVE_KB), 'cache_pages': str(CACHE_PAGES),
        'checksum': checksum,
    }
    cur.execute('CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT NOT NULL)')
    cur.executemany('INSERT INTO meta(key, value) VALUES (?, ?)', metadata.items())
    conn.commit()

    cur.execute("VACUUM")
    conn.close()

    size = os.path.getsize(output_path)
    print(f"  {output_path}: {final_count:,} entries, {size:,} bytes")


def main():
    parser = argparse.ArgumentParser(
        description="OS32 FEP Dictionary Compiler (SQLite)")
    parser.add_argument("-i", "--input", type=Path, default=DEFAULT_INPUT,
                        help="Mozc ディレクトリ")
    parser.add_argument("-o", "--output", default="assets/fep.db",
                        help="出力DBファイル (デフォルト: assets/fep.db)")
    parser.add_argument("--all", action="store_true",
                        help="S/M/L 全サイズバリアントを生成")
    parser.add_argument("--size", choices=['S', 'M', 'L'], default='M',
                        help="生成するサイズバリアント (デフォルト: M)")
    args = parser.parse_args()

    print("=== OS32 FEP Dictionary Builder (SQLite) ===")
    print(f"Input: {args.input}")

    for variant in COST_LIMIT if args.all else [args.size]:
        path = Path(args.output)
        if variant != 'M':
            path = path.with_name(f'{path.stem}_{variant.lower()}.db')
        create_db(load_mozc(args.input, variant), path, variant, args.input)


if __name__ == "__main__":
    main()
