use super::*;

pub struct Table<'a> {
    data: &'a [u8],
    rows: usize,
    bits: usize,
    stride: usize,
    ranks: usize,
    groups: usize,
    values: usize,
    pub noun: u16,
    pub number: u16,
    pub unknown: u16,
}
impl KkcSetup {
    pub fn table(&self) -> Result<Table<'_>, i32> {
        if self.conn.is_null() {
            return Err(FORMAT);
        }
        // head と同じく宿主が破棄まで保持する。
        let data = unsafe { slice::from_raw_parts(self.conn, self.conn_bytes as usize) };
        if data.len() < 64
            || &data[..4] != b"KKC1"
            || le16(data, 4) != 1
            || le16(data, 6) > 1
            || le16(data, 10) != 64
            || le32(data, 20) != le32(self.head(), 28)
        {
            return Err(FORMAT);
        }
        let n = le16(data, 8);
        let rows = 64 + n;
        let bits = rows + 5 * n;
        let stride = 4 * n.div_ceil(32);
        let groups = n.div_ceil(64);
        let ranks = bits + stride * n;
        let values = ranks + 2 * groups * n;
        if 128 + 2 * n != le16(self.head(), 10) || values > data.len() {
            return Err(FORMAT);
        }
        Ok(Table {
            data,
            rows,
            bits,
            stride,
            ranks,
            groups,
            values,
            noun: le16(data, 12) as u16,
            number: le16(data, 14) as u16,
            unknown: le16(data, 16) as u16,
        })
    }
}
impl Table<'_> {
    pub fn flags(&self, id: u16) -> u8 {
        self.data[64 + id as usize]
    }
    pub fn cost(&self, r: u16, l: u16) -> i32 {
        let (row, col) = (r as usize, l as usize);
        let d = self.data;
        let info = self.rows + 5 * row;
        let p = self.bits + row * self.stride + 4 * (col / 32);
        let word = le32(d, p) as u32;
        let mask = 1u32 << (col % 32);
        if word & mask == 0 {
            return d[info + 4] as i32 * 64;
        }
        // 64 列の手前の順位に、同じ組の手前の例外数を足す。
        let mut rank = le16(d, self.ranks + 2 * (row * self.groups + col / 64));
        if col & 32 != 0 {
            rank += (le32(d, p - 4) as u32).count_ones() as usize
        }
        rank += (word & (mask - 1)).count_ones() as usize;
        d[self.values + le32(d, info) + rank] as i32 * 64
    }
}
