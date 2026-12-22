"""KKD1 / KKC1 の参照読み手。生成器と独立に byte 単位で復号する。"""
from itertools import groupby


def u16(data, p):
    return data[p] | data[p + 1] << 8


def u32(data, p):
    return u16(data, p) | u16(data, p + 2) << 16


def check(data, magic):
    if data[:4] != magic or u16(data, 4) != 1 or u16(data, 6) > 1:
        raise ValueError('format')


class Dictionary:
    def __init__(self, data):
        check(data, b'KKD1')
        self.data = data
        self.stamp = u32(data, 28)
        self.bos = [u16(data, p) for p in range(128, u16(data, 10), 2)]
        self.first = []
        heap = u32(data, 12)
        for i in range(u16(data, 8)):
            p = heap + u16(data, u16(data, 10) + 2 * i)
            self.first.append(data[p + 1:p + 1 + data[p]])
        if self.first and p + 1 + data[p] != heap + u32(data, 16):
            raise ValueError('index size')

    def words(self):
        count = 0
        for i, first in enumerate(self.first):
            start = u32(self.data, 20) + 1024 * i
            block = self.data[start:start + 1024]
            key = b''
            p = 0
            while block[p] != 255:
                common, size = block[p:p + 2]
                p += 2
                if not key and (common or block[p:p + size] != first):
                    raise ValueError('index key')
                key = key[:common] + block[p:p + size]
                y = ''.join('ー' if c == 87 else chr(0x3040 + c) for c in key)
                p += size
                n = block[p]
                p += 1
                for _ in range(n):
                    size = block[p]
                    p += 1
                    k = block[p:p + size].decode()
                    p += size
                    left = u16(block, p)
                    p += 2
                    if left & 0x8000:
                        left = right = left & 0x7fff
                    else:
                        right = u16(block, p)
                        p += 2
                    yield y, k, left, right, u16(block, p)
                    p += 2
                    count += 1
        if count != u32(self.data, 24):
            raise ValueError('word count')

    def candidates(self):
        for y, group in groupby(self.words(), lambda w: w[0]):
            best = {}
            for _, k, left, _, raw in group:
                cost = min(60000, raw + self.bos[left] + 20000 * (k == y))
                best[k] = min(cost, best.get(k, cost))
            yield y, sorted(best, key=lambda k: (best[k], k))[:32]


class Connection:
    def __init__(self, data, stamp):
        check(data, b'KKC1')
        if u32(data, 20) != stamp:
            raise ValueError('id hash')
        self.data = data
        self.n = n = u16(data, 8)
        self.scale = u16(data, 10)
        self.flags = data[64:64 + n]
        self.rows = 64 + n
        self.stride = 4 * ((n + 31) // 32)
        self.groups = (n + 63) // 64
        self.bits = self.rows + 5 * n
        self.ranks = self.bits + self.stride * n
        self.values = self.ranks + 2 * self.groups * n

    def cost(self, row, col):
        data = self.data
        p = self.rows + 5 * row
        base = self.bits + row * self.stride
        if not (data[base + col // 8] & (1 << (col % 8))):
            return data[p + 4] * self.scale
        group = col // 64
        rank = u16(data, self.ranks + 2 * (row * self.groups + group))
        for i in range(base + group * 8, base + col // 8):
            rank += data[i].bit_count()
        rank += (data[base + col // 8] & ((1 << (col % 8)) - 1)).bit_count()
        return data[self.values + u32(data, p) + rank] * self.scale
