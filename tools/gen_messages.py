"""Build OS32 message tables from a restricted gettext PO catalogue."""
import argparse
import json
from pathlib import Path
import re
import sqlite3
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
SPEC = re.compile(r'%(?:([1-9])\$)?[-0]*[0-9]*(l?[diuxX]|[sc])')
FIELDS = ('msgctxt', 'msgid', 'msgstr')


def read_po(path):
    rows = {}
    fields = {}
    limits = {}
    fuzzy = False

    def finish():
        nonlocal fuzzy, limits
        if fields:
            if fields.get('msgid') == '' and 'msgstr' in fields:
                pass  # gettext header
            elif tuple(fields) != FIELDS:
                raise ValueError('incomplete PO entry')
            else:
                scope, key, value = fields.values()
                if not re.fullmatch(r'common|app:[a-z0-9_]+', scope):
                    raise ValueError('invalid scope')
                if not re.fullmatch(r'[a-z0-9_.]{1,31}', key) or (scope, key) in rows:
                    raise ValueError(f'invalid or duplicate key {key}')
                rows[scope, key] = ('' if fuzzy else value, limits)
            fields.clear()
        limits = {}
        fuzzy = False

    try:
        for num, line in enumerate(path.read_text().splitlines(), 1):
            line = line.strip()
            if fields and (not line or line.startswith(('#', 'msgctxt '))):
                finish()
            if line.startswith('#,'):
                fuzzy |= 'fuzzy' in line[2:].replace(',', ' ').split()
            elif line.startswith('#. max-'):
                name, value = line[3:].split(':')
                if name not in ('max-cols', 'max-bytes'):
                    raise ValueError(name)
                limits[name] = int(value)
            elif not line or line.startswith(('#.', '#:', '#~')):
                continue
            else:
                match = re.fullmatch(r'(?:(msgctxt|msgid|msgstr)\s+)?(".*")', line)
                if not match or match[1] in fields or (not match[1] and not fields):
                    raise ValueError(f'unsupported syntax {line}')
                name = match[1] or next(reversed(fields))
                fields[name] = fields.get(name, '') + json.loads(match[2])
        finish()
    except ValueError as exc:
        raise ValueError(f'{path}:{num}: {exc}') from exc
    return rows


def arguments(text, translated):
    args = []
    pos = 0
    while (pos := text.find('%', pos)) >= 0:
        if text.startswith('%%', pos):
            pos += 2
            continue
        match = SPEC.match(text, pos)
        # The walker's 32-byte spec includes '%' and the terminating NUL.
        if not match or (match[1] and not translated) or len(match[0]) > (33 if match[1] else 31):
            raise ValueError(f'bad format {text}')
        args.append(match.groups())
        pos = match.end()
    if len(args) > 9 or (translated and len(args) > 1 and any(not n for n, _ in args)):
        raise ValueError(f'bad argument numbering {text}')
    return {(int(n or i), t.replace('i', 'd').replace('X', 'x')) for i, (n, t) in enumerate(args, 1)}


def symbol(key):
    return key.upper().replace('.', '_')


def number(key):
    return zlib.crc32(key.encode())


def validate(en, ja, root):
    if ja.keys() - en.keys():
        raise ValueError('unknown translation')
    used = set()
    for directory in (root / 'userland', root / 'sys/platform'):
        for path in directory.rglob('*'):
            if 'target' in path.parts:
                continue
            if path.name in ('platform_bootgfx.h', 'platform_install_layout.h', 'install_target.c') or (
                    directory.name == 'userland' and path.suffix in ('.c', '.h', '.inc', '.rs')):
                used.update(re.findall(r'\b(?:M_|m::)([A-Z0-9_]+)\b', path.read_text(errors='ignore')))
    for pair, (source, limits) in en.items():
        scope, key = pair
        target = ja.get(pair, ('', {}))[0]
        if not source or symbol(key) not in used:
            raise ValueError(f'empty or unused {pair}')
        if scope != 'common' and ('common', key) in en and not target:
            raise ValueError(f'missing override {pair}')
        expected = arguments(source, False)
        if target and arguments(target, True) != expected:
            raise ValueError(f'argument mismatch {pair}')
        target.encode('shift_jis')
        for text in (source, target):
            if '\x00' in text or len(text.encode()) > limits.get('max-bytes', float('inf')):
                raise ValueError(f'byte limit {pair}')
            if any(len(line.encode('shift_jis')) > limits.get('max-cols', float('inf'))
                   for line in text.splitlines()):
                raise ValueError(f'column limit {pair}')
    print('ja missing:', sum(not ja.get(pair, ('',))[0] for pair in en))


def emit(out, en, ja, rust):
    scopes = {'common'} | {s for s, _ in en}
    for scope in sorted(scopes):
        name = scope.split(':')[-1]
        if scope != 'common' and name == 'common':
            raise ValueError(scope)
        pairs = [p for p in en if p[0] in ('common', scope)]
        keys = {k for _, k in pairs}
        if len({number(k) for k in keys}) != len(keys) or len({symbol(k) for k in keys}) != len(keys):
            raise ValueError(f'collision in {scope}')
        cap = sum(9 + len(ja[p][0].encode()) for p in pairs if p in ja and ja[p][0])
        lines = ['#pragma once']
        if scope != 'common':
            lines.append('#include "msg_common.h"')
        lines.append(f'#define MSG_{name.upper()}_BUF_BYTES {cap}UL')
        rs = [f'pub const BUF_BYTES: usize = {cap};']
        for key in sorted(keys):
            pair = (scope, key)
            own = pair in en
            source = en[pair if own else ('common', key)][0]
            ident = symbol(key)
            literal = json.dumps(source, ensure_ascii=False)
            if own:
                if scope != 'common' and ('common', key) in en:
                    lines.append(f'#undef M_{ident}')
                lines.append(f'#define M_{ident} 0x{number(key):08X}UL, {literal}')
            if all(re.fullmatch(r'%(?:[1-9]\$)?[sdu]', match[0])
                   for text in (source, ja.get(pair if own else ('common', key), ('', {}))[0])
                   for match in SPEC.finditer(text.replace('%%', ''))):
                rs.append(f'pub const {ident}: Msg = Msg({number(key)}, concat!({literal}, "\\0").as_bytes());')
        (out / f'msg_{name}.h').write_text('\n'.join(lines) + '\n')
        if rust:
            (out / f'msg_{name}.rs').write_text('\n'.join(rs) + '\n')


def database(out, ja):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        path = Path(tmp) / 'messages.db'
        db = sqlite3.connect(path)
        try:
            db.executescript("""
                CREATE TABLE meta(schema_version INTEGER NOT NULL);
                INSERT INTO meta VALUES(1);
                CREATE TABLE messages(lang TEXT, scope TEXT, id INTEGER, key TEXT, text TEXT NOT NULL,
                                      PRIMARY KEY(lang, scope, id)) WITHOUT ROWID;
            """)
            for (scope, key), (value, _) in sorted(ja.items()):
                if value:
                    db.execute('INSERT INTO messages VALUES(?,?,?,?,?)',
                               ('ja', scope, number(key), key, value))
            db.commit()
        finally:
            db.close()
        path.replace(out / path.name)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, default=ROOT)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--rust', action='store_true')
    args = parser.parse_args()
    base = args.root / 'assets/i18n'
    en, ja = read_po(base / 'en.po'), read_po(base / 'ja.po')
    validate(en, ja, args.root)
    headers = args.out if args.rust else args.out / 'gen/i18n'
    headers.mkdir(parents=True, exist_ok=True)
    emit(headers, en, ja, args.rust)
    if not args.rust:
        database(args.out, ja)


if __name__ == '__main__':
    main()
