use crate::{state::Display, view::Layout};
use libos32term_render::{Error, Rect, Sink, Stats};
/// Pure app-to-renderer boundary. Does not grant GUI Paint authority.
pub fn body(
    s: &Display<'_>,
    layout: Layout,
    clip: Rect,
    sink: &mut impl Sink,
) -> Result<Stats, Error> {
    let view = layout
        .view(s.top, clip)
        .map_err(|_| Error::CoordinateRange)?;
    libos32term_render::render(s.terminal.model(), view, sink)
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::state::{Fixture, CAPACITY};
    use libos32term::model::BLANK;
    #[derive(Default)]
    struct Canvas {
        clears: Vec<Rect>,
        texts: Vec<(i32, i32, Vec<u8>)>,
    }
    impl Sink for Canvas {
        fn clear(&mut self, rect: Rect) {
            self.clears.push(rect);
        }
        fn text(&mut self, x: i32, y: i32, bytes: &[u8]) {
            self.texts.push((x, y, bytes.to_vec()));
        }
    }
    #[test]
    fn partial_japanese_reexposure_preserves_model() {
        let mut cells = [BLANK; CAPACITY];
        let mut s = Display::load(&mut cells, Fixture::Normal).unwrap();
        s.top = 1;
        let before = s.terminal.model().cells().to_vec();
        let state_before = s.terminal.model().state();
        let clip = Rect {
            x0: 16,
            y0: 89,
            x1: 23,
            y1: 90,
        };
        let mut out = Canvas::default();
        let stats = body(&s, Layout::new(340, 300).unwrap(), clip, &mut out).unwrap();
        assert_eq!(out.clears, [clip], "partial clear");
        assert_eq!(
            out.texts,
            [(8, 88, "日".as_bytes().to_vec())],
            "clipped wide head"
        );
        assert_eq!(stats.runs, 2, "partial command count");
        assert_eq!(s.terminal.model().cells(), before, "paint cells");
        assert_eq!(s.terminal.model().state(), state_before, "paint state");
    }
    #[test]
    fn invalid_geometry_has_no_callbacks() {
        let mut cells = [BLANK; CAPACITY];
        let s = Display::load(&mut cells, Fixture::Normal).unwrap();
        let mut out = Canvas::default();
        assert!(
            body(
                &s,
                Layout::new(340, 300).unwrap(),
                Rect {
                    x0: 0,
                    y0: 0,
                    x1: i64::MAX,
                    y1: 300
                },
                &mut out
            )
            .is_err(),
            "invalid coordinates"
        );
        assert!(
            out.clears.is_empty() && out.texts.is_empty(),
            "invalid geometry callbacks"
        );
    }
    #[test]
    fn missing_saved_rows_are_background() {
        let mut cells = [BLANK; CAPACITY];
        let s = Display::load(&mut cells, Fixture::TooWide).unwrap();
        let mut out = Canvas::default();
        body(
            &s,
            Layout::new(340, 300).unwrap(),
            Rect {
                x0: 8,
                y0: 104,
                x1: 16,
                y1: 120,
            },
            &mut out,
        )
        .unwrap();
        assert_eq!(out.clears.len(), 1, "saved row background");
        assert!(out.texts.is_empty(), "missing row text");
    }
}
