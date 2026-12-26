//! Start とポップアップの行と選択。
pub const ITEM_H: i32 = 18;
pub const BORDER: i32 = 2;

pub fn row_at(x: i32, y: i32, width: i32, rows: usize) -> Option<usize> {
    if x < BORDER || x >= width - BORDER || y < BORDER {
        return None;
    }
    let row = ((y - BORDER) / ITEM_H) as usize;
    (row < rows).then_some(row)
}

/// 端で止め、移動先が禁止なら同じ方向で次を探す。
pub fn cursor(current: usize, delta: i32, count: usize, enabled: impl Fn(usize) -> bool) -> usize {
    let mut i = (current as i32 + delta).clamp(0, count as i32 - 1);
    while i >= 0 && i < count as i32 {
        if enabled(i as usize) {
            return i as usize;
        }
        i += if delta < 0 { -1 } else { 1 };
    }
    current
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Item {
    pub id: u8,
    pub disabled: bool,
    pub separator: bool,
    pub label: [u8; 44],
}

impl Item {
    pub const EMPTY: Self = Self { id: 0, disabled: false, separator: false, label: [0; 44] };

    pub fn enabled(&self) -> bool {
        !self.disabled && !self.separator
    }
}

pub fn first(items: &[Item]) -> Result<usize, i32> {
    if items.is_empty() || items.len() > 16 || items.iter().any(|i| i.enabled() && i.id == 0) {
        return Err(super::OS32_ERR_INVAL);
    }
    items.iter().position(Item::enabled).ok_or(super::OS32_ERR_INVAL)
}

pub fn pressed(items: &[Item], width: i32, button: u8, x: i32, y: i32) -> Option<u8> {
    match button {
        2 => Some(0),
        1 => {
            let item = &items[row_at(x, y, width, items.len())?];
            item.enabled().then_some(item.id)
        }
        _ => None,
    }
}
