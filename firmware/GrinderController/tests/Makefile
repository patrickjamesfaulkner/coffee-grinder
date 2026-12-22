# Desktop touch tests for the grinder UI (macOS or Linux; needs a C/C++ compiler).
# Runs the real ui/motor/settings code against LVGL with simulated touches and time,
# once per display board: the ESP32-2424S012C (240 px) and the Waveshare AMOLED (466 px).
#
#   make -C tests            scripted tests + a short random "monkey" run, both boards
#   make -C tests monkey     long monkey run (40 seeds x 2000 actions), both boards
#   make -C tests one T=name run one test on both boards
#
# LVGL_DIR must point at the lvgl 9.2.2 library (installed by the Arduino Library Manager).

LVGL_DIR ?= $(HOME)/Documents/Arduino/libraries/lvgl
SKETCH   := ..
BUILD    := build
CONF     := $(BUILD)/conf
ifeq ($(wildcard $(LVGL_DIR)/lvgl.h),)
  ifneq ($(MAKECMDGOALS),clean)
    $(error lvgl not found at $(LVGL_DIR): install lvgl 9.2.2 with the Library Manager, or pass LVGL_DIR=/path/to/lvgl)
  endif
endif
LV_SRCS  := $(shell find $(LVGL_DIR)/src -name '*.c' 2>/dev/null)
APP      := $(SKETCH)/ui.cpp $(SKETCH)/settings.cpp $(SKETCH)/motor.cpp
HEADERS  := $(wildcard $(SKETCH)/*.h)

# Per-board defines. The AMOLED board has PSRAM, so LVGL uses malloc there (as on the device).
DEF_2424   := -DBOARD_2424S012
DEF_amoled := -DBOARD_AMOLED_175 -DBOARD_HAS_PSRAM

CFLAGS   := -O1 -w -DLV_CONF_INCLUDE_SIMPLE -I$(CONF) -I$(LVGL_DIR) -I$(LVGL_DIR)/src
CXXFLAGS := -std=c++17 -O1 -g -Wall -Wno-missing-field-initializers -DLV_CONF_INCLUDE_SIMPLE \
            -Istubs -I$(CONF) -I$(LVGL_DIR) -I$(SKETCH) -fsanitize=address,undefined -fno-omit-frame-pointer
RUN       = ASAN_OPTIONS=detect_leaks=0 ./$(BUILD)/simtest_$(1)

test: $(BUILD)/simtest_2424 $(BUILD)/simtest_amoled
	MONKEY_SEEDS=5 MONKEY_ACTIONS=1000 $(call RUN,2424)
	MONKEY_SEEDS=5 MONKEY_ACTIONS=1000 $(call RUN,amoled)

monkey: $(BUILD)/simtest_2424 $(BUILD)/simtest_amoled
	MONKEY_SEEDS=40 MONKEY_ACTIONS=2000 $(call RUN,2424)
	MONKEY_SEEDS=40 MONKEY_ACTIONS=2000 $(call RUN,amoled)

one: $(BUILD)/simtest_2424 $(BUILD)/simtest_amoled
	MONKEY_SEEDS=0 $(call RUN,2424) $(T)
	MONKEY_SEEDS=0 $(call RUN,amoled) $(T)

$(CONF)/lv_conf.h: $(SKETCH)/extras/lv_conf.h
	@mkdir -p $(CONF)
	cp $< $@

# LVGL, built once per board (the memory settings differ)
define BOARD_RULES
$(BUILD)/$(1)/lvgl/%.o: $(LVGL_DIR)/src/%.c $(CONF)/lv_conf.h
	@mkdir -p $$(dir $$@)
	@$$(CC) $$(CFLAGS) $$(DEF_$(1)) -c $$< -o $$@

$(BUILD)/$(1)/liblvgl.a: $$(patsubst $$(LVGL_DIR)/src/%.c,$(BUILD)/$(1)/lvgl/%.o,$$(LV_SRCS))
	ar rcs $$@ $$^
endef
$(eval $(call BOARD_RULES,2424))
$(eval $(call BOARD_RULES,amoled))

$(BUILD)/amoled/font.o: $(SKETCH)/font_montserrat.c $(SKETCH)/config.h
	@mkdir -p $(dir $@)
	$(CC) -O1 -w $(DEF_amoled) -I$(SKETCH) -c $< -o $@

$(BUILD)/simtest_2424: simtest.cpp $(APP) $(HEADERS) $(BUILD)/2424/liblvgl.a
	$(CXX) $(CXXFLAGS) $(DEF_2424) simtest.cpp $(APP) $(BUILD)/2424/liblvgl.a -o $@

$(BUILD)/simtest_amoled: simtest.cpp $(APP) $(HEADERS) $(BUILD)/amoled/liblvgl.a $(BUILD)/amoled/font.o
	$(CXX) $(CXXFLAGS) $(DEF_amoled) simtest.cpp $(APP) $(BUILD)/amoled/font.o $(BUILD)/amoled/liblvgl.a -o $@

clean:
	rm -rf $(BUILD)

.PHONY: test monkey one clean
