#!/bin/sh
# Hoston futó tesztek: egységtesztek + a teljes rendszer-szimuláció (valódi motor + valódi UI) mindhárom témával.
# Kell hozzá: g++, python3 + numpy + Pillow, és az LVGL 9.2.2 forrása (PlatformIO build után a .pio/libdeps alatt).
set -e
cd "$(dirname "$0")/.."
for t in test/battery_test.cpp test/hwinput_core_test.cpp shared/test_link.cpp sim/test_prefs.cpp sim/test_audio.cpp sim/test_home.cpp sim/test_ads_cfg.cpp sim/test_edgetx.cpp sim/test_joy.cpp sim/test_home_files.cpp sim/test_panel_cmd.cpp sim/test_bools.cpp sim/test_dualrate.cpp sim/test_tone.cpp sim/test_telem.cpp sim/test_logic.cpp; do
  n=$(basename "$t" .cpp)
  g++ -std=c++17 -O1 -fsanitize=address,undefined -DANYTX_HOST_SIM -Isrc -Isrc/engine -Ishared -Isim/host "$t" -o "/tmp/$n" && (cd /tmp && "./$n" $( [ "$n" = test_telem ] && echo --web "$OLDPWD/web/AnyTxCompanion.html" ) | tail -1)
done
cd sim
make -j8 ${LVGL:+LVGL=$LVGL}
mkdir -p shots
for th in 1 0 2; do ./ui_sim $th | tail -1; done
python3 raw2png.py
