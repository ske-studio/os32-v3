# PowerMac の USB の鍵盤で日本語入力 (N6)

> 状態: **確定 (2026-12-24)** — fable 起草、Opus と sol のレビュー、PM が反映。末尾の「確定」の節が本文より優先。票 TASK_PPC_ALIGN_X86 の N6。


## 0. 結論 (先に)
- **票の前提と実物が食い違う**: PC-98 に「かなの刻印で打つ入力」(JIS かな入力) は無い。かなの表も無い。日本語入力は **ローマ字 → かな → 漢字の FEP だけ**。カナ キーは lock で、文字を変えず、GUI のマウスキーの入・切に使われている。
- PowerMac には FEP の本体 (fep.mod・辞書・表示・GUI の口) が既に在る。足りないのは **CUI で かな/英数 キーが効かない 1 か所** と、**かな キーが カナ lock を反転させる 1 か所**、それと受入。
- 推奨 = 案 A: 「PC-98 と同じ操作のローマ字 FEP を USB の鍵盤で使える」で N6 を閉じる (約 1.5〜2 日)。かな刻印の直接入力 (案 B) は両機種の新機能なので、ユーザーの判断 (未決 1)。

## 1. 実物の確認
### 1-1. PC-98 の今の道
| 段 | 実物 | file:line |
|---|---|---|
| キー → 走査コード | 内蔵鍵盤は sc 0x00〜0x7f を exact-cell の表 (FreeBSD jp.pc98.kbd 由来) で評価。USB は usage → hid_jp の表 → 互換 sc (`compat_sc`) | sys/input/keymaps/pc98_jp.c、sys/hal/input/keymap_eval.c、sys/input/keymaps/hid_jp.c |
| かなの表 | **無い**。pc98_jp.c の全セルは ASCII と特殊キーだけ。`KM_LOCK_KANA` は km_eval で一度も読まれない | sys/hal/input/keymap_eval.c (CAPS・NUM・ALT だけ) |
| カナ キー (sc 0x72) | lock。`SHIFT_KANA` を raw の修飾に焼くだけ。使い手は GUI のマウスキー (テンキーでポインタ) | sys/hal/input/kbd_merge.c、userland/gshell/src/kbdnav.rs |
| FEP の入・切 (CUI) | Shift+Space (`ime_cui_process`)。USB の かな (0x90)・英数 (0x91) は「入」「切」の絶対指定として待ち行列へ | sys/kern/ime/ime_cui_process.inc、sys/hal/input/kbd_merge.c、sys/kern/input_wait.c |
| FEP の入・切 (GUI) | Shift+Space は WM が消費。かな/英数は policy の action (IME_ON/OFF) で WM へ | userland/gshell/src/input.rs、userland/gshell/src/raw_keyboard.rs、sys/input/input_policy.c |
| かなを作る所 | ローマ字表 (`ime_rk_append`)。長音 `-`→ー、`,`→、 `.`→。 `[`→「 `]`→」。小さい字は xa・xtu、濁点はローマ字の綴り | sys/kern/ime/ime_romkana.c |
| 変換・無変換 | Space か XFER (sc 0x35) で変換、NFER (0x51)・F6〜F10 で後変換 (ひら・カタ・半角) | sys/kern/ime/ime_convert.inc、sys/kern/ime/ime_bunsetsu.inc |

### 1-2. PowerMac で在る物・足りない物
| 物 | 状態 | file:line |
|---|---|---|
| fep.mod・辞書・連文節 | 在る (HDD の荷物。CD・C-GUI の像は MINIMAL で読まない = PC-98 の FD と同じ) | build/ppc-fep-module.mk、build/ppc-install-boot.mk、build/targets/ppc-powermac.mk |
| 未確定・候補の表示 (CUI) | 在る (80x25 の格子を画面の下端へ) | sys/platform/powermac/ime_display.c |
| USB の表 | PC-98 と同じ `hid_jp_backend` 1 枚 (機種で分けていない) | sys/platform/powermac/input_keymap_backend.c、sys/hal/input/usb_input.c |
| Shift+Space (CUI) | 道は在る (cooked の修飾を `platform_fep_key_shift` で返す)。実走は未確認 | sys/platform/powermac/input_usb.c、input_boot.c |
| **不足 1: CUI の かな/英数** | PowerMac の provider に `capture_ime`・`flush_actions`・`read_cooked` が無い。かな/英数は「消費するだけで何も起きない」。変換中の Ctrl+C の取消 (kbd_merge.c) も通らない | sys/platform/powermac/input_boot.c、sys/hal/input/kbd_merge.c、PC-98 側 sys/platform/pc98/input/kbd.c |
| **不足 2: かな キーが カナ lock を反転** | 0x90 の互換 sc が 0x72 なので、USB の make で `usb_lock ^= SHIFT_KANA`。設計 (INPUT_KEYMAP_DESIGN.md「USB の 0x90 はこれを行わない」) と逆。GUI ではかなを押すたびマウスキーが入・切になる読み。両機種の USB で同じ | sys/hal/input/kbd_merge.c、sys/input/keymaps/hid_jp.c |
| 不足 3: 受入 | PowerMac で FEP を打つ検査・受入が無い。実機は「かな・IME は未」 | docs/tasks/ppc/TASK_PPC_REALHW.md |

### 1-3. 票・依頼との食い違い
- 「PC-98 のかな入力 (カナ キー・かなの表・ローマ字との切替)」→ 実物に無い (1-1)。切替も無い。
- `docs/manpages/ime.1` は無い。操作の説明は docs/design/kernel/ime/ と gshell の fep.rs の先頭だけ。
- TASK_PPC_ALIGN_X86.md の N6 は 1 行だけで中身の票が無い。出所の C03「IME/FEP と字形」は洗い出し (11-20) の時点の物で、FEP 本体はその後に入った。

## 2. キーの割り当て (推奨 = 今の表のまま。新しい割り当ては足さない)
出所: HID Usage Tables の Keyboard/Keypad page (0x87 International1・0x88 International2・0x89 International3・0x8A International4・0x8B International5・0x90 LANG1・0x91 LANG2)、NetBSD hidkbdmap.c の KB_JP (tools/hid_keymap_import.py が固定の版から生成)、FreeBSD ukbd.c (0x90 = かな・0x91 = 英数、INPUT_KEYMAP_DESIGN.md)。

| PC-98 のキー | 役目 | USB の JIS (109) | Apple の JIS | US・Apple の US |
|---|---|---|---|---|
| (専用キー無し) | FEP 入・切 | Shift+Space | **かな 0x90 = 入、英数 0x91 = 切**。Shift+Space も可 | Shift+Space |
| XFER (0x35) | 変換・次の候補 | 変換 0x8A → sc 0x35。Space も可 | 無い → Space | Space |
| NFER (0x51) | 無変換 (ひらがな) | 無変換 0x8B → sc 0x51。F6 も可 | 無い → F6 | F6 |
| f･7〜f･10 | カタカナ・半角・英字 | F7〜F10 (0x40〜0x43 → sc 0x68〜0x6b) | 同じ | 同じ |
| カナ (0x72) | lock (GUI のマウスキー) | カタカナひらがな 0x88 → sc 0x72 | 無い (かな 0x90 は lock にしない = 不足 2 の直し) | 無い |
| かなの刻印 | **使わない** (両機種ともローマ字だけ) | 同じ | 同じ | 同じ |
| ー 、 。 「 」 | `-` `,` `.` `[` `]` | 同じ刻印 | 同じ刻印 | `[` `]` の刻印が 1 つ右へずれる (下) |

JIS と US で違う所 (表は hid_jp 1 枚なので、US の鍵盤は JIS の位置で出る。hid_jp.c):
| usage | US の刻印 | 出る字 | FEP への影響 |
|---|---|---|---|
| 0x2f / 0x30 / 0x31 | `[` / `]` / `\` | `@` / `[` / `]` | 「」は 1 つ右のキー |
| 0x1f・0x23〜0x27 の Shift | `@ ^ & * ( )` | `" & ' ( )` と無し | 記号だけ。かなは変わらない |
| 0x35 | `` ` ~ `` | 何も出ない (半角/全角) | 無い |
| 0x87・0x89 が無い | — | `_` `\` `|` を打てない | FEP の外 (未決 3) |
| a〜z・数字・`-` `,` `.` | 同じ | 同じ | ローマ字はそのまま打てる |

無いキーの代わりは全部今の FEP に在る (Shift+Space・Space・F6〜F10) ので、US の鍵盤でも FEP の全操作ができる。使えないのは カナ lock のマウスキーだけ (USB マウスが在る機種なので足さない)。

## 3. 部品の境目
### 3-1. 案 A (推奨) — 共通の口を PowerMac の provider に結ぶ
PC-98 の `kbd_capture_ime` (kbd.c) を共通へ上げ、両機種の provider が同じ関数を指す。状態 (IME の入・切、未確定) の持ち主は今のまま fep.mod の `g_ime`、action の待ち行列は sys/input/input_ime_gate.c。
```c
/* sys/hal/input/kbd_merge.c (#if OS32_HOOK_IME の中、input_capture_ime の直後) */
int input_capture_ime_gated(const KmKey *key, u8 old, const KmEvalResult *result)
{
    if (!fep_services_public()) return result->action != 0;   /* FEP 無し: かな/英数は捨てる */
    return input_capture_ime(key, old, result);
}
/* sys/platform/powermac/input_boot.c の provider に足す 3 行 (PC-98 の kbd.c と同じ並び) */
#if OS32_HOOK_IME
    .capture_ime = input_capture_ime_gated, .flush_actions = input_ime_action_flush,
    .read_cooked = input_read_cooked,
#endif
```
- `input_read_cooked` (input_wait.c) は `p->try_key` を呼ぶだけなので、PowerMac の `pm_input_usb_take` (修飾の控え付き) がそのまま使える。`legacy_cooked_pushed/popped` は共通の輪 (legacy_ring.c)。
- PC-98 の kbd.c は自前の 5 行を消して同じ関数を指す (振る舞いは同じ、2 重を作らない)。

不足 2 の直し (共通、1 行)。`before.action` は km_eval が入れた 1 = 入・2 = 切:
```c
/* sys/hal/input/kbd_merge.c */
if (sc == KEY_KANA && !before.action) usb_lock ^= SHIFT_KANA;  /* 0x88 は lock、0x90 は IME 入だけ */
```
濁点・小さい字・長音・句読点は ime_romkana.c の今の表のまま (両機種で共有、触らない)。

## 4. 変更・段・検査 (案 A)
| ファイル | 変更 | 行 |
|---|---|---|
| sys/hal/input/kbd_merge.c | `input_capture_ime_gated` を足す、210 行目の条件 | +7 / 1 |
| sys/hal/input/keymap.h | 宣言 1 行 | +1 |
| sys/platform/powermac/input_boot.c | provider に 3 口 | +5 |
| sys/platform/pc98/input/kbd.c | 自前の wrapper を消して共通を指す | −6 / +1 |
| tests/support/input_powermac_park.c | 足した口の stub (この検査は input_boot.c を host で組む) | +8 |
| tests/input/input_usb_ime_key.py・tests/support/input_usb_ime_key.c (新) | 下の host 検査 | +150 |
| tests/registry.toml・tests/infra/collection_contract.py の表 | 検査 1 件の登録 | +25 |
| docs/design/kernel/ime/README.md | 鍵盤ごとの操作の表 (§2 の上の表) | +14 |
| docs/tasks/ppc/TASK_PPC_ALIGN_X86.md・docs/tasks/DEFERRED_TESTS.md | N6 の行、G4 実機の行 (PPC-IME-RH) | +4 |

| 段 | 中身 | 大きさ |
|---|---|---|
| 1 | 共通の wrapper、PowerMac の provider、PC-98 の付け替え、host 検査の前半 (かな/英数が待ち行列に入り、読みの順で入・切になる) | 半日 |
| 2 | 0x90 が カナ lock を反転しない直し、host 検査の後半 (0x88 は反転、0x90 は不変)、変異 2 本 | 半日 |
| 3 | QEMU の受入 (CUI と GUI)、文書、台帳の行 | 半日〜1 日 |

- 新しい host 検査 (期待の出所: INPUT_KEYMAP_DESIGN.md): PowerMac の provider と kbd_merge.c・input_wait.c・input_ime_gate.c を host で組み、`input_capture_key` に usage を入れる。(1) 0x90 の make → `ime_apply_absolute(INPUT_IME_ON)` が次の読みで 1 回、(2) 0x91 → OFF、(3) 先に積んだ文字の後で効く、(4) 0x90 の前後で `input_key_mods() & SHIFT_KANA` が同じ、(5) 0x88 では反転。
- 触る既存の検査: input_powermac_park (stub)、input_work_hid・input_exec_capture・input_focus・input_shell_policy (kbd_merge.c・kbd.c が sources)、ppc_common_compile、collection_contract。PowerMac は全 6 構成を組む (FEATURE_FEP=0 の救済の像で `#if` が外れる事)。
- 変異 2 本: (a) input_boot.c の `.capture_ime = input_capture_ime_gated,` を消す → 「LANG1 was not queued」。(b) kbd_merge.c の `&& !before.action` を消す → 「LANG1 toggled the Kana lock」。
- 常駐の増え: PowerMac 約 0.1 KiB (関数 1 本 + ポインタ 3 個)、PC-98 は差し引き 0 近く。fep.mod・root の像は変わらない。KAPI は変えない。

受入 (QEMU の usb-kbd、利用者の手順のまま。HDD へ導入した像 = ppc_hdd_install の形から起動):
| # | 手順 | 期待 |
|---|---|---|
| 1 | CUI で Shift+Space → `nihongo` → Space → Enter | 未確定が最下行、確定で「日本語」が行に入る |
| 2 | `katakana` → 無変換 (qcode `muhenkan`) / F7 → Enter | ひらがな / カタカナ |
| 3 | `kanji` → 変換 (qcode `henkan`) | Space と同じ候補 |
| 4 | かな (qcode `lang1`)・英数 (`lang2`) | 入・切。QEMU が 0x90/0x91 を送らない時は KBOOT_USB_KEY_TRACE の像で usage が来ない事を確かめ、host 検査 + G4 実機の行 (Apple の JIS 鍵盤) に回す |
| 5 | 変換中に Ctrl+C | 未確定だけ消え、シェルは落ちない (PC-98 と同じ) |
| 6 | `os32gui` → エディタと端末で 1・3・4 | 同じ。かなを押してもマウスキーが入らない |
| 7 | PC-98 (pc98emu): USB 鍵盤の かな/英数と 内蔵鍵盤の カナ lock | 今と同じ (かなで lock が変わらなくなる点だけ直る) |

## 5. 確かめていない事:
- ビルド・実走はしていない。PowerMac の CUI で今 Shift+Space から変換まで通るか、GUI の FEP の描画が出るかは読みだけ。
- 不足 2 は読みからの結論。0x90 で lock が変わる今の振る舞いを固定している既存の試験が在るかは調べていない (在れば期待の出所を設計に直す)。
- QEMU の usb-kbd が qcode `lang1`・`lang2`・`henkan`・`muhenkan` を usage 0x90・0x91・0x8A・0x8B で送るか (QEMU のソースは読まない決め。受入 4 の分岐で吸収)。
- tests/support/ppc_vm.py の `screen()` が漢字のセルを読めるか (読めなければ screendump の画像で)。
- G4 の内蔵 USB の Apple 鍵盤 (05ac:0206) が JIS か、かな/英数が 0x90/0x91 で来るか (実機の行)。
- 案 B の表 (JIS X 6002 の全キー) と PC-98 の刻印の突き合わせはしていない。


## 確定 (2026-12-24、PM。本文より優先)
決定: 範囲は案 A (ローマ字の FEP を PC-98 と同じ操作で)。かな刻印の直接入力は作らない (PC-98 にも無い)。半角/全角は入・切にしない。US 配列の表は別の票。
- **不足 2 の説明を直す**: 通常の GUI では、かなは IME の操作として先に消費されるのでマウスキーは動かない。実害は 2 つ — CUI でかなを奇数回押して `os32gui` を始めると、マウスキーが入で始まる。GUI でかなを押した後は 0x88 の入・切が 1 回ずれる。直しは 1 行のまま。PC-98 の USB の鍵盤でも同じに直る (内蔵のカナは機械の位置なので不変)。
- **include**: input_boot.c に `keymap.h` と `sys/input/input_context.h`。`fep_services_public` の宣言元も変更の表に入れる。公開の判定は共通の wrapper の中。
- **試験**: 今の input_powermac_park は触らない (OS32_HOOK_IME が無く 3 口は消える)。新しい検査は `-DOS32_HOOK_IME=1` で `pm_input_boot()` が登録する実物の provider を通し、「3 口が在る」「a → かな → b で、a → 再判定 → b」「未読の文字とかなを積んで破棄した後は、次の英数だけが効く」を見る。0x90・0x91 の入・切と、lock (入・切の両方から 0x90 で維持、0x88 で反転、内蔵 0x72 は機械の位置) は wire.c の `reset_pending_ime` に足す (`input_key_mods()` の前後)。変異 (a) は新しい検査、(b) は `input_exec_capture`。`input_policy_abi` も回す。期待の出所は INPUT_KEYMAP_DESIGN.md の LANG1/LANG2 の節。
- **大きさ**: 常駐の増えは約 1.8 KiB (今は使われず落ちている関数が載る)。ポインタ 3 個は既に確保済み。FEATURE_FEP=0 の像では 3 口が外れる事を確かめる。
- **受入の直し**: 1 は `echo ` に続けて変換し、確定直後の行と実行の結果を別々に見る (画面は画像で)。4 はかな・英数を各 2 回押す (反転の実装を見分ける)。5 は確定済みの行頭が残り、未確定だけが消える事。6 は「CUI でかなを 1 回 → `os32gui` → テンキーでポインタが動かない」。QEMU の受入は ppc_gui_product の HDD 起動の手順を使い回し、週次の検査に登録する。0x8A・0x8B・0x90・0x91 を QEMU が送れない時は host の検査と G4 で補う。
- **QEMU の受入の範囲 (実装後)**: QEMU の usb-kbd は 0x90・0x91 を送らない (実装の時に確かめた)。かな・英数と、CUI でかなを押した後のマウスキーは、host の検査と G4 (PPC-IME-RH) で見る。ppc_gui_product には入れない。
- **台帳**: G4 は FEP の操作だけの行 (PPC-IME-RH)。usage の採取は今ある USB-LANG の行を指す。
- PC-98 の USB の鍵盤の動きが 1 点変わるので、取り込みの前に本線の PM に見せる。
- **3 口の結び (2026-12-25、int-1226a)**: 文字の画面の 3 口と Ctrl+C は int-1226a が先に main へ入れた。`input_capture_ime` が FEP の有無を自分で見る形なので、§3 の `input_capture_ime_gated` と `input_usb_ime_key` は作らない (PowerMac の口の結びは `input_powermac_park`、読む順序・破棄・lock は共通の wire.c を使う `input_exec_capture` などで見る)。この段に残るのは、かな (0x90) で lock を反転させない条件と、変換の通しの試験。
- **不足 2 は外した (2026-12-26、ユーザー決定)**: かな (0x90) で カナ lock を反転させない 1 行 (§1 の不足 2・§3・段 2・受入 6 と 7・変異 b) は入れない。§2 の表のカナの行と、確定の節の不足 2・lock の試験・かなの後のマウスキーの受入・PC-98 の動きの変化も取り消す。ユーザー「仮想マウスの方の動きを変えましょうか。もう少し話を進めて設定やguiの起動オプションなどで排他利用にする方が良いと思います。…機能としてはあって欲しいと思います。本線に伝えて本線で直すようにしてください」。マウスキーの側を本線が直す。それまで、文字の画面でかなを奇数回押して GUI を始めるとマウスキーが入で始まる動きと、GUI でかなを押した後に 0x88 の入・切が 1 回ずれる動きは残る。この段は製品のコードを変えない (試験と文書だけ)。
