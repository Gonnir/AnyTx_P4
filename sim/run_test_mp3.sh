#!/bin/sh
# MP3-lejátszó teszt: ffmpeg-gel (libmp3lame) generál tesztfájlokat, majd ASan/UBSan alatt futtatja a dekódert.
# Használat: sim/run_test_mp3.sh   (ffmpeg kell hozzá)
set -e
D=$(mktemp -d); cd "$(dirname "$0")"; SRC=$(pwd)
gen() { ffmpeg -hide_banner -loglevel error -y -f lavfi -i "sine=frequency=$1:sample_rate=$2:duration=1" -ac $3 -ar $2 -b:a $4 -c:a libmp3lame "$D/$5"; }
gen 440 44100 2 128k a_44k_st.mp3;  gen 1000 22050 1 64k b_22k_mono.mp3; gen 500 48000 2 192k c_48k_st.mp3
gen 800 32000 1 96k d_32k_mono.mp3; gen 300 16000 1 32k e_16k_mono_mpeg2.mp3; gen 440 11025 1 16k f_11k_mpeg25.mp3
ffmpeg -hide_banner -loglevel error -y -f lavfi -i "sine=frequency=440:sample_rate=44100:duration=1" -ac 2 -c:a libmp3lame -q:a 4 -id3v2_version 3 -metadata title="Hello tag with a longer title to make the ID3 bigger" "$D/g_vbr_id3.mp3"
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$D/t" "$SRC/test_mp3.cpp"
cd "$D" && ./t
