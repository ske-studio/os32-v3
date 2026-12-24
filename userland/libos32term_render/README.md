# libos32term_render — T5R ホスト描画アダプタ

独立 workspace / edition 2021 / `no_std` / `forbid(unsafe_code)`。
依存は `../libos32term` のみ。本体に alloc、OS API、自己参照構造はない。
テストの Vec と Python ログ採取器はホスト専用。

## 具体APIと所有権

`render(&Model<'_>, View, &mut impl Sink) -> Result<Stats, Error>`。
Model は既存 `libos32term::model::Model` を不変借用する。構築時の幅関数には
公開 `width: fn(char) -> libos32term::model::Width` を渡す。

`View` は `top: usize`（保存行）、`height: usize`（表示行数）、
`origin: (i64, i64)`（本文の画素原点）、`clip: libos32term::clip::Rect`。
Rect は半開区間で、要求clipはi64のまま渡せる。

既存Modelに列数getterはないため `viewport(0, 1)?.len()` から列数を取得する。
Modelは最低1行を保持し、構築時に非ゼロ次元・容量・積overflowを検査する。
重複した列数・容量引数を作らず、公開APIでは不正容量のModelを渡せない。
Wide/ContinuationのペアはModelが保証し、全保存セルの再検査はしない。

既存 `Grid::clip` から write と halo列・表示ローカル行を取得し、保存行の不足を
差し引いた `viewport(top + row_start, row_count)` を借用する。topを加えるのは
この保存スライス取得時だけで、画素座標は表示ローカル行から計算する。
モデル、カーソル、limit、保存領域は変更しない。参照を保存するラッパも不要。

非空の交差では、まず `Sink::clear(rect: Rect)` で write 全体を一度塗る。
保存行が無い部分はこの背景だけになる。続いて可視行ごとに
`Sink::text(x: i32, y: i32, utf8: &[u8])` で UTF-8 を渡す。
呼出側が write にクリップして背景ごと不透過で描き、色と Paint 権限を管理する。
左端に Wide の後半だけが掛かる時も、文字の原点は先頭の桁に置く。
`Stats::runs` は clear と text の呼出数の合計。空交差なら 0。

## 文字と桁

Single は U+0000..007F、U+00A0..024F、U+FF61..FF9F の 8×16、他は Wide の 16×16。
保存された C0 と DEL は半角の `?` に置き換える。字形は GUI に任せる。
印字可能 ASCII と U+3000 以上の Wide は続けて渡せる。
それ以外は GUI と桁幅が異なる場合があるので、その字を含めて一度出力する。
行の先頭や末尾の空白は省ける。スタックの 160 バイトに次の字が収まらない時も
文字単位で区切る。どの区切りでも次の x は本文原点 + 先頭の桁 × 8 で求める。

## 検査と安全側の解釈

- height=0はInvalidDimensions。topは0..=retained_end。endを超えるとInvalidTop。
  top==endや表示高が保存行を越える部分は背景だけ。top+heightのusize overflowはOverflow。
- 次元のi64変換、8/16との乗算、本文端点の加算をchecked演算で検査する。
  空交差でも本文全体の画素座標がi32に収まることを要求し、逸脱はCoordinateRange。
  半開終端i32::MAX+1は許容する。要求clip自体はi32に縮めない。
- 不正RectはInvalidClip。writeの水平長がi32::MAXを超える場合はCoordinateRange。
- 容量はModelの保証を利用。viewport失敗は防御的なInvalidCapacityとして返すが、
  現行Modelの公開APIと上記検査の下では到達不能。不正容量はModel::newの明示エラーで試験する。
- 異なる幅コールバックで作ったモデルは、可視行とhalo列のSingle/Wide分類を事前検査し、
  不一致はWidthMismatch。非表示の保存領域までは走査しない。空交差では幅検査も不要。
  この点は必ず `width` をModel構築に渡すという入力契約で担保する。
- 入力・計算のエラーは Sink を呼ぶ前に返す。Sink 自身の失敗は呼出側で扱う。

`python3 -B -m tests.infra.ci run --check term_host` で crate と端末の試験を実行する。
文字列と座標はホストで確認できる。実際の字形、クリップと描画時間はゲストで確認する。
