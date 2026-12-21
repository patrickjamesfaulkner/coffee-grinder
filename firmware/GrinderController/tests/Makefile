# Desktop touch tests for the grinder UI (macOS or Linux; needs a C/C++ compiler and zlib).
# Runs the real ui/motor/settings code against LVGL with simulated touches and time.
#
#   make -C tests            scripted tests + a short random "monkey" run
#   make -C tests monkey     long monkey run (40 seeds x 2000 actions)
#   make -C tests one T=name run one test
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
LV_OBJS  := $(patsubst $(LVGL_DIR)/src/%.c,$(BUILD)/lvgl/%.o,$(LV_SRCS))
APP      := $(SKETCH)/ui.cpp $(SKETCH)/settings.cpp $(SKETCH)/motor.cpp
CFLAGS   := -O1 -w -DLV_CONF_INCLUDE_SIMPLE -I$(CONF) -I$(LVGL_DIR) -I$(LVGL_DIR)/src
CXXFLAGS := -std=c++17 -O1 -g -Wall -Wno-missing-field-initializers -DLV_CONF_INCLUDE_SIMPLE \
            -Istubs -I$(CONF) -I$(LVGL_DIR) -I$(SKETCH) -fsanitize=address,undefined -fno-omit-frame-pointer
RUN      := ASAN_OPTIONS=detect_leaks=0 ./$(BUILD)/simtest

test: $(BUILD)/simtest
	MONKEY_SEEDS=5 MONKEY_ACTIONS=1000 $(RUN)

monkey: $(BUILD)/simtest
	MONKEY_SEEDS=40 MONKEY_ACTIONS=2000 $(RUN)

one: $(BUILD)/simtest
	MONKEY_SEEDS=0 $(RUN) $(T)

$(CONF)/lv_conf.h: $(SKETCH)/extras/lv_conf.h
	@mkdir -p $(CONF)
	cp $< $@

$(BUILD)/lvgl/%.o: $(LVGL_DIR)/src/%.c $(CONF)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/liblvgl.a: $(LV_OBJS)
	ar rcs $@ $^

$(BUILD)/simtest: simtest.cpp $(APP) $(wildcard $(SKETCH)/*.h) $(BUILD)/liblvgl.a
	$(CXX) $(CXXFLAGS) simtest.cpp $(APP) $(BUILD)/liblvgl.a -lz -o $@

clean:
	rm -rf $(BUILD)

.PHONY: test monkey one clean
