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
| bars.m2v | `ffmpeg V -i raw30.yuv -c:v mpeg2video -b:v 150k -g 12 -bf 2 -aspect 4:3 -f mpeg2video bars.m2v` | MPEG-2、64×48、30 枚/秒、30 枚 (I 3・P 8・B 19) |
| av.mpg | `ffmpeg V -i raw30.yuv S(1) C A` | MPEG-1 の PS。絵 30 枚 + MP2 39 枠 (44,928 フレーム) |
| av.ts | `ffmpeg -i av.mpg -c copy -f mpegts av.ts` | MPEG-1 の絵 30 枚 + MP2 39 枠、188 バイト単位 |
| av.avi | `ffmpeg -i av.mpg -c copy av.avi` | MPEG-1 の絵 30 枚 + MP2 39 枠、空の絵と奇数長の chunk を含む |
| av.mp4 | `ffmpeg -i av.mpg -c copy av.mp4` | moov は末尾 |
| av.mov | `ffmpeg -i av.mpg -c copy -movflags +faststart -f mov av.mov` | moov は先頭 |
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

段 7b の av2.mpg は次のコマンドで作る。

```sh
ffmpeg -f rawvideo -pix_fmt yuv420p -s 64x48 -r 30 -i raw30.yuv -f lavfi -i sine=f=1000:r=48000:d=1 -c:v mpeg2video -b:v 150k -g 12 -bf 2 -aspect 4:3 -c:a mp2 -ac 1 -b:a 64k -f vob av2.mpg
```

film.m2v は bars.m2v の偶数の表示番号で repeat_first_field を立て、top_field_first を落とす。各 GOP は偶数枚。field.m2v は断りの確認用に picture_structure だけを上の場に変える。

```python
from pathlib import Path
import re
for name in ('film', 'field'):
    data = bytearray(Path('bars.m2v').read_bytes())
    for m in re.finditer(b'\0\0\1[\x00\xb5]', data):
        i = m.end()
        if data[i-1] == 0:
            tr = int.from_bytes(data[i:i+2], 'big') >> 6
        elif data[i] >> 4 == 8:
            if name == 'field':
                data[i+2] &= ~2
            elif tr % 2 == 0:
                data[i+3] = (data[i+3] & 127) | 2
    Path(name+'.m2v').write_bytes(data)
```

段 7c の ilace.m2v は場ごとに縞が右へ 2 画素進む。上の台本で
輝度の `min(x * 3 // 64, 2)` を `((x - 4*k - 2*(r&1)) % 64)*3//64`、
色差の `min(x * 3 // 32, 2)` を `((x - 2*k - (r&1)) % 32)*3//32`
に替え、30 枚を raw30i.yuv に書く。下の灰色の帯は同じ。

```sh
ffmpeg -f rawvideo -pix_fmt yuv420p -s 64x48 -r 30 -i raw30i.yuv -c:v mpeg2video -g 12 -bf 2 -flags +ildct+ilme -top 1 -b:v 300k -aspect 4:3 -alternate_scan 1 -intra_vlc 1 -non_linear_quant 1 -qmax 28 -dc 10 -seq_disp_ext 1 -f mpeg2video ilace.m2v
ffmpeg -f rawvideo -pix_fmt yuv420p -s 64x48 -r 30 -i raw30.yuv -c:v mpeg2video -g 12 -bf 2 -flags +ildct+ilme -top 1 -b:v 150k -aspect 16:9 -f mpeg2video base.m2v
```

film32.m2v は base.m2v の表示順に 3 場と 2 場を交互に割り当てる。
GOP をまたいで 4 枚周期の top_field_first を保つ。

```python
from pathlib import Path
import re
data = bytearray(Path('base.m2v').read_bytes())
base = end = 0
for m in re.finditer(b'\0\0\1[\x00\xb5\xb8]', data):
    i = m.end()
    if data[i-1] == 0xb8:
        base = end
    elif data[i-1] == 0:
        k = base + (int.from_bytes(data[i:i+2], 'big') >> 6)
        end = max(end, k+1)
    elif data[i] >> 4 == 8:
        data[i+3] = (data[i+3] & 0x7d) | (0x82, 0, 2, 0x80)[k%4]
        data[i+4] |= 0x80
Path('film32.m2v').write_bytes(data)
```

段 14 の MKV は生の MPEG-2 に表示時刻を補い、音の開始だけを 0.5 秒ずらした物も作る。

```sh
ffmpeg -fflags +genpts -i bars.m2v -i st.ac3 -c copy av.mkv
ffmpeg -fflags +genpts -i bars.m2v -itsoffset 0.5 -i st.ac3 -c copy late.mkv
```

### AAC-LC (MEDIA_STAGE12_DESIGN §8)

```
ffmpeg -f lavfi -i sine=frequency=1000:sample_rate=44100:duration=1 -ac 1 -c:a aac -aac_pns 0 -b:a 80k -f adts tone.aac
ffmpeg -f lavfi -i sine=frequency=1000:sample_rate=22050:duration=1 -ac 2 -c:a aac -aac_pns 0 -b:a 80k -f adts st.aac
```

段 12b の TS は次のコマンドで作る。M4A と Xiph レース 4 枠の MKA は
media_core が tone.aac の頭を外し、tests/support の mp4gen・mkvgen で組む。

```sh
ffmpeg -f lavfi -i testsrc2=size=64x48:rate=30:duration=1 -i tone.aac -c:v libx264 -profile:v baseline -g 10 -b:v 20k -c:a copy -muxdelay 0.7 -pat_period 1 av264.ts
```

段 13a (MEDIA_STAGE12_DESIGN §8)。左 8・上 6 画素を除く切り抜きと、絵ごとに明るさが変わる縞。

```sh
ffmpeg -loglevel error -f lavfi -i "nullsrc=s=64x48:r=30:d=1,geq=lum='40+4*N+64*gte(X,32)+24*lt(Y,6)':cb='80+96*gte(X,16)':cr='176-96*gte(X,16)'" -c:v libx264 -profile:v baseline -g 10 -qp 12 -x264-params aud=1 -f h264 s.264
ffmpeg -loglevel error -r 30 -i s.264 -i tone.aac -c copy av264.mkv
```

段 13b。crop は上下で色も変える。seek は IDR 間隔を 10 枚に固定し、
MKV の 25 fps と SPS の 30 fps を区別する。MP4 は mp4gen.avc で組み、
末尾のゼロ・空 NAL・途中 40 バイトの破損・末尾の切断を別々に試す。

```sh
ffmpeg -loglevel error -f lavfi -i "nullsrc=s=64x48:r=30:d=1,geq=lum='40+4*N+64*gte(X,32)+24*lt(Y,6)+16*gte(Y,32)':cb='80+96*gte(X,16)+32*gte(Y,16)':cr='176-96*gte(X,16)-32*gte(Y,16)'" -c:v libx264 -profile:v baseline -g 10 -qp 12 -x264-params aud=1:crop-rect=8,6,6,4 -f h264 crop.264
ffmpeg -loglevel error -f lavfi -i "nullsrc=s=64x48:r=30:d=1,geq=lum='40+4*N+64*gte(X,32)+24*lt(Y,6)':cb='80+96*gte(X,16)':cr='176-96*gte(X,16)'" -c:v libx264 -profile:v baseline -g 10 -qp 12 -x264-params aud=1:scenecut=0 -f h264 seek.264
ffmpeg -loglevel error -r 25 -i seek.264 -c copy seek.mkv
ffmpeg -loglevel error -f lavfi -i color=s=64x48:r=30:d=1 -c:v libx264 -profile:v high -x264-params aud=1 -f h264 high.264
ffmpeg -loglevel error -f lavfi -i color=s=1280x720:r=30:d=1 -c:v libx264 -profile:v baseline -x264-params aud=1 -f h264 hd.264
```
