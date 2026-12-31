# media_core の素材

1 kHz の正弦波を ffmpeg (libmp3lame) で作った。音は自作で、第三者の録音は無い。`F` は `ffmpeg -y -f lavfi`。

| ファイル | 作り方 | 中身 |
|---|---|---|
| cbr.mp3 | `F -i "sine=frequency=1000:sample_rate=44100:duration=1" -ac 2 -c:a libmp3lame -b:a 64k -id3v2_version 3 -write_id3v1 1 -metadata title=tone` | 固定 64 kbps、2 ch、Info、ID3v2・ID3v1 |
| vbr.mp3 | `F -i "sine=frequency=1000:sample_rate=44100:duration=1" -ac 1 -c:a libmp3lame -q:a 5 -id3v2_version 0` | 可変、1 ch、Xing (枠 40) |
| plain.mp3 | `F -i "sine=frequency=1000:sample_rate=22050:duration=1" -ac 1 -c:a libmp3lame -b:a 32k -id3v2_version 0 -write_xing 0` | MPEG-2、固定 32 kbps、1 ch、札なし |
