#!/bin/bash
# Hoston futó tesztek, párhuzamosan: egységtesztek (ASan + UBSan) és a teljes rendszer-szimuláció (valódi motor +
# valódi UI) lapprofilonként, mindhárom témával.
#   sim/run_tests.sh [all|unit|sim] [p4 s3 ...]      (alap: all, mindkét profil)
# Kell hozzá: g++ (Windowson llvm-mingw), make, python3 + numpy + Pillow, és az LVGL 9.2.2 forrása (LVGL=..., vagy
# PlatformIO build után a .pio/libdeps alatt). A webes tesztek: node test/web/*.js.
# Az eredmények: sim/run/<teszt>.log és sim/run/<profil>_t<téma>/{log.txt,shots/}.  Kilépési kód: 0 = minden zöld.
cd "$(dirname "$0")/.." || exit 2
what=${1:-all}; shift 2>/dev/null
profiles=${*:-p4 s3}
root=$PWD; run=$root/sim/run; mkdir -p "$run"
jobs_max=${JOBS:-$(( $(nproc 2>/dev/null || echo 4) * 3 / 4 ))}; [ "$jobs_max" -ge 1 ] || jobs_max=1
MAKE=${MAKE:-$(command -v make || command -v mingw32-make)}
PY=${PYTHON:-python3}
fails=$run/failed.txt; : > "$fails"
slot() { while [ "$(jobs -rp | wc -l)" -ge "$jobs_max" ]; do sleep 0.05; done; }

unit() {
  local t=$1 n; n=$(basename "$t" .cpp); local log=$run/$n.log
  if ! g++ -std=c++17 -O1 -fsanitize=address,undefined -include sim/host/host_compat.h -DANYTX_HOST_SIM \
       -Isrc -Isrc/hw/p4 -Isrc/engine -Ishared -Isim/host "$t" -o "$run/$n.exe" > "$log" 2>&1; then
    echo "BUILD FAIL $n"; grep -m3 error "$log"; echo "$n" >> "$fails"; return; fi
  local a=(); [ "$n" = test_telem ] && a=(--web "$root/web/AnyTxCompanion.html")
  (cd "$run" && timeout 120 "./$n.exe" "${a[@]}") > "$log" 2>&1; local r=$?
  # az UBSan alapból csak jelez: a "runtime error" sor is hiba
  if [ $r -ne 0 ] || grep -q 'runtime error' "$log"; then echo "FAIL $n (exit $r)"; grep -m5 -E 'FAIL|ERROR|runtime error' "$log"; echo "$n" >> "$fails"
  else echo "ok   $n: $(tail -1 "$log")"; fi
}
sim_theme() {
  local p=$1 th=$2 d=$run/$1_t$2; rm -rf "$d"; mkdir -p "$d"
  (cd "$d" && timeout 600 "$root/sim/build/$p/ui_sim" "$th") > "$d/log.txt" 2>&1; local r=$?
  if [ $r -ne 0 ]; then echo "FAIL ui_sim $p theme $th (exit $r): $(tail -1 "$d/log.txt")"; echo "ui_sim_${p}_$th" >> "$fails"
  else echo "ok   ui_sim $p theme $th: $(tail -1 "$d/log.txt")"; fi
  "$PY" sim/raw2png.py "$d/shots" > /dev/null || { echo "FAIL raw2png $p $th"; echo raw2png >> "$fails"; }
}

if [ "$what" != sim ]; then
  for t in test/*_test.cpp shared/test_*.cpp sim/test_*.cpp; do
    [ "$t" = sim/test_mp3.cpp ] && continue            # ffmpeg kell hozzá: sim/run_test_mp3.sh
    slot; unit "$t" &
  done; wait
fi
if [ "$what" != unit ]; then
  for p in $profiles; do
    "$MAKE" -s -C sim -j"$jobs_max" PROFILE="$p" ${LVGL:+LVGL="$LVGL"} > "$run/build_$p.log" 2>&1 \
      || { echo "BUILD FAIL ui_sim $p"; grep -m10 error "$run/build_$p.log"; echo "build_$p" >> "$fails"; }
  done
  for p in $profiles; do ls sim/build/$p/ui_sim* >/dev/null 2>&1 && for th in 1 0 2; do slot; sim_theme "$p" "$th" & done; done; wait
fi
if [ -s "$fails" ]; then echo "FAILED: $(tr '\n' ' ' < "$fails")"; exit 1; fi
echo "ALL GREEN"
