# sys/kern/ver_format.c — 設計
> 状態: **現行 (2026-10-31)** — 出所: VER_INFO_DESIGN (D1 で移した)
ソース: `sys/kern/ver_format.c`

| 行 | 出す値／取り方 | 取れないとき／意味の限界 |
|---|---|---|
| PIC | `8259A x2; vectors=20h/28h (configured)`。sys/arch/x86/kernel/idt.h の設定定数 | 起動済みの設定説明。実チップを検出済みと主張しない |

- count は実際の件数。unknown を表示する装置行は件数に含む。boot_image_info 失敗時は Commit/CRC を従来どおり省く。
- formatter は上限付き追記 helper と u32 の10進/16進変換だけで作る。符号・NUL・残容量を先に扱い、カーネル文字列関数は kstrlen/kstrncpy 等を使う。
表示52桁以内
SYS_VERSION は20文字以内を静的検査。
- 実行時 NOSPC / count=0 の経路は作らない。上限付き helper の超過検出は host では失敗とし、実行時は当該行だけ `<label>: unknown` にする。Commit/CRC は最大長が既知の専用書式で必ず維持。
formatter に cold 属性を付ける。

- GFX 行の formatter は gfx_active に応じて `active` / `GUI target` を付ける。
  PC-98 では Cirrus が候補で描画先が未確定なら起動直後は `GFX: unknown; GUI target` を出す。
  GUI 往復後は保存した描画先とモードに `GUI target` を付ける。次回の GUI 開始時に再選択すると、保存した選択から変わることがある。

- formatter は `sqlite stack high-water=%u of %u` と `services: %s public=%u` を debug 行にする。

## 4. CUI と GUI の共通化
- 正規の行順: 見出し → CPU → PIC → PIT → KBD → SER → SND → GFX → API → Build → Commit → Image CRC → kdebug（必要時は継続1行）→ sqlite stack → services。
- 見出しと装置行は各機種の `platform_ver_backend` が提供する。API 以降は共通で、起動元が分かる場合はバイト数に続けて `HDD loader`・`FD loader`・`CD loader`・`LAN loader` を表示する。CRC 未記録時は `Image CRC: none (loader did not record)` を出す。
- kdebug は `off` / `on (pair %08x)` / `rejected %u %s` を先頭行にし、on は `kdebug pages: body=%u owner=%u`、rejected は `kdebug file pair: %08x` を続ける。取得失敗は `kdebug: unknown`。

- formatter は機器・識別・services の kind に INDENT を付ける。CUI はその bit に従って先頭2空白、各行末に改行を追加。見出し・kdebug・sqlite stack は字下げなし。構造体内に空白接頭辞・改行は含めない。

## PowerMac の表示

PowerMac の exec 像は共通の収集・整形と行追加の関数を使う。見出しは `PowerMac OS32 v<SYS_VERSION>`。装置行は CPU（起動時に保存した PVR）、IRQ（MPIC の source 数）、DEC（設定周波数と `(configured)`）、SER（ESCC の設定 baud）、GFX（of_fb の幅・高さ・bpp と状態）の順。DEC は常に出す。CPU は保存済み、IRQ は数が非ゼロ、SER は状態取得成功時に出す。
起動時および GUI からの復帰時に of_fb コンソールが稼働すると、GFX 行に `active` が付く。幅・高さ・bpp のいずれかが取得できなければ GFX 行を省く。
起動情報が取れたら Commit と Image CRC を出す。FD 像も kdebug・sqlite stack・services を表示し、SQLite のない像では `sqlite stack high-water=0 of 0` と `services: MINIMAL public=0` になる。
