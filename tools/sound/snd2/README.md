# IS ゲスト受入（PM 実施）

## PC-98 の PCM 採取

ホスト側は再生前から採取する。例は別端末で実行し、再生終了後に Ctrl-C で止める。

```sh
mkdir -p capture
while :; do
    curl -fsS "${NP21W_AIDEBUG_URL:-http://127.0.0.1:8025}/api/sound?pcm=1" -o "capture/$(date +%s%N).json" || break
    sleep 0.25
done
```

各 JSON の ok・rate・frames を確認し、pcm を base64 復号して s16le ステレオとして読む。各窓は frames_total を終端にして重複を除く。採取自体に空白があれば再測定する。

### ソフト OPNA の曲中 PCM

PC-98 の窓 1 での固定曲の採取と 2 回の判定は [SND-SOFT-GAP の受入台本](../snd-gap/pc98emu-acceptance.md) を参照。

### PCM の割り込み禁止時間 (IRQ10)

1. `make kernel-tick-probe` の診断像で `kdebug on` で再起動し、`/etc/machine.cfg` の `snd.fm` を `soft` にして、シリアル出力の保存を始める。
2. ゲストで `tickprobe start` → `mucom play /tmp/finite.muc` → 再生中に CTRL+STOP → シェルに戻ったら `tickprobe stop`。停止時の出力を `if0.serial` に保存する。
3. 同じ像・同じ起動の NP21/W でホストから `python3 tools/sound/snd2/sound_rate.py > rate.json`、続けて `python3 tools/sound/snd2/verify_if0.py rate.json if0.serial` を実行する。PCM IRQ と snd-advance を含む必須経路で欠測 0、最大 1,450 µs 以下なら終了値 0。
