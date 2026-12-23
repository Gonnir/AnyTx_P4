#pragma once
// The files on the SD card are plain memory images of these structures, and a card can be moved between the boards. The compilers of the
// boards (P4: RISC-V, S3: Xtensa) and of the simulator therefore have to lay them out in the same way: checked here in every build.
// If this fails after APPENDING a field (see storage.h), update the size. A changed offset means older files would be read wrongly.
#include <stddef.h>
#include "config.h"
#include "../app/home_layout.h"

static_assert(sizeof(RadioFile) == 484 && offsetof(RadioFile, rd) == 26, "radio.bin");
static_assert(sizeof(RadioData) == 458 && offsetof(RadioData, cal) == 328 && offsetof(RadioData, panel_io_on) == 456, "radio.bin: data");
static_assert(sizeof(ModelFile) == 3692 && offsetof(ModelFile, md) == 20, "model file");
static_assert(sizeof(ModelData) == 3672 && offsetof(ModelData, gv) == 3017 && offsetof(ModelData, sf) == 3144 && offsetof(ModelData, timers) == 3360 &&
              offsetof(ModelData, trim_sound_off) == 3380 && offsetof(ModelData, talarm) == 3384 && offsetof(ModelData, ls) == 3416, "model file: data");
static_assert(sizeof(AppConfig) == 4396, "settings.bin");
static_assert(sizeof(HomeLayout) == 1270 && offsetof(HomeLayout, virt_toggle) == 148 && offsetof(HomeLayout, img_name) == 406 &&
              offsetof(HomeLayout, tsens) == 790 && offsetof(HomeLayout, wcfg) == 886, "home layout");
