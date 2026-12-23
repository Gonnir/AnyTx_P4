#!/bin/bash
# Tests running on the host, in parallel: unit tests (ASan + UBSan) and the full system simulation (real engine +
# real UI) per board profile, with all three themes.
#   sim/run_tests.sh [all|unit|sim] [p4 s3 ...]      (default: all, both profiles)
# Needs: g++ (llvm-mingw on Windows), make, python3 + numpy + Pillow, and the LVGL 9.2.2 source (LVGL=..., or
# under .pio/libdeps after a PlatformIO build). Web tests: node test/web/*.js.
# Results: sim/run/<test>.log and sim/run/<profile>_t<theme>/{log.txt,shots/}.  Exit code: 0 = all green.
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
  # UBSan only reports by default: a "runtime error" line is a failure too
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

# A card written by board a is moved to board b, edited there, then moved back (sim/xchg.h)
xchg() {
  local a=$1 b=$2 w=$run/xchg_$1_$2 r=0 prev= board mode; rm -rf "${w:?}"
  for step in "$a xsave" "$b xload" "$a xcheck"; do        # every step has its own folder, the card is copied on
    read -r board mode <<< "$step"; mkdir -p "$w/$mode"
    [ -z "$prev" ] || cp -r "$w/$prev/anytx_sim_fs" "$w/$prev/xchg.bin" "$w/$mode/" || r=1
    (cd "$w/$mode" && timeout 300 "$root/sim/build/$board/ui_sim" "$mode") > "$w/$mode.txt" 2>&1 || r=1
    "$PY" sim/raw2png.py "$w/$mode/shots" > /dev/null || r=1
    prev=$mode
  done
  if [ $r -ne 0 ]; then echo "FAIL model exchange $a -> $b -> $a"; grep -m12 -E 'FAIL|DIFFERENT|NEW' "$w"/*.txt; echo "xchg_${a}_$b" >> "$fails"
  else echo "ok   model exchange $a -> $b -> $a: $(tail -qn1 "$w/xsave.txt" "$w/xload.txt" "$w/xcheck.txt" | tr '\n' ' ')"; fi
}

if [ "$what" != sim ]; then
  for t in test/*_test.cpp shared/test_*.cpp sim/test_*.cpp; do
    [ "$t" = sim/test_mp3.cpp ] && continue            # needs ffmpeg: sim/run_test_mp3.sh
    slot; unit "$t" &
  done; wait
fi
if [ "$what" != unit ]; then
  for p in $profiles; do
    "$MAKE" -s -C sim -j"$jobs_max" PROFILE="$p" ${LVGL:+LVGL="$LVGL"} > "$run/build_$p.log" 2>&1 \
      || { echo "BUILD FAIL ui_sim $p"; grep -m10 error "$run/build_$p.log"; echo "build_$p" >> "$fails"; }
  done
  for p in $profiles; do ls sim/build/$p/ui_sim* >/dev/null 2>&1 && for th in 1 0 2; do slot; sim_theme "$p" "$th" & done; done
  case " $profiles " in *" p4 "*) case " $profiles " in *" s3 "*) slot; xchg p4 s3 & slot; xchg s3 p4 & ;; esac ;; esac; wait
fi
if [ -s "$fails" ]; then echo "FAILED: $(tr '\n' ' ' < "$fails")"; exit 1; fi
echo "ALL GREEN"
