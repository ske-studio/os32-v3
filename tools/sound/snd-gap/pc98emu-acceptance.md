# SND-SOFT-GAP の pc98emu 受入

## PM が準備する構成

- pc98emu の現行枠 2 の ini を元に窓 1 用のコピーを作り、音源の差分を `SNDboard=8` にする。枠 1 で使う NHD・シリアル・ai-debug のパスやポートは既存の枠間の割当を使う。元 ini と比較した差分を保存する。現行の枠 2 ini はこの作業木にないため、割当値の記入と ini の作成は PM 側で行う。
- FM と CS4231 の認識を起動ログで確認する。`kdebug on` を設定して再起動し、`/etc/machine.cfg` の `snd.fm` を `soft` にする。
- 窓 1 の実構成を `route.txt` に残す。起動時は `[pcm] BIOS 0F40h=… irq … dma …` 行と ini の差分を保存する。再生中は pc98emu の I/O・IRQ 観測で open 時の 0F40h への書き込み、実際に使われた DMA チャネル、PCM の PI を届けた IRQ を保存する。停止を伴う観測は構成確認用の再生で行う。観測できなかった欄には「未観測」と書き、エミュレータのクロック設定も記録する。台帳の DMA #3 と異なる実測値が出た場合は、初期値・稼働値・観測方法を PM に渡して受入条件を確認する。
- `make kernel-snd-gap` の `build/out/snd-gap/` から診断カーネルと対応する常駐モジュール一式を同じ世代で用意する。`snd_gap.bin` は HostDrv のルートに置く。比較観測には通常の PC-98 像を使い、`kdebug off` を設定して再起動する。別の音診断と同時に走らせると複写時間や DMA 観測時刻に影響するため、同じ試行で併用しない。

## 固定曲と採取

この台本は `mucom88_pcm` の自然終了用の曲を使う。

```sh
printf 'A @1 v12 o4 l4 cde\n' > finite.muc
```

`finite.muc` をゲストの `/tmp/finite.muc` に置く。参照は作業木の `tests/support/fixtures/mucom88/finite.pcm.gz`。S16LE、ステレオ、22,050 Hz の 157,946 フレームで、DRAIN の最終 period の 6 フレームをゼロで埋めると 157,952 フレーム。sampl1 の参照には先頭 10 秒しかなく、ホストの試験は ESC 相当で止めている。sampl1 で欠音を追加調査する場合は先頭 10 秒を別途照合し、自然終了の判定はこの固定曲で行う。

1. HostDrv に空の `take-01` から `take-02` のディレクトリを作る。各回ともゲストのシェルに戻った状態で `/host/snd_gap.bin arm` を実行する。エラーならコードを記録して、その回の再生は始めない。
2. 各回のホスト側保存先に空の `take-NN/sound/` を用意する。rshell を閉じ、別端末で下の採取を始める。再生前に最初の JSON の取得完了を確認してから、キー入力でゲストに `mucom play /tmp/finite.muc` を送り、自然終了まで待つ。シェル復帰後の窓を 1 枚以上保存してから採取を止める。
3. シェル復帰後、例えば `/host/snd_gap.bin read /host/take-01` を実行する。番号は各回の保存先に合わせる。エラー時もゲストの終了状態、コンソールログ、作成済みファイルを保存する。次の arm で前回のデータが置き換わる。受入中の ESC や同一回のコマンド再投入は行わない。
4. 2 回終了後に、作業木のルートから照合器を実行する。

ホストの別端末で採取する例。窓 1 への `NP21W_AIDEBUG_URL` と、ゲストの `/host/take-NN` に対応するホスト側パス `TAKE_DIR` を先に設定する。

```sh
mkdir -p "$TAKE_DIR/sound"
while :; do
    snapshot="$TAKE_DIR/sound/$(date +%s%N).json"
    curl -fsS --max-time 15 "$NP21W_AIDEBUG_URL/api/sound?pcm=1" \
        -o "$snapshot.part" || break
    mv -- "$snapshot.part" "$snapshot" || break
    sleep 0.25
done
```

```sh
python3 -B tools/sound/snd-gap/verify_snd_gap.py /path/to/captures
```

## 照合と受入

- `guest ring match: PASS` は提出 PCM と退役リングの期待 PCM とのバイト一致、DRAIN 成功、`underruns=0`、`epoch=0`、`lost=0` を示す。余白内で PI 例外を使った period の件数を各回で出す。NP21/W が空のまま period を読み終え、ゲストが後から同じ period を満たすと、退役時のリングは一致し得る。退役リングの一致だけでは SND-SOFT-GAP の解消を判定できない。
- `external PCM: PASS` は同じ再生で NP21/W が出力した `/api/sound?pcm=1` の PCM の照合結果。S16LE ステレオ、22,050 Hz の生データを `frames_total` で連結する。重複窓は終端を使って除き、欠測やカウンタの巻き戻りは失敗にする。開始前が 8,000 Hz なら、22,050 Hz に切り替わった最初の窓から採る。開始前が 22,050 Hz なら、最初の窓の終端より後を採る。前の演奏や他の音が混ざらない状態で実行する。
- 最初の非ゼロのステレオフレームを 1 回だけ位置合わせし、そこから DRAIN 末尾まで期待 PCM と比較する。曲頭のゼロ区間は位置合わせに含めない。曲中の予期しないゼロ区間は期待 PCM 上のフレーム範囲で報告する。レート変更、採取漏れ、音量・ミキサー差などで比較できない回は合格に数えず、設定と生 JSON を残す。
- 受入には現行構成の確認と、同じ 2 回の `guest ring + external PCM` の全回 PASS が必要。採取が再現に与えた影響を調べる場合は、製品像で手順 2 の再生と外部採取を行い、別の保存先に置く。製品像の外部採取が 8 回分そろえば `--external-only` で照合できる。

## 採取口の出力形式

各回に `submitted.pcm`、`dma.pcm`、`dma-tail.pcm`、`periods.bin`、最後に `capture.json` を書く。PCM はヘッダなしのステレオ S16LE。提出側は `snd2_stream_write` が受理したバイトだけ。DMA 側は最初の退役 period から最後に有効フレームが含まれた period までで、途中の空 period と部分補充のゼロも含む。その後、停止処理に入るまでに退役が観測された空 period は `dma-tail.pcm` に入る。停止処理中の未退役部分は採取の範囲外。ゲスト内の PCM は開始位置を調整せず、無音も含めて照合する。

`periods.bin` のレコードは 44 バイトで、0 始まりのレコード番号は退役順。11 個の LE u32 は `seg_n, seg_first, hw_before, hw_after, ms, from_pi, copy_us, append_ms, append_last_hw, append_hw, append_flags` の順。空の period の `seg_first` は `0xffffffff`、最後の 4 語は 0。

- DMA の位置はリング内フレーム数。`from_pi` は 1 が PCM 割込み。複数 period を一度に退役させたときは観測位置と時刻が共通。
- `copy_us` は 1 period の複写前後を PC-98 のタイマで測った値。`max_pi_copy_us` は PI 経由の最大値。計測の呼び出し、記録更新、割込み全体の時間はこの値に含まれない。`0xffffffff` はタイマ読み取り失敗。
- 最後にデータを追加した補充の観測時刻が `append_ms`、その時点で HAL が保持していた位置が `append_last_hw`、補充が使った DMA 位置が `append_hw`。起動前の prime ではリセット時刻と位置を記録する。
- `append_flags` の bit 0 は最後の追加が PI 経由だったこと、bit 1 は最後の追加が次 period の余白内で PI 例外を使ったこと、bit 2 はこの period のいずれかの追加でその例外を使ったことを表す。追加が空振りした場合は前回の記録を維持する。bit 2 を数えれば、分割補充で後続の追加が例外を使わなかった period も含められる。余白内の補充は外部出力を確認すべき手掛かりで、件数だけで欠音を判定しない。

`capture.json` の正常例。ここでの数値は例。

```json
{
  "device": "soft_opna",
  "rate": 22050,
  "period": 256,
  "lead": 7,
  "stop": "drain",
  "rc": 0,
  "underruns": 0,
  "epoch": 0,
  "lost": 0,
  "written": 157952,
  "played": 157952,
  "periods": 617,
  "data_periods": 617,
  "max_pi_copy_us": 10
}
```

`stop` と `rc` は DRAIN の要求と終了結果、カウンタはストリーム解体直前。再同期・曖昧な観測・容量超過は `epoch` または `lost` で判定する。録音漏れ・値の不一致・無音区間があれば該当回の提出 PCM と退役の時系列を照合する。
