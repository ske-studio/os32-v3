//! WM とアプリで共有する行単位のスクロール。

/// 正の lines で前の行へ戻り、最後のページで止める。
pub fn view_top(top: i32, lines: i32, count: i32, vis: i32) -> i32 {
    top.saturating_sub(lines).clamp(0, (count - vis).max(0))
}
