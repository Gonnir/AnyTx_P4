# Hoston futó teljes rendszer-szimulátor: LVGL + a valódi UI + a valódi AnyTx-motor (src/engine)
# a memórián belüli linken, szimulált ELRS-modullal és USB gamepaddal. Hardver nem kell.
#   make LVGL=/útvonal/lvgl     (LVGL 9.2.2 forrása; PlatformIO után: ../.pio/libdeps/jc4880p443/lvgl)
#   ./ui_sim [téma]  &&  python3 raw2png.py
LVGL ?= ../.pio/libdeps/jc4880p443/lvgl
OUT  ?= /tmp/anytx_sim_build
CXX = g++
CC  = gcc
INC = -Ihost -I../src -I../shared -I$(LVGL)
DEF = -DLV_CONF_INCLUDE_SIMPLE -DANYTX_HOST_SIM
LVSRC = $(shell find $(LVGL)/src -name '*.c')
LVOBJ = $(patsubst $(LVGL)/%.c,$(OUT)/lv/%.o,$(LVSRC))
UISRC = $(wildcard ../src/ui/*.cpp) ../src/app/link_client.cpp
ENGSRC = ../src/engine/engine_main.cpp ../src/engine/engine.cpp ../src/engine/link.cpp ../src/engine/crsf.cpp ../src/engine/input.cpp ../src/engine/hid_parser.cpp
FONTSRC = $(wildcard ../src/ui/fonts/*.c)
OBJ = $(patsubst ../src/%.cpp,$(OUT)/app/%.o,$(UISRC) $(ENGSRC)) $(patsubst ../src/%.c,$(OUT)/app/%.o,$(FONTSRC)) $(OUT)/sim/engine_hal_sim.o $(OUT)/sim/ui_sim.o
CXXFLAGS = -MMD -MP -std=c++17 -O1 -g -Wall -Wno-unused-function -Wno-misleading-indentation $(DEF) $(INC)

all: ui_sim
$(OUT)/lv/%.o: $(LVGL)/%.c
	@mkdir -p $(dir $@)
	$(CC) -O1 -w $(DEF) $(INC) -c $< -o $@
$(OUT)/app/%.o: ../src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(OUT)/app/%.o: ../src/%.c
	@mkdir -p $(dir $@)
	$(CC) -O1 -w $(DEF) $(INC) -c $< -o $@
$(OUT)/sim/%.o: %.cpp sim_engine.h fake_wifi.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
ui_sim: $(LVOBJ) $(OBJ)
	$(CXX) $^ -o $@ -lm
-include $(OBJ:.o=.d)
clean:
	rm -rf $(OUT) ui_sim
