"""Check the SLACK diagnostic against the candidate GNU ld map."""
import ast
import operator
import re


def bounds(map_text):
    resident = re.findall(r'^\s*(0x[0-9a-fA-F]+)\s+__kernel_resident_end = \.$',
                          map_text, re.M)
    assertions = re.findall(r'^\s*0x0*1\s+ASSERT \(\((.+) <= (.+)\), resident chain exceeds SLACK ceiling\)$',
                            map_text, re.M)
    if len(resident) != 1 or len(assertions) != 1:
        raise ValueError('missing or ambiguous SLACK map layout')

    def value(node):
        if isinstance(node, ast.Constant) and type(node.value) is int:
            return node.value
        if isinstance(node, ast.Name) and node.id == '__kernel_resident_end':
            return int(resident[0], 16)
        ops = {ast.Add: operator.add, ast.Sub: operator.sub, ast.BitAnd: operator.and_}
        if isinstance(node, ast.BinOp) and type(node.op) in ops:
            return ops[type(node.op)](value(node.left), value(node.right))
        raise ValueError('unsupported SLACK map expression')

    first, end = (value(ast.parse(expr, mode='eval').body) for expr in assertions[0])
    if not 0 <= first <= end or (first | end) % 4096:
        raise ValueError('invalid SLACK map bounds')
    return first // 4096, end // 4096


def verify_slack(map_text, log, mode):
    first, end = bounds(map_text)
    records = [line for line in log.splitlines() if line.startswith('[selftest] slack')]
    expected = [f'[selftest] slack mode={mode}']
    if first == end:
        expected.append(f'[selftest] slack_first first={first} end={end} empty')
    else:
        expected.append(f'[selftest] slack_first first={first} end={end} pfn={first} fail=0')
    if records[:1] != expected[:1]:
        raise ValueError('SLACK mode mismatch')
    if records[1:2] != expected[1:2]:
        raise ValueError('SLACK first-page evidence')
    if mode == 'weekly' and first < end:
        if len(records) < 3:
            raise ValueError('missing SLACK full-cycle evidence')
        match = re.fullmatch(r'\[selftest\] slack_cycle first=(\d+) end=(\d+) free=(\d+) '
                             r'busy=(\d+) taken=(\d+) fail=(\d+)', records[2])
        if not match:
            raise ValueError('malformed SLACK full-cycle evidence')
        lo, hi, free, busy, taken, fail = map(int, match.groups())
        if (lo, hi) != (first, end):
            raise ValueError('SLACK full-cycle bounds')
        if free + busy != end - first:
            raise ValueError('SLACK full-cycle page count')
        if fail or taken != free:
            raise ValueError('SLACK full-cycle allocation failure')
        expected.append(records[2])
    if records != expected:
        raise ValueError('unexpected SLACK records')
    return first, end
