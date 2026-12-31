# media_core の素材

1 kHz の正弦波を ffmpeg (libmp3lame) で作った。音は自作で、第三者の録音は無い。`F` は `ffmpeg -y -f lavfi`。WAV は、振れ幅 ±12,000 の矩形波 525 Hz を Python の wave で書いてから ADPCM にした。

| ファイル | 作り方 | 中身 |
|---|---|---|
| cbr.mp3 | `F -i "sine=frequency=1000:sample_rate=44100:duration=1" -ac 2 -c:a libmp3lame -b:a 64k -id3v2_version 3 -write_id3v1 1 -metadata title=tone` | 固定 64 kbps、2 ch、Info、ID3v2・ID3v1 |
| vbr.mp3 | `F -i "sine=frequency=1000:sample_rate=44100:duration=1" -ac 1 -c:a libmp3lame -q:a 5 -id3v2_version 0` | 可変、1 ch、Xing (枠 40) |
| plain.mp3 | `F -i "sine=frequency=1000:sample_rate=22050:duration=1" -ac 1 -c:a libmp3lame -b:a 32k -id3v2_version 0 -write_xing 0` | MPEG-2、固定 32 kbps、1 ch、札なし |
| ima.wav | `ffmpeg -i i.wav -c:a adpcm_ima_wav` (11,025 Hz・2 ch・1 秒) | IMA ADPCM、塊 1,024 バイト = 1,017 フレーム、11 塊 |
| ms.wav | `ffmpeg -i m.wav -c:a adpcm_ms` (11,025 Hz・1 ch・2 秒) | MS ADPCM、塊 1,024 バイト = 2,036 フレーム、11 塊 |
| tone.flac | 矩形波 1 kHz (44,100 Hz・2 ch・0.25 秒) を `ffmpeg -i a.wav -c:a flac -frame_size 1152` | FLAC 16 bit、11,025 フレーム、SEEKTABLE なし |
| hi.flac | 矩形波 1 kHz (96,000 Hz・1 ch・0.125 秒) を `ffmpeg -i h.wav -c:a flac -sample_fmt s32` | FLAC 24 bit、12,000 フレーム |
| sine.ogg | `F -i "sine=frequency=1000:sample_rate=44100:duration=2" -ac 2 -c:a libvorbis -q:a 0` | Vorbis、88,200 フレーム |
| mono.ogg | `F -i "sine=frequency=1000:sample_rate=22050:duration=1" -ac 1 -c:a libvorbis -q:a 0` | Vorbis、鎖の 2 本目に使う |
| st.ac3 | `F -i "sine=frequency=1000:sample_rate=48000:duration=1" -ac 2 -c:a ac3 -b:a 96k` | AC-3 2/0、32 枠 × 384 B = 49,152 フレーム |
| st44.ac3 | 同上、`sample_rate=44100` | 29 枠 (416 B と 418 B) = 44,544 フレーム |
| mono.ac3 | 同上、`sample_rate=32000`・`-ac 1 -b:a 64k` | AC-3 1/0、21 枠 = 32,256 フレーム |
| s51.ac3 | 300・500・700・60・1,100・1,300 Hz の `sine=f=…:r=48000:d=0.5` 6 本を `join=inputs=6:channel_layout=5.1:map=0.0-FL\|1.0-FR\|2.0-FC\|3.0-LFE\|4.0-BL\|5.0-BR`、`-c:a ac3 -b:a 224k` | AC-3 3/2 + LFE、16 枠 × 896 B = 24,576 フレーム |
| e.eac3 | st.ac3 と同じで `duration=0.25`・`-c:a eac3` | E-AC-3 (断る物) |
| bars.m1v | `ffmpeg V -i raw30.yuv C -f mpeg1video` | MPEG-1、64×48、30 枚/秒、30 枚 (I 3・P 9・B 18)、B で終わる |
| av.mpg | `ffmpeg V -i raw30.yuv S(1) C A` | MPEG-1 の PS。絵 30 枚 + MP2 39 枠 (44,928 フレーム) |
| ashort.mpg | `ffmpeg V -i raw30.yuv S(0.5) C A` | 同、絵 30 枚 + 20 枠 (23,040 フレーム)。音が先に終わる |
| vshort.mpg | `ffmpeg V -i raw15.yuv S(1) C A` | 同、絵 15 枚 + 39 枠。絵が先に終わる |

絵の素材の `V` は `-f rawvideo -pix_fmt yuv420p -s 64x48 -r 30`、`C` は `-c:v mpeg1video -b:v 120k -g 12 -bf 2 -aspect 4:3`、`A` は `-c:a mp2 -ac 1 -b:a 64k -f mpeg`、`S(秒)` は `-f lavfi -i "sine=frequency=1000:sample_rate=44100:duration=秒"`。raw30.yuv・raw15.yuv は次の台本に枚数 (30・15) と名前を渡して作る。

```python
import sys
# 64x48 yuv420p、n 枚。上 32 行 = 赤・緑・青の縦縞 (BT.601)、下 16 行 = 明るさ 40 + 6k の灰 (k = こまの番号)
n = int(sys.argv[1]); out = open(sys.argv[2], "wb")
col = [(81, 90, 240), (145, 54, 34), (41, 240, 110)]
for k in range(n):
    y = bytearray(); u = bytearray(); v = bytearray()
    for r in range(48):
        for x in range(64):
            y.append(col[min(x * 3 // 64, 2)][0] if r < 32 else 40 + 6 * k)
    for r in range(24):
        for x in range(32):
            c = col[min(x * 3 // 32, 2)] if r < 16 else (0, 128, 128)
            u.append(c[1]); v.append(c[2])
    out.write(y + u + v)
```
