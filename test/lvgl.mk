# Compiles LVGL for the PC with the firmware's settings.
SRC := $(shell find $(LVGL_DIR)/src -name '*.c')
OBJ := $(SRC:$(LVGL_DIR)/%.c=$(B)/%.o)

$(B)/liblvgl.a: $(OBJ)
	rm -f $@
	ar rcs $@ $(OBJ)

$(B)/%.o: $(LVGL_DIR)/%.c src/kim_lv_conf.h
	mkdir -p $(@D)
	gcc -O1 -w -Isrc -I$(LVGL_DIR) '-DLV_CONF_PATH=<kim_lv_conf.h>' -c $< -o $@
