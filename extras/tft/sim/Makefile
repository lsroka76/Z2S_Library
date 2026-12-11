# Z2S TFT host simulator: compiles the real UI sources (src/tft/tft_ui*.cpp,
# tft_power.cpp, tft_config.cpp, fonts) against LVGL on a PC, with a fake
# gateway (sim_main.cpp), and writes PNG screenshots of every view.
#
#   git clone -b v9.3.0 --depth 1 https://github.com/lvgl/lvgl.git /tmp/lvgl
#   make LVGL=/tmp/lvgl          (from extras/tft/sim)
#   ./out/z2s_tft_sim out        (writes out/*.ppm, then png.py converts)
#
# Needs g++ / gcc (C++17). python3 + Pillow only for the PNG conversion.

LVGL   ?= /tmp/lvgl
BUILD  ?= out
TFT    := ../../../examples/Z2S_Gateway/src/tft

CFLAGS_COMMON := -O1 -g -Wall -Wno-unused-function -DUSE_TFT_DISPLAY=1 -DTFT_HOST_SIM=1 \
                 -DLV_CONF_INCLUDE_SIMPLE -I$(BUILD) -I$(LVGL) -I$(LVGL)/.. -I$(TFT)
CFLAGS   := $(CFLAGS_COMMON) -std=c11
CXXFLAGS := $(CFLAGS_COMMON) -std=gnu++17 -Wextra -Wno-unused-parameter -Wno-missing-field-initializers

LV_SRC  := $(shell find $(LVGL)/src -name '*.c')
LV_OBJ  := $(patsubst $(LVGL)/%.c,$(BUILD)/lv/%.o,$(LV_SRC))
UI_SRC  := $(wildcard $(TFT)/tft_ui*.cpp) $(TFT)/tft_power.cpp $(TFT)/tft_config.cpp $(TFT)/tft_lua.cpp \
           $(wildcard $(TFT)/tft_font_*.cpp)
UI_OBJ  := $(patsubst $(TFT)/%.cpp,$(BUILD)/ui/%.o,$(UI_SRC))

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

$(BUILD)/sim_main.o: sim_main.cpp $(BUILD)/lv_conf.h $(wildcard $(TFT)/*.h)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/z2s_tft_sim: $(LV_OBJ) $(UI_OBJ) $(BUILD)/sim_main.o
	$(CXX) -o $@ $^ -lm -lpthread

clean:
	rm -rf $(BUILD)

.PHONY: all clean
