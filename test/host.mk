# Compiles the tests, and LVGL with the firmware's settings, for the PC.
B := build/host
SRC := $(wildcard src/*.cpp)
OBJ := $(SRC:src/%.cpp=$(B)/%.o)
LV_SRC := $(shell find $(LVGL_DIR)/src -name '*.c')
LV_OBJ := $(LV_SRC:$(LVGL_DIR)/%.c=$(B)/lvgl/%.o)
LV := -Isrc -I$(LVGL_DIR) '-DLV_CONF_PATH=<kim_lv_conf.h>'
CXXFLAGS := -std=c++14 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover

all: $(B)/test_kim1 $(B)/test_sdk85 $(B)/test_sdk86 $(B)/test_mpf1 $(B)/test_tec1 $(B)/test_acorn1 $(B)/test_armtrainer $(B)/test_disasmz80 $(B)/test_disasmthumb $(B)/test_cortexm3 $(B)/test_disasm8085 $(B)/test_disasm8086 $(B)/test_z80 $(B)/test_ui

# Optimized and without the sanitizers: it runs billions of instructions.
$(B)/test_z80: test/test_z80.cpp src/z80.cpp src/z80.h
	@mkdir -p $(@D)
	g++ -std=c++14 -O3 -Wall -Wextra test/test_z80.cpp src/z80.cpp -o $@

$(B)/test_cortexm3: test/test_cortexm3.cpp src/cortexm3.cpp src/cortexm3.h test/check.h
	@mkdir -p $(@D)
	g++ -std=c++14 -O2 -Wall -Wextra test/test_cortexm3.cpp src/cortexm3.cpp -o $@

$(B)/test_%: $(B)/tests/test_%.o $(B)/libretro.a $(B)/lvgl/liblvgl.a
	g++ $(CXXFLAGS) $^ -o $@

$(B)/libretro.a: $(OBJ)
	rm -f $@
	ar rcs $@ $^

$(B)/%.o: src/%.cpp
	@mkdir -p $(@D)
	g++ $(CXXFLAGS) $(LV) -MMD -MP -c $< -o $@

$(B)/tests/%.o: test/%.cpp
	@mkdir -p $(@D)
	g++ $(CXXFLAGS) $(LV) -MMD -MP -c $< -o $@

$(B)/lvgl/liblvgl.a: $(LV_OBJ)
	rm -f $@
	ar rcs $@ $^

$(B)/lvgl/%.o: $(LVGL_DIR)/%.c src/kim_lv_conf.h
	@mkdir -p $(@D)
	gcc -O1 -w $(LV) -c $< -o $@

.SECONDARY:
-include $(wildcard $(B)/*.d $(B)/tests/*.d)
