# Hoston futó teljes rendszer-szimulátor: LVGL + a valódi UI + a valódi AnyTx-motor (src/engine)
# a memórián belüli linken, szimulált ELRS-modullal és USB gamepaddal. Hardver nem kell.
#   make PROFILE=p4|s3 LVGL=/útvonal/lvgl     (LVGL 9.2.2 forrása; PlatformIO után: ../.pio/libdeps/jc4880p443_r3/lvgl)
#   A program: build/<profil>/ui_sim [téma]; egy üres mappából indítsd (oda ír: shots/, anytx_sim_fs/).
# Az LVGL mindkét profilhoz ugyanaz (build/lv), csak egyszer fordul le.
PROFILE ?= p4
LVGL ?= ../.pio/libdeps/jc4880p443_r3/lvgl
OUT  ?= build
APP   = $(OUT)/$(PROFILE)
CXX = g++
CC  = gcc
ifeq ($(PROFILE),s3)
BOARD = -DANYTX_BOARD_S3
else ifeq ($(PROFILE),p4)
BOARD = -DANYTX_BOARD_P4
else
$(error PROFILE must be p4 or s3)
endif
INC = -Ihost -I../src/hw/$(PROFILE) -I../src -I../shared -I$(LVGL)
DEF = -include host/host_compat.h -DLV_CONF_INCLUDE_SIMPLE -DANYTX_HOST_SIM
LVSRC = $(shell find $(LVGL)/src -name '*.c')
LVOBJ = $(patsubst $(LVGL)/%.c,$(OUT)/lv/%.o,$(LVSRC))
UISRC = $(wildcard ../src/ui/*.cpp) ../src/app/link_client.cpp
ENGSRC = ../src/engine/engine_main.cpp ../src/engine/engine.cpp ../src/engine/link.cpp ../src/engine/crsf.cpp ../src/engine/input.cpp ../src/engine/hid_parser.cpp
FONTSRC = $(wildcard ../src/ui/fonts/*.c)
OBJ = $(patsubst ../src/%.cpp,$(APP)/app/%.o,$(UISRC) $(ENGSRC)) $(patsubst ../src/%.c,$(OUT)/lv/app/%.o,$(FONTSRC)) $(APP)/sim/engine_hal_sim.o $(APP)/sim/ui_sim.o
CXXFLAGS = -MMD -MP -std=c++17 -O1 -g -Wall -Wno-unused-function -Wno-misleading-indentation $(DEF) $(BOARD) $(INC)

all: $(APP)/ui_sim
$(OUT)/lv/%.o: $(LVGL)/%.c
	@mkdir -p $(dir $@)
	@$(CC) -O2 -w $(DEF) $(INC) -c $< -o $@
$(APP)/app/%.o: ../src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(OUT)/lv/app/%.o: ../src/%.c
	@mkdir -p $(dir $@)
	@$(CC) -O1 -w $(DEF) $(INC) -c $< -o $@
$(APP)/sim/%.o: %.cpp sim_engine.h fake_wifi.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
# a tárgyfájlok listája fájlban: Windowson a parancssor hossza korlátos
$(APP)/ui_sim: $(LVOBJ) $(OBJ)
	$(file >$(APP)/objs.rsp,$^)
	@$(CXX) @$(APP)/objs.rsp -o $@ -lm
-include $(filter $(APP)/%,$(OBJ:.o=.d))
clean:
	rm -rf $(OUT)
