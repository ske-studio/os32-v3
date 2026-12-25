# 大きい画面の裏の面と文字の転送

> 状態: 現行 (2026-12-25)。段の状態は V3_PLAN の大きい画面の行に記す。KAPI v113 の変更はない。

略号: V2 = sys/hal/gfx/v2、GS = userland/gshell/src、OF = sys/dev/video/of_fb。面: D = 描く先、B = 下地、C = v1 の CLIENT、V = of_fb の退避、T = 文字の面、P = 親の控えの画素、W = 窓の面。

## 1. 決め
1. **P を無くす**。親の控えは頭の 1 頁 (mode・色・scan の参照・層) だけ。packed も 4 プレーンも同じ形 (640x400・640x480 も揃える)。
   - 戻りは GS の composite_full が、composite_rect の後・present の前に、可視の断片ごとに gx::copy_window で W → D へ写す。**drop_bind より前** (世代が替わる前)。失敗した窓は続け、今の set_dirty_full の道が補う。present は 1 回なので見え方は今と同じ。
   - 残す: draw_pitch の「この head に DRAW が在った」印 (gfx_core.c)、gfx2_draw_wait、scan の参照と park。復元できない時は今の CUI への退避。通知は足さない。控えの dirty_queue は戻さず空にする。
   - 4 プレーンが NP21/W の受入を通らなければ、4 プレーンの枝だけ今の形に戻す。
2. **B を無くす**。front = D + 層。条件 4 つ (満たせなければ B を残して PM に戻す):
   a. `base.n == 0` の判定を「4 面か (alias->fmt == 0)」に替える (layer_present.c、display.c)。
   b. raw の present と layer_direct.c の capture は `ops->rows` で D へ書く。非 DISCARD の lock の初期値 (lock.c) は D から読む。
   c. repaint は D を箱ごとに 1 回で読む (GeForce の D は VRAM に在り得る)。
   d. GFX_LIB2_D5_DESIGN の「DRAW と B は別の像」と KAPI の説明を直す: 層の箱の中だけは present 前の D が出ることがある / DRAW を持つ間の raw の書込みは DRAW にも入る。
   planar_present.c の saved は触らない。
3. **T・V・C は残す**。T を返すと、CUI へ戻る時に取れなければ文字の画面が消える。563 頁は N9 の後の 64 MiB の機械でも 3.7%。
4. **文字の画面は変わった矩形だけ写す**。gfx_console_present が、溜まった s->dirty の行を native_ops->front_row で出し、成功した後に消す。V が端の語を受け持つ。初回・面の切替・色の引き直しは全面を写す。一般の flip は変えない。半角 1 升は 8×16 画素で、カーソルの消去・文字・再表示は各 128 バイト。全角の片側を置き換えた時は相方も含める。スクロールは描き直した升の外接矩形を写す。
5. **dirty の列** (V2/draw_dirty.c) は kzalloc をやめ pages_alloc の頁へ (1920x1200 で 71 頁)。確保の失敗・破棄・旧組の解放を対にする。確保時は全ビットを消す。行ごとに左から上位ビットを使い、行末はバイト境界まで詰め物を置く。印・確かめ・消しは両端の端数を除きバイト単位にする。
6. **GeForce の GUI の D** が、子の後と 2 回目の mode 替えの後に RAM へ落ちる (コードの読み、まず host で確かめる): prepare_backing の条件を「policy が DIRECT」から「全画面の子の bind でない (復元中は親として扱う)」へ。子は RAM のまま。
7. **PC-98 の面の上端**を高位へ。platform_gfx_surface_end() を消し pgalloc_limit_pfn() を直に使う。幅の上限は 1920 (lib/bootjson.h、userland/lib/gfx/v2/modekey.c)。
8. **足りない時の文言**: gx.rs が rc を捨て「not in the mode list」と出すのを直す。「一覧に無い」と「設定できない (rc)、既定で続ける」を分け、既定の DRAW も取れない時は別の 1 行。
作らない: V の廃止・C の廃止・T の返却・新しい通知・記憶の上限・MAX_MODES の境界。

## 2. 段 (どの段も単独で動く形で入れる)
| 段 | 中身 | 検査 (足す変異) | 受入 |
|---|---|---|---|
| 0 | 1920x1200 の GUI が始まる | 既存 | QEMU 800x600・1920x1200。文字の 240 桁目・75 行目、端末の窓の右下の升 |
| 1 | 決め 4・5。文字の矩形転送と dirty の頁確保 | gfx2_of_session・gfx2_of_pixels: 1 文字の VRAM のバイト数、4 画素に揃わない端の隣。dirty: 192 KiB のヒープで 1920x1200 の bind と戻り (全面転送へ戻す・kzalloc へ戻す) | 文字のシェル・GUI・CUI へ戻る。G4 で `ls /bin` の時間 |
| 2 | 決め 1。kernel と gshell は同じ候補 | gfx2_session_handoff・switch・of_session: 控え 1 頁・参照・park・頁の収支・mode を替える子・異常終了・復元の NOSPC。gfx2_wm_resume: 子の色で汚し、止めた窓と重なる窓の内側を最初の present で比べる (写しを省く・draw_pitch の印を消す) | 端末と filer を重ねる → gxfull → 終了 → 2 回目 → CUI → os32gui。4 プレーン・PEGC・Cirrus・QEMU 2 通り、CTRL+STOP 1 回 |
| 3 | 決め 2・6 | cursor_layer・overlay・layer_direct・layer_base: raw の後のカーソルの画素、lock の初期値、カーソル 1 回の D の読みが箱の数以下。gfx2_gf_display: 開始・mode 替え 2 回・子の後の D の pool | カーソルを窓の上・描画中に動かす、窓の移動。両機種。Ra266 は 640x480 の 16・32 bit |
| 4 | 決め 7・8。段 1 が前提 (2・3 とは独立) | gfx2_sysmem・sync_lock: 64 MB の地図で 16 MiB より上、15 MB の地図で同じ番地。bootcfg: 1920x1200 可・1921 と高さ 1201 不可 | NP21/W (高位の RAM) で GUI → 子 → 戻る。大きい mode の実表示はモニタの範囲 (W1) の返事の後 |

## 3. 頁数 (dirty を含む。PowerMac は窓 1 つ 71 頁込み、GeForce は窓の面を除く)
| 構成 | 文字 | GUI 今 → 後 | 子 今 → 後 |
|---|---|---|---|
| PowerMac 1920x1200x8 | 1,726 → 1,726 | 2,995 → 2,432 | 4,160 → 2,433 |
| GeForce 1024x768x32 | 75 | 867 → 99 | 2,479 → 868 |
| GeForce 1920x1200x32 | 75 | (今は始まらない) → 146 | → 2,397 (連続 2,250、段 4 が要る) |

## 4. 未確認
決め 6 の実際の pool。Ra266 の低位の空き・最大の連続・VRAM の量。G4 の VRAM の書込みの速さ。D が VRAM の時のカーソル 1 回の読み返しの時間 (段 3 で測り、遅ければ画像を 32x32 にして HW カーソルへ)。4 プレーンの戻りの両頁。
