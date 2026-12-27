ROOT := ../..
BUILD := build
CC ?= cc
CFLAGS ?= -O2 -g
COMMON := -std=gnu11 -Wall -Wextra -Wno-unused-function -Wno-unused-const-variable -Wno-unused-variable -fno-strict-aliasing -I$(ROOT) -I$(BUILD)
.PHONY: all headless test clean
all: $(BUILD)/breeze_sim
headless: $(BUILD)/breeze_headless
$(BUILD)/shared.inc: $(ROOT)/breeze_icons.h extract.py $(ROOT)/ui.c $(ROOT)/plot.c $(ROOT)/chprintf.c $(ROOT)/common.c
	mkdir -p $(BUILD)
	python3 extract.py $(BUILD)/shared.inc
$(BUILD)/launcher_shared.inc $(BUILD)/band_shared.inc $(BUILD)/header_shared.inc $(BUILD)/navigation_shared.inc $(BUILD)/cache_shared.inc $(BUILD)/s2p_common_shared.inc $(BUILD)/s2p_load_shared.inc: $(BUILD)/shared.inc
	test -f $@ || python3 extract.py $(BUILD)/shared.inc
DEPS := $(ROOT)/breeze_cal_progress.inc $(BUILD)/s2p_common_shared.inc $(BUILD)/s2p_load_shared.inc $(ROOT)/breeze_cal_steps.h $(ROOT)/breeze_about.inc $(ROOT)/breeze_logo.h $(ROOT)/breeze_version.h $(ROOT)/breeze_lc.inc $(ROOT)/breeze_lc.h $(ROOT)/lc_meter.inc breeze_sim.c sim_rf.c sim_rf.h $(BUILD)/shared.inc $(BUILD)/launcher_shared.inc $(BUILD)/band_shared.inc $(BUILD)/header_shared.inc $(ROOT)/breeze_graph.inc $(ROOT)/antenna_tune.inc $(ROOT)/frequency_response.inc $(ROOT)/cable_analysis.inc $(ROOT)/cable_tdr_setup.inc $(ROOT)/breeze_tdr.c $(ROOT)/cable_calibration_menu.inc $(ROOT)/breeze_response.c $(ROOT)/breeze_theme.h $(ROOT)/breeze_plot_memory.h $(ROOT)/breeze_tdr.h $(ROOT)/breeze_response.h $(ROOT)/breeze_cable_adaptive.h $(ROOT)/bands.c $(ROOT)/bands.h $(ROOT)/modes.c $(ROOT)/modes.h $(ROOT)/fonts/h4_smooth_generated.h $(ROOT)/fonts/swr_bold.h $(ROOT)/icons_marker.c
$(BUILD)/breeze_sim: $(DEPS)
	$(CC) $(CFLAGS) $(COMMON) $$(pkg-config --cflags sdl2) breeze_sim.c sim_rf.c $(ROOT)/bands.c $(ROOT)/modes.c $(ROOT)/breeze_response.c $(ROOT)/breeze_tdr.c -o $@ $$(pkg-config --libs sdl2) -lm
$(BUILD)/breeze_headless: $(DEPS)
	$(CC) $(CFLAGS) $(COMMON) -DHEADLESS breeze_sim.c sim_rf.c $(ROOT)/bands.c $(ROOT)/modes.c $(ROOT)/breeze_response.c $(ROOT)/breeze_tdr.c -o $@ -lm
$(BUILD)/test_rf: test_rf.c sim_rf.c sim_rf.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(COMMON) test_rf.c sim_rf.c -o $@ -lm
$(BUILD)/test_navigation: test_navigation.c $(BUILD)/navigation_shared.inc
	$(CC) $(CFLAGS) $(COMMON) test_navigation.c -o $@
$(BUILD)/test_cache: test_cache.c $(BUILD)/cache_shared.inc $(ROOT)/breeze_plot_memory.h $(ROOT)/breeze_tdr.h
	$(CC) $(CFLAGS) $(COMMON) test_cache.c -o $@
$(BUILD)/test_profiles: $(ROOT)/tests/test_mode_store.c $(ROOT)/mode_store.c $(ROOT)/mode_store.h $(ROOT)/modes.c $(ROOT)/modes.h $(ROOT)/bands.c $(ROOT)/bands.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(COMMON) $(ROOT)/tests/test_mode_store.c $(ROOT)/mode_store.c $(ROOT)/modes.c $(ROOT)/bands.c -o $@
$(BUILD)/test_bands: $(ROOT)/tests/test_bands.c $(ROOT)/bands.c $(ROOT)/bands.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(COMMON) $(ROOT)/tests/test_bands.c $(ROOT)/bands.c -o $@
$(BUILD)/test_response: test_response.c $(ROOT)/breeze_response.c $(ROOT)/breeze_response.h $(ROOT)/breeze_cable_adaptive.h $(ROOT)/breeze_plot_memory.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(COMMON) -DSWEEP_POINTS_MAX=401 -ffast-math test_response.c $(ROOT)/breeze_response.c -o $@ -lm
$(BUILD)/test_bot: $(ROOT)/tests/test_breeze_bot.c $(ROOT)/breeze_bot.c $(ROOT)/breeze_bot.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(COMMON) $(ROOT)/tests/test_breeze_bot.c $(ROOT)/breeze_bot.c -o $@
$(BUILD)/test_lc: test_lc.c $(ROOT)/breeze_lc.h $(ROOT)/breeze_lc.inc $(ROOT)/breeze_cable_adaptive.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(COMMON) -ffast-math test_lc.c -o $@ -lm
test: $(BUILD)/test_lc $(BUILD)/test_bot $(BUILD)/test_response $(BUILD)/test_bands headless $(BUILD)/test_rf $(BUILD)/test_navigation $(BUILD)/test_cache $(BUILD)/test_profiles
	$(BUILD)/test_lc
	$(BUILD)/breeze_headless --selftest
	$(BUILD)/test_rf
	$(BUILD)/test_response
	$(BUILD)/test_navigation
	$(BUILD)/test_cache
	$(BUILD)/test_profiles
	$(BUILD)/test_bands $(if $(wildcard $(ROOT)/doc/bands.ini),$(ROOT)/doc/bands.ini,$(ROOT)/tests/fixtures/bands-v1.ini)
	@if test -f $(ROOT)/tests/test_band_storage_host.py; then python3 $(ROOT)/tests/test_band_storage_host.py; else echo "SKIP: test_band_storage_host.py absent from source archive"; fi
	python3 $(ROOT)/tests/test_band_controls_host.py
	python3 $(ROOT)/tests/test_band_layout_host.py
	python3 $(ROOT)/tests/test_keypad_host.py
	python3 $(ROOT)/tests/test_sub_labels_host.py
	python3 $(ROOT)/tests/test_modes_host.py
	python3 $(ROOT)/tests/test_theme_defaults.py
	python3 $(ROOT)/tests/test_theme_io_host.py
	python3 $(ROOT)/tests/test_theme_menu_host.py
	python3 $(ROOT)/tests/test_theme_render_host.py
	python3 $(ROOT)/tests/test_cal_flash_host.py
	python3 $(ROOT)/tests/test_cal_save_host.py
	python3 $(ROOT)/tests/test_cal_picker_host.py
	python3 $(ROOT)/tests/test_cable_adaptive_sd_host.py
	python3 $(ROOT)/tests/test_cable_calibration_sd_host.py
	python3 $(ROOT)/tests/test_breeze_csd_host.py
	python3 $(ROOT)/tests/test_breeze_usb_host.py
	$(BUILD)/test_bot
clean:
	rm -rf $(BUILD)
