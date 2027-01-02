# Z2S TFT host simulator: compiles the real UI sources (src/tft/tft_ui*.cpp,
# tft_power.cpp, tft_config.cpp, fonts) against LVGL on a PC, with a fake
# gateway (sim_main.cpp), and writes PNG screenshots of every view.
#
#   git clone -b v9.3.0 --depth 1 https://github.com/lvgl/lvgl.git /tmp/lvgl
#   make LVGL=/tmp/lvgl          (from extras/tft/sim)
#   ./out/z2s_tft_sim out        (writes out/*.ppm, then png.py converts)
#   ./out/z2s_tft_sim out ota    (online update states; "noota": a board without it)
#   ./out/z2s_tft_sim out config (config mode button and screen, with checks)
#   ./out/z2s_tft_sim out setup (Wi-Fi and Supla data entered on the display, with checks)
#   ./out/z2s_tft_sim out anim   (small animations, with checks)
#   ./out/z2s_tft_sim out bright (dimming hours, z2s.tft_brightness(), with checks)
#   ./out/z2s_tft_sim out image (uploaded pictures: screensaver, image blocks, with checks)
#   ./out/z2s_tft_sim out grid   (tables and calendars, with checks)
#   ./out/z2s_tft_sim out surface (page gap, tables of 24 x 18 cells as one surface, with checks)
#   ./out/z2s_tft_sim out canvas (canvas blocks, with checks; SIM_SMALL_PSRAM=1 too)
#   ./out/z2s_tft_sim out look  (grid of 12, colours, fonts, touch, z2s.after, with checks)
#   ./out/z2s_tft_sim out remote (tiles and the list with channels of another gateway, with checks)
#   ./out/z2s_tft_sim out scripts (the script library on the Lua page and the settings of a script, with checks)
#   ./out/z2s_tft_sim out panel (ready-made panels, with checks)
#   ./out/z2s_tft_sim out color  (colour of a light: panel and Lua blocks, with checks)
#   ./out/z2s_tft_sim out blinds (roller shutters: panel and Lua blocks, tap to confirm, with checks)
#   ./out/z2s_tft_sim out scenes (scenes: panel page, tile, runner, with checks)
#   ./out/z2s_tft_sim out controls (knob, slider, gauge, button of a Lua page, with checks)
#   ./out/z2s_tft_sim out lua    (pages filled by Lua scripts, see lua/ and ../lua/)
#
# Needs g++ / gcc (C++17) and zlib (zlib1g-dev). python3 + Pillow only for the PNG conversion.

LVGL   ?= /tmp/lvgl
# unpacks pictures: zlib behind the two functions of the S3's ROM (miniz/miniz.h)
MINIZ_INC ?= -Iminiz
BUILD  ?= out
# saved settings of a script are JSON (header only library)
ARDUINOJSON ?= $(HOME)/Arduino/libraries/ArduinoJson/src
ROOT   := ../../..
GW     := $(ROOT)/examples/Z2S_Gateway
TFT    := $(GW)/src/tft
LUA    := $(ROOT)/extras/lua55

CFLAGS_COMMON := -O1 -g -Wall -Wno-unused-function -DUSE_TFT_DISPLAY=1 -DTFT_HOST_SIM=1 \
                 -DLV_CONF_INCLUDE_SIMPLE -I$(BUILD) -I$(LVGL) -I$(LVGL)/.. -I$(TFT) $(MINIZ_INC)
CFLAGS   := $(CFLAGS_COMMON) -std=c11
CXXFLAGS := $(CFLAGS_COMMON) -std=gnu++17 -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
            -I$(GW) -I$(ROOT)/src -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=0 \
            -isystem $(ARDUINOJSON)

LV_SRC  := $(shell find $(LVGL)/src -name '*.c')
LV_OBJ  := $(patsubst $(LVGL)/%.c,$(BUILD)/lv/%.o,$(LV_SRC))
UI_SRC  := $(wildcard $(TFT)/tft_ui*.cpp) $(TFT)/tft_power.cpp $(TFT)/tft_config.cpp $(TFT)/tft_lua.cpp \
           $(TFT)/tft_pages.cpp $(TFT)/tft_images.cpp $(TFT)/tft_remote.cpp $(TFT)/tft_icons.cpp $(TFT)/tft_scenes.cpp $(wildcard $(TFT)/tft_font_*.cpp)
UI_OBJ  := $(patsubst $(TFT)/%.cpp,$(BUILD)/ui/%.o,$(UI_SRC))
# Lua 5.5 as in the firmware (32-bit numbers), the real z2s.tft_page() code
LUA_OBJ := $(patsubst %,$(BUILD)/lua/%.o,lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject \
           lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib lbaselib lstrlib ltablib lmathlib)
SIM_OBJ := $(BUILD)/sim_main.o $(BUILD)/sim_lua.o $(BUILD)/z2s_lua_tft.o $(BUILD)/z2s_lua_timers.o \
           $(BUILD)/z2s_lua_fields.o $(BUILD)/z2s_lua_fields_json.o

all: $(BUILD)/z2s_tft_sim

$(BUILD)/lv_conf.h: ../lv_conf.h
	@mkdir -p $(BUILD)
	sed -e 's|"esp_heap_caps.h"|<stdlib.h>|' \
	    -e 's|heap_caps_malloc(size, MALLOC_CAP_SPIRAM \| MALLOC_CAP_8BIT)|malloc(size)|' $< > $@

$(BUILD)/lv/%.o: $(LVGL)/%.c $(BUILD)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -w -c $< -o $@

$(BUILD)/ui/%.o: $(TFT)/%.cpp $(BUILD)/lv_conf.h $(wildcard $(TFT)/*.h)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/lua/%.o: $(LUA)/%.c
	@mkdir -p $(dir $@)
	@$(CC) -O1 -g -w -c $< -o $@

$(BUILD)/z2s_lua_%.o: $(GW)/z2s_lua_%.cpp $(BUILD)/lv_conf.h $(wildcard $(TFT)/*.h)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/sim_%.o: sim_%.cpp sim_lua.h $(BUILD)/lv_conf.h $(wildcard $(TFT)/*.h)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/z2s_tft_sim: $(LV_OBJ) $(UI_OBJ) $(LUA_OBJ) $(SIM_OBJ)
	$(CXX) -o $@ $^ -lm -lpthread -lz

clean:
	rm -rf $(BUILD)

.PHONY: all clean
