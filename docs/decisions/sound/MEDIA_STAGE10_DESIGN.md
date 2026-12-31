# mplay の段 10 の細部 (動画の送り戻しと、ファイラから開く)

> 状態: **現行 (2027-01-01)** — 設計を確定した。実装と受入 (§5) はまだ。[MEDIA_DESIGN](MEDIA_DESIGN.md) (以下 MD) の段 10 の細部で、違う所はこちらが正。[段 5・6 の細部](MEDIA_STAGE5_DESIGN.md) (S5)・[段 8 の細部](MEDIA_STAGE8_DESIGN.md) (S8) の続き。段の状態は票 TASK_MEDIA が持つ。基点は段 8・9e まで入った版。
> 略号: ML = userland/lib/media。印: 【確】= コードを読んで確かめた、【見】= 見積もり、【未】= §7。OS32 のソースはパスと関数の名前で指す。
> 前提: 前景 1 本・協調切替、攻撃者なし、装置の故障の手当てなし、前の版との互換なし、整数演算だけ、大量のデータを 1 バイトずつ読み書きしない (U204)。公開の口 (sdk/include/os32/os32_media.h)・KAPI・`media_step` の A→B→C→F→G の順・読みの塊 32 KiB・遅れの規則は変えない。索引・隠して解く処理・画面の文字は作らない。GPL・LGPL の実装と SimpleMPEG は開かない (U203)。

## 1. 実物の確認
### 1-1 頼る関数と型 (全部【確】)
| 所 | 今の形 |
|---|---|
| ML/media.c `media_seek` | 長さで切る → 読み手の `seek(m, us, back = us < m->now, &got)` → 全部の置き場を空に・`disp = got`・`shift = 0`・`held = 0` → `adec->flush`・`aout_reset(got)`・`samples`・`next_pts` → `vdec->flush`・`pending = 0`・`wait = 0`・`skip_key = 1`。読み手が負を返せば何も変えずに戻る |
| ML/media.c `media_step` | 頭: 一時停止で絵があれば 2。A: 音の枚に空きがある間は音が先 (足りなければ `fill`)。音の時刻は `s->start` + 出した標本の数だけで、`shift` は使っていない。B: `now >= wait->pts` で出す。C: `skip_key` = 1 は鍵 (I) まで、2 は次の参照の絵まで参照されない絵を捨てる (= 開いた GOP の頭の B)。仕事が無い時だけ 2 を返す |
| ML/unit.c `start_code`・`picture` | `start_code` は 4 バイトずつ。`picture` は印の PTS に `shift` を足す。`shift` を書き換えるのは `held` ≠ 0 の時の跳びの詰めだけで、**`held` = 0 の最初の絵では `shift` を変えず**、PTS + `shift` をそのまま採る。`shift` を 0 にするのは `media_seek` の 1 行だけ |
| ML/mr_ps.c `packet`・`fill`・`seek`・`ps_open`・`usec` | `packet` は任意の位置から呼べ、符号でない所は次の `00 00 01` までの長さを返す。`Packet` = head・size・pts・first (音の枠の頭)・id。`fill` は流れごとに `s->pos` より手前を積まず、束の頭を `s->pos` まで削る。`seek` は 0 だけ。長さ = 終わり 64 KiB の最後の PTS − 最初 (15 Mbps 超は 0)。`MP_NOPTS` は 64 bit の最小値 |
| ML/mr_raw.c `raw_seek`・`raw_video`・`fill` | `cut` の流れ (.m1v・.m2v) は 0 だけ。長さ = 大きさ ÷ 列の頭のビットレート (0x3ffff は 0)。印は `MP_NOPTS`。読む位置は `st->pos` |
| ML/md_mpv.c `mpv_flush`・`mpv_get` | `flush` は nref・have・end・broken だけ消す (行列・大きさは残る → 列の頭の無い GOP から解ける)。nref = 0 の後の最初の参照の絵はすぐ返り、B は参照が 2 枚そろうまで出ない |
| ML/aout.c `aout_reset`・`aout_push`・`aout_clock` | `reset` は `last = got`、`paused` は残す。枚の pts は、空の枚へ最初に積んだ時の `next_pts`。`clock` は声の先頭の枚の pts + 位置を返す (止めていても、枚を積んだ時からその pts)。貸した枚がある間は「終わり」を返さない |
| ML/mio.c `mio_at`・`mio_copy` | `mio_at` は塊 (32 KiB) の中を指す (写さない)。`sndl_pump` を呼ぶのは `mio_copy` だけ |
| userland/cmds/mplay/src_media.c `step`・`seek_media`、mplay.c `play` | `seek_media` は `target >= dur_ms` で 0 (次の FILE)。`play` は `step` の後に鍵を読み、たまった同じ鍵を数えて `count × 10 秒` を 1 回で送る。`-t` は `play` の頭の `seek(0, ms)` |
| userland/shell/cmd_filer.c `ft_find`・`fl_action_enter`・`fl_exec_program`・`fl_loop` | 拡張子は長さを数えて `strncmp` (大文字小文字を区別)。開く道は `tvram_clear` → `sh_launch` → `fl_scan_dir` → 全体の描き直し。.vbz と .mp3 が今この道で開く |
| tests/support/mpeg2gen.py `stream`・`vob`・`pes` | 列の頭は先頭に 1 つ、GOP の頭は組ごと、GOP の時刻は全部 0、ビットレートの欄は 0x3ffff。`pes` は PTS の無い束も作れる |

### 1-2 MD・S5・S8 と変える所
| 元の決め | 段 10 |
|---|---|
| MD §3-5「送る」: 前へは目標より後の最初の鍵、後ろへは目標より前の最後の鍵。`shift` は 0 に戻す | 前へ = 当たりの位置 (今の読む位置より先) から後の最初の鍵。後ろへ = 当たりの位置から後の最初の鍵で、今の絵より手前の物。逆向きの読みはしない。**時計は送る向きに続け**、PS の読み手が鍵の流れの `shift` を書く (`media_seek` は 0 に戻さない) |
| MD §3-1 `media_seek`: 長さを越えた ms は長さに切る。動画の途中は NOSYS | 絵の流れを持つファイル (`info.v_codec` ≠ 0) は長さで切らない。終わりを越えた送りは終わりに着き、次の `media_step` が 1。NOSYS が残るのは §3-2・§3-3 の 2 つ |
| S5 §5「音の印の時刻は使わない」 | PS で送った直後の最初の音だけ、束の PTS + `shift` を音の時刻にする (§3-1 の 6) |
| MD §3-5「一時停止」: 絵があれば解く・読む・出すは止める | 止めている間に送った時は、着いた鍵の絵を 1 枚出してから止まる (§3-6) |
| MD §3-5「遅れ」: 捨てた絵は全部 `dropped` に数える | 鍵から始める間 (`skip_key` ≠ 0) に捨てた絵は、1 秒を超える遅れからの戻り (`catching_up`) の時だけ数える。送り・再生の頭で捨てた絵は数えない |
| S8 §5「長さ」: 短く出た長さを過ぎて → を押すと次の FILE へ | 直す (§3-5)。`-i` の長さが短く出る事は残る |
| `mio_at` は音を補充しない | 塊を読み直す時、`f->pump` なら `sndl_pump` (送りの読みの間も前の音が続く) |

## 2. データの流れ (U194。1 回の送り。720×480・5 Mbps = 625 KB/秒・GOP 0.5 秒 = 約 310 KB【見】)
| 所 | 1 回の量と単位 | 回数 | 読む量 (普通 / 正常な流れの上限 / 鍵が無い流れ) |
|---|---|---|---|
| 当たり (`ps_scan`、時刻だけ) | 塊 32 KiB を読み、束の頭 48 バイトだけ見る | 最大 3 回、1 回 256 KiB まで | 約 190 KB / 768 KB / 同じ |
| 鍵探し (`ps_scan`、鍵) | 束をたどり、鍵の流れの束の中身だけ `mio_at` の窓 (4,096 バイト、3 バイト重ねる) で `mpv_key` が 4 バイトずつ見る | 窓 4 MiB。前へ 1 窓、後ろへ 2 窓まで | 約 160 KB / 約 760 KB (10 Mbps の GOP 1 つ) / 4 MiB・8 MiB |
| 鍵探し (生 `raw_key`) | 同じ窓 (4,096 バイト、3 バイト重ねる) を 4 バイトずつ | 同じ | 同じ |
| 着いた後 (`fill`) | 今のまま 32 KiB ずつ。手前の音は束の単位で捨てる | 音 3 枚 (約 0.5 秒ぶん) を積んでから最初の絵 | 約 500 KB / 約 1.5 MB |

読みの速さは MD §7 の実測 (32 KiB ずつ: USB 2.0 = 7.8 MB/秒、内蔵 HDD = 2.6 MB/秒)。HDD の頭の移動は含まない。全部【見】:
| 時間 | USB 2.0 | 内蔵 HDD |
|---|---|---|
| 送りの読み (普通 約 350 KB / 上限 約 1.5 MB) | 45 ms / 0.2 秒 | 135 ms / 0.6 秒 |
| 鍵が無い流れ (前へ 4.9 MB で効かない / 後ろへ 9 MB で頭へ) | 0.6 / 1.2 秒 | 1.9 / 3.5 秒 |
| 鍵を押してから音まで (Ra266、AC-3 16 枠の復号 約 0.1 秒を含む。普通 / 上限) | 約 0.2 / 0.5 秒 | 約 0.4 / 1.2 秒 |
| 同、最初の絵 (GeForce、I の絵 約 40 ms を足す) | 約 0.25 / 0.55 秒 | 約 0.5 / 1.3 秒 |
- G4 は読みの速さが未測定。Ra266 の HDD の値を借り、I の絵の復元 60〜80 ms で約 0.5 秒。NP21/W (PEGC、`/host`) は 352×240 で 0.5 秒前後、720×480 は 1 秒を超える見込み (根拠が弱い)。受入 8 で実測する。

## 3. 中身
### 3-1 PS の位置の求め方 (ML/mr_ps.c `ps_seek`)
| 案 | 読む量 | 時刻が戻る・飛ぶ VOB | 採否 |
|---|---|---|---|
| A 今の読む位置を基準に、バイトの速さで当てて PTS で直す (割線法、最大 3 回) | §2 | PTS がもっともらしくなければ位置の当たりのまま着く。向きは位置で保つ | **採る** |
| B ファイル全体を PTS で 2 分探索 | 14 回前後 | 区間をまたぐと別の区間へ飛ぶ | 採らない |
| C 開く時に索引を作る | 4.4 GB で 28 分 (HDD)。まばらでも区間の境で壊れる | — | **作らない** |

手順 (時刻は µs、傾きはバイト/ms に丸めてから掛ける = 64 bit であふれない)。鍵の流れ K = 絵 (使っていれば)、無ければ音:
1. `us` = 0 → 頭: `ps->pos` = 0、`st[i].pos` = 開いた時の値 `ps->first[i]`、`st[K].shift` = 0、`ps->drop = MP_NOPTS`、got = 0。
2. 基準: `from` = `ps->pos` (読む位置 = 出ている絵より必ず先)。ファイルの時刻へ: `shift` = `st[K].shift`、`T` = us − shift、`nowf` = `m->now` − shift。
3. 速さ `R` (バイト/ms) = `dur_ms` があれば 大きさ ÷ `dur_ms`、無ければ 750 (= 6 Mbps、目安の定数 `PS_RATE`。最初の当たりにだけ効く)。`D` = |us − now| の ms × R。最初の当たり `g` = from ± D。g はいつも [0, `top`] に丸める (`top` = 大きさ − 64 KiB、負なら 0。平均より軽い終わりの近くで、残りを飛ばさないため)。
4. 直し (最大 3 回、点 a = (from, nowf) から)。`ps_scan` で g から 256 KiB の中の、流れ K の PTS つきの最初の束の時刻 `t` を取る。上から順に:
   - 見つからない → やめる (その g)。
   - g = `top` で t < T (目標は終わりより先) → g = 大きさ にしてやめる (終わりへ着く)。
   - |t − T| ≤ 500 ms → やめる。
   - 位置の差 (g − a.位置) か時刻の差の ms が 0、または 2 つの符号が違う (区間の境をまたいだ) → やめる (その g)。
   - 傾き r = 位置の差 ÷ 時刻の差の ms、a = (g, t)、g = g + (T − t) の ms × r (丸める)。後ろへで g ≥ from になったら、最初の当たり (from − D) に戻してやめる。
5. 鍵探し (§3-3)。着いたら `ps->pos` = 鍵の束の頭、`st[K].pos` = 鍵のファイル位置。鍵の時刻 `tk` = `usec(鍵の束の PTS)` (PTS の無い束なら、探す途中で最後に見た流れ K の PTS。それも無ければ T)。**got = tk + shift が now より送る向きにあればその値、違えば us**。`st[K].shift` = got − tk を書く (時計が送る向きに続き、次の ← が 0 に丸まって頭へ飛ばない)。終わりに着いた時は got = us。
6. 音を使っている時 (K が音の時も): `ps->drop` = 鍵の束の PTS (生の値。5 と同じ代わりの値。どれも無ければ `MP_NOPTS` のまま `st[音].pos` = 鍵の束の頭)、`st[音].pos` = 大きさ (何も積まない)。`fill` は、選んだ音の束で次の条件を満たす最初の物で解く:
   `ps->drop != MP_NOPTS`、`pkt.pts != MP_NOPTS`、(`pkt.pts >= ps->drop` または `pkt.pts < ps->drop − 90000` = 1 秒を超えて戻った = 区間の境)。
   解く時: `st[音].pos = ps->pos + pkt.first`。音の時刻 t = 戻った時は `m->now` (= got。PTS を使うと時計が戻る)、そうでなければ `usec(pkt.pts) + st[K].shift`。`m->next_pts = t`、`m->samples = (t − st[音].start) × m->ao.fmt.rate ÷ 1,000,000`、`ps->drop = MP_NOPTS`。`ps_open` も `drop = MP_NOPTS` で始める。字面 `pkt.pts >= ps->drop` はファイルに 1 回だけ書く (変異の目印)。
- **全長が分からない** (`dur_ms` = 0) → R = 750 から始めて PTS で直る。**時刻が戻る・飛ぶ** → 同じ区間の中は PTS で直り (10 秒 ± 0.5 秒 + GOP)、境をまたぐ時は位置の当たりで着く (10 秒 × R ぶんのバイト。短く出た長さでは R が大きく、10 秒が 20 秒になり得る)。時計は 5 で続く。
- 音の頭は AC-3・LPCM が枠の頭 (`pkt.first`)、MP2 は束の頭からで復号器が次の枠へ同期する。絵とのずれは 1 標本未満。

### 3-2 生の .m1v・.m2v (ML/mr_raw.c `raw_seek` の `cut` の枝)
- **GOP の時刻は使わない** (符号器によって 0 のまま・途中からの値・GOP の頭が無い流れがある。自作の `stream` も 0)。**ビットレートで当てる** (MP3・ADPCM と同じ「おおよそ」)。
- `R` (バイト/ms) = `info.bitrate` ÷ 8000。分からない時 (0x3ffff) は今までの平均 = `st->pos` ÷ `m->now` の ms (now ≥ 1 秒の時)。どちらも無い (`-t` で開いた直後など) → **NOSYS** (頭から再生を続ける)。
- `from` = `st->pos`、g = from ± D ([0, 大きさ] に丸める)。PTS の直しは無い。鍵探しは §3-3。got = now + (鍵の位置 − from) ÷ R (0 より小さければ 0)。絵は `picture` が got から積む。`shift` は触らない (いつも 0)。

### 3-3 鍵の探し方と、向きの保証
- **鍵 = 列の頭 (B3) か GOP の頭 (B8)** の先に来た方。新しい `mpv_key(p, n)` (ML/unit.c) が `start_code` で 4 バイトずつ探す。GOP の頭の後は I。列の頭の後が P でも `skip_key` = 1 が I まで捨てる。I の開始符号は鍵にしない (種類を読む決めと、場の絵の 2 枚目を拾う件を持ち込まない)。
- PS は `ps_scan` 1 つが時刻取りと鍵探しを兼ねる: **g から pack の頭 (0xBA) に合わせてから** `packet` で束をたどり、流れ K の束だけ見る。時刻取りは PTS つきの最初の束で戻る。鍵探しは束の中身を窓で見る (K が音なら PTS つきで枠の頭のある最初の束が鍵)。束をまたぐ開始符号は見ない (その鍵は見送り、次の鍵になる。DVD は GOP が pack の頭から始まる)。
- 窓 `MEDIA_KEYSPAN` = 4 MiB (目安の定数)。
| 向き | 決め |
|---|---|
| 前へ | g < from なら g = from。[g, g + 4 MiB) の最初の鍵。**鍵は from 以降 = 出ている絵より必ず先**。ファイルの終わりまで無ければ `pos` = 大きさ (終わり → 次の FILE)。窓の中に無ければ NOSYS (何も変えない) |
| 後ろへ | 窓 [g, min(g + 4 MiB, lim))、lim の初めは from。最初の鍵を、**鍵の時刻 < nowf** (PS だけ) **または 鍵の位置 ≤ from − D/2** なら採る。だめなら lim = g、g = g − 4 MiB (0 で止める) でもう 1 窓。それでもだめ・g が 0 に着いた → **頭** |
- 位置の条件は、区間の境で時刻が比べられない時のため (バイトの順は中身の順)。4 MiB 以内に鍵がある流れでは、鍵の間隔が 10 秒より長くても → は次の鍵へ進み、← は 2 窓目で前の鍵に着く。

### 3-4 送った後 (ML/media.c)
| 物 | 送った後 |
|---|---|
| 置き場・復号器 | 今のまま全部空にして `flush`。最初の I は解いてすぐ出る。閉じていない GOP の頭の B は今の `skip_key` = 2 が捨てる (崩れた絵は出ない) |
| 絵の時刻 | `disp = got`・`held = 0` (今のまま)。`media_seek` の `shift = 0` の行は消す (PS の読み手が毎回書く。ほかの読み手の流れは `shift` が 0 のまま)。最初の絵は PTS + `shift` = got |
| 時計と音 | `now = got`。音があれば、最初の枚を積んだ時からその枚の pts (§3-1 の 6 の t ≥ got)。音が無ければ最初の絵で `start_clock`。**`m->samples = got * …` の行は字面を変えない** (`seek_clock` の目印)。`media_step` の A は変えない |
| 飛ばした枚数 | C の捨てる枝を `if (!m->skip_key || m->catching_up) m->dropped++` にする (新しい状態は足さない)。`flush` で消えた控えは今も数えていない |

### 3-5 長さが短く出ている .vob で → が再生を終える件
- 原因【確】: `seek_media` の `target >= info.dur_ms` → 0 (次の FILE) と、`media_seek` の長さでの切り。
- 直し: **絵の流れを持つファイル (`info.v_codec` ≠ 0。`-a` の時も) は、長さを終わりの判定に使わない**。`seek_media` は `pos`・`target` を長さで切らず、`media_seek` も切らない (条件に `!m->info.v_codec &&` を足す。字面は 1 回だけ)。終わりは読み手が決める (§3-1 の 4・§3-3)。音だけのファイルは今のまま。

### 3-6 mplay の操作
| 事 | 決め |
|---|---|
| ← → を押し続ける | 絵を出している時 (`watching`) だけ: 送りが成功したら `settling` = 1。その間の相対の送りは掛けずに ms を `owed` に足して 1 を返す。src_media.c の `step` は、送った後に出した絵の枚数 (`media_info` の `shown`) が増えた時か、`media_step` が 0 以外を返した時に `settling` = 0 にする (遅れ続ける機械では 2 が長く返らないので、枚数でも見る)。その時 1・負なら `owed` を捨ててそのまま返し、ほかで `owed` があれば 1 回にまとめて送って 0 を返す。→ 絵が 1 枚出てから次の送りが掛かり、押している間も絵が替わる。`media_step` は仕事が無ければ必ず 2 を返すので、終わりに着いた・絵が来ない時も待ち続けない。`media_info` を呼ぶのは `settling` の間だけ。mplay.c の `play` (たまった鍵を数える) は変えない。FILE を閉じる時に 2 つを 0 に戻す |
| 音だけ (`-a`・音のファイル・CD) | 今のまま (たまった鍵を数えて 1 回で送る) |
| 一時停止中 | `media_seek` が `m->peek = (paused && vi ≥ 0)`。`media_step` は、頭の「一時停止で戻る」を `peek` の間は通し、B の出す条件を `m->peek \|\| m->now >= m->wait->pts` にし (鍵の束に PTS が無く絵の pts が時計より先でも出る)、出した所で `peek = 0`。音なしの時、`peek` の間は `now = wait->pts` だけ入れて `start_clock` を呼ばない (再開の `media_pause` が呼ぶ)。音は枚を積むだけで鳴らない |
| `-t` | 同じ道を頭から通る (from = 0、now = 0)。PS は長さが無くても着く。長さを越える値は次の FILE |
| `-v` | 絵だけ。`drop` は使わない |
| 送れない時 | 何も出さない (音の道と同じく再生を続ける) |

### 3-7 ファイラと GUI
- assets/filetypes に「# 動画」と .mpg・.vob・.m1v・.m2v = `/bin/mplay.bin` の 4 行。`ft_find` は `strcasecmp(dot, ft_table[i].ext) == 0` の 1 行にし、`len`・`elen` を消す (`<strings.h>`)。`VTS_01_1.VOB` も .MP3 も開く。
- 開いて戻る道【確・読みだけ】: `fl_action_enter` → `ft_find` → `fl_exec_program` (`sh_launch`) → mplay の `screen_open` (`gfx2_draw_enter` = KAPI `display_enter`) が全画面を取り、終わりに閉じる → `fl_loop` が全体を描き直す。足すコードは無い。GUI の端末からは MD §8 の「全画面のアプリの今の形」で、段 5 から動画で使っている道。

### 3-8 知っている制限
- 途中に列の頭も GOP の頭も無い流れ、4 MiB 先までに鍵が無い流れは送れない (前へは効かず、後ろへは頭)。
- `-a` で区間の境を再生で越えた後は、音が `shift` を持たないので、最初の ← 1 回だけほぼ同じ所へ着く。
- 区間の境をまたぐ送りは「おおよそ」。鍵の直後 1 秒以内に境がある時、音は境の後の束から got の時刻で始まり、絵とのずれが残る (次の送りで戻る)。
- 1 秒を超える遅れから戻る時、鍵の後の GOP の頭の B 数枚は `dropped` に入らない。`-i` の長さは短く出たまま。

## 4. ファイルごとの変更 (見積もり。コード 約 165 行、検査 約 110 行)
| ファイル | 変更 | 行 |
|---|---|---|
| ML/mr_ps.c | `Packet.pack`、`Ps.first[2]`・`drop`、新 `ps_scan`、`seek` を `ps_seek` に、`fill` の音の解き方、`ps_open` が `first`・`drop` を入れる | +95 |
| ML/mr_raw.c | 新 `raw_key`、`raw_seek` の `cut` の枝 | +38 |
| ML/unit.c・media_int.h | 新 `mpv_key`。`Media.peek`、`MEDIA_KEYSPAN`、宣言 | +8・+3 |
| ML/media.c | `media_seek` (長さの条件、`shift = 0` を消す、`peek`)、`media_step` (頭・B・`start_clock`・`dropped` の条件) | +8 |
| ML/mio.c | `mio_at` の読み直しで `sndl_pump` | +1 |
| userland/cmds/mplay/src_media.c | `seek_media` の長さの扱いと `owed`・`settling`、`step`、`close_media` | +15 |
| userland/shell/cmd_filer.c | `ft_find` | −3 |
| assets/filetypes、docs/manpages/mplay.1 (KEYS・`-t`) | 5 行、書き直し 3 行 | +8 |
| MD §3-1・§3-5・§7・§8・§12、S5 §5、S8 §5 | §1-2 の表のとおりに直し、§7 に実測 | — |
| tests/support/fixtures/media/player.c、tests/sound/media_core.py、tests/registry.toml | 場面 4 つ、変異 2 本、`expect` の文 | +110 |

| 新しい関数 | 仕事 |
|---|---|
| `u32 mpv_key(const u8 *p, u32 n)` (unit.c) | 最初の B3・B8 の位置。無ければ n |
| `static int ps_scan(Media *m, u64 g, u64 lim, int k, int key, Hit *h)` (mr_ps.c) | pack に合わせて [g, lim) の束をたどる。`key` = 0: 流れ k の PTS つきの最初の束。1: 最初の鍵。`Hit` = 束の位置・鍵の位置・PTS (無ければ途中で最後に見た物)。1 = あった、0 = 無い、2 = ファイルの終わり、負 = 誤り |
| `static int ps_seek(Media *m, s64 us, int back, s64 *got)` (mr_ps.c) | §3-1・§3-3 |
| `static int raw_key(Media *m, u64 g, u64 lim, u64 *key_pos)` (mr_raw.c) | 同、生の流れ |

## 5. 検査・受入・段
- 登録検査は足さない。`media_core` に場面と変異を足す。触るファイルにある今の変異の目印: media.c = `late_key`・`seek_clock`・`ignore_mmx`、unit.c = `no_rff`・`ignore_pts`、mr_ps.c = `first_audio`、mr_raw.c = `wrong_layer`。**どの `old` の字面も変えず、ファイルに 1 回だけのままにする**。`dropped` の数え方を変えるので、今の場面の枚数が動かない事を `media_core` で確かめる。
- ほかに回す: `input_exec_command` (cmd_filer.c)、`package_machines` (filetypes)、`docs_links`・`docs_source_refs`。
| 場面 (素材は `stream(groups=…)`・`vob(…)`・`pes` で作る) | 確かめる事 |
|---|---|
| PS の送り (GOP 30 個・AC-3 つき) | 1 秒流して +2 秒: got が目標 ± (0.5 秒 + GOP)、最初の絵の pts = got、最初の音の枚の pts が got 以上で got + 1 枠未満。**その後も音が最後まで続き**、鳴った標本数が残りの長さに合う。−2 秒: got が前より小さい。止めて送る: 絵が 1 枚だけ増えて時計が進まない。送り待ちの間に頭へ戻しても音が頭から出る。終わりを越える: 次の step が 1。`dropped` = 0 |
| 生の .m2v の送り | 開いた直後は NOSYS。1 秒流して前へ: 残りの枚数が減る。後ろへ: 増える。0 へ: 全部出る |
| つないだ PS (時刻が戻る、長さが半分に出る) | 長さを過ぎた所へ送っても終わらず、2 本目の絵が出る。**境を越えた後の −2 秒で頭へ飛ばない** (got が前より小さく 0 でない、残りの枚数が全体より少ない)。その後も最後まで流れる |
| 鍵の束に PTS が無い PS | 止めて送る: 絵が 1 枚出る |
- `owed` (押し続け) は、player.c から `seek_media` に届けば PS の場面に足し (続けて 3 回掛けて、絵が出るまで 1 回目だけが効く)、届かなければ受入 1 で見る。
- 足す変異 (2 本): `early_audio` = mr_ps.c `pkt.pts >= ps->drop` → `1`、fail `FAIL seek sound`。`clamp_video` = media.c `!m->info.v_codec &&` → 空、fail `FAIL seek past length`。
- 受入 (利用者の入口から。PC-98 = NP21/W と Ra266、PowerMac = QEMU と G4 で同じ手順):
  1. `mplay` で 1 秒ごとに光って鳴る 60 秒の .mpg: → 3 回・← 2 回。毎回絵が先へ・手前へ動き、光と音が合う。押し続けると、押している間も絵が次々に替わり、離すと音と絵が続く。
  2. 空白で止めて → ←: 絵が替わって止まったまま。空白で、その絵から音と一緒に続く。
  3. `mplay -t 0:30 a.mpg`: 30 秒付近から。`-t 9:00`: 次の FILE か終わり。
  4. 自作のつないだ .vob: → を押し続けて最後まで行き、途中で終わらない。境を越えてから ← で頭へ飛ばない。終わりで次の FILE。
  5. .m1v・.m2v: → ← が効く。`-a a.mpg`: 行の時刻が 10 秒ずつ動く。`-v` も。
  6. 送っただけでは、終わりに「飛ばした枚数」が出ない。
  7. `filer` で .mpg と大文字の .VOB を Enter: 全画面で流れ、q でファイラに戻る。GUI の端末から `mplay a.mpg` と `filer` 経由: 終わると GUI に戻る。
  8. 送ってから絵・音が出るまでの時間を測り、MD §7 に書く (Ra266 の USB 2.0・内蔵 HDD、G4、NP21/W)。
- 段: **10a** = ライブラリ (ML の 6 ファイル) と `media_core` の場面・変異。**10b** = mplay・ファイラ・filetypes・man・文書、受入 1〜8。どちらも半日〜1 日、両機種の `make all`。

## 6. 決まった事
- ファイラの拡張子は大文字小文字を区別しない (`ft_find` の `strcasecmp`、全部の種類に効く)。
- 送った先の位置は画面に出さない (絵の上に文字を重ねる仕組みは段 10 で作らない)。送れない時も何も出さない。
- 索引は作らない。生の流れは GOP の時刻を使わない。鍵は列の頭と GOP の頭だけ。
- 時計は送る向きに続ける。絵の流れを持つファイルは長さを終わりの判定に使わない。
- 絵を出している時は、絵が 1 枚出るまで次の送りを掛けない。止めている間の送りは鍵の絵を 1 枚出す。送りで捨てた絵は飛ばした枚数に数えない。

## 7. 未確認
- 時間は全部見積もり (§2)。G4 と NP21/W の読みの速さ、HDD の頭の移動、CPU の道の I の絵 1 枚の時間は測っていない。
- 鍵と音の PTS の離れ (0.1〜0.7 秒と見た) は規格の作りからの推定で、実物の .vob では測っていない。
- pack の頭に合わせた後でも、NAV や LPCM の中身に偶然 `00 00 01 BA` があると束を読み違える。時刻が合わなければ位置の当たりに落ちるが、手当ては足していない。
- GUI の端末・ファイラから開いて戻る道はコードを読んだだけ (`display_enter` の所有の切り替えの中、`sh_launch` の中は追っていない)。ファイラは戻るとすぐ描き直すので、mplay の終わりの文は読めない見込み (今の .mp3 と同じ)。
- `mio_at` に `sndl_pump` を足した時、送りの読みの間の音が切れないか (枚の残りは最大 約 0.5 秒)。押し続けの間、音が短く出て切れる聞こえ方。
- ffmpeg などが作る PS で、列の頭・GOP の頭が束の境をまたぐ割合。
- 規格の PDF との照合はしていない (GOP の頭の後は I、列の頭の後は I か P、は規格の覚えで書いた)。
