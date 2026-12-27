#!/usr/bin/env python3
"""Compile selected shared UI functions directly from the current firmware."""
from pathlib import Path
import sys
root = Path(__file__).resolve().parents[2]
ui = (root / 'ui.c').read_text()
fmt = (root / 'chprintf.c').read_text()
plot = (root / 'plot.c').read_text()
def part(s, a, b):
    start = s.index(a)
    return s[start:s.index(b, start)]
chunks = [part(ui, '#define H4_TILE_CACHE_MAX', '\n#endif\nstatic int8_t'),
          part(ui, 'static const uint8_t tune_scales[]', '\nstatic UI_FUNCTION'),
          part(ui, '#include "breeze_theme.h"', '\nstatic bool menu_is_grid'),
          part(ui, 'static void grid_fill(', '// Shared H4 status header:'),
          fmt[fmt.index('// Enable [flags]'):],
          part(plot, 'static float linear(', '\n//***'),
          part(plot, 'static float swr(', '\n//***')]
Path(sys.argv[1]).write_text('\n'.join(chunks))
# Band Manager state machine and adaptive tile geometry, compiled unchanged.
band = [part(ui, 'static H4_UI_CCM_ZERO h4_band_t band_sd', '// Use the original FatFs workspace'),
        part(ui, 'static bool band_auto_range(void)', '// End band editor callbacks.'),
        part(ui, 'static const menuitem_t menu_band_range[]={', '\n#endif'),
        part(ui, 'static bool band_back_apply(void) {', '\n#endif'),
        part(ui, 'static void input_band_range(', '\n#endif'),
        part((root / 'nanovna.h').read_text(), '// Optional sweep point (in UI menu)', 'extern float measured'),
        part(ui, 'static const uint16_t point_counts_set[', 'static UI_FUNCTION_ADV_CALLBACK(menu_points_acb)'),
        part(ui, 'static UI_FUNCTION_ADV_CALLBACK(profile_points_acb)', 'static const menuitem_t menu_mode_actions[]='),
        part(ui, 'static unsigned antenna_graph(void)', 'static unsigned mode_marker_index'),
        part(ui, 'static unsigned response_graph(void)', '// Keep Cable Analysis setup'),
        part(ui, 'static UI_FUNCTION_ADV_CALLBACK(cable_selector_acb)', 'static UI_FUNCTION_CALLBACK(cable_back_cb)'),
        part(ui, 'static UI_FUNCTION_ADV_CALLBACK(cable_measure_acb)', '// Cable Loss shares the existing keypads'),
        part(ui, '// Cable Loss shares the existing keypads', '// TDR display range and window are independent'),
        part(ui, 'static int get_lines_count(', 'static void ensure_selection'),
        part(ui, '#define SUB_X 7', 'static const char *sub_title'),
        part(ui, '// One font policy for all Breeze menu buttons:', 'static void sub_draw')]
Path(sys.argv[1]).with_name('band_shared.inc').write_text('\n'.join(band))

Path(sys.argv[1]).with_name('header_shared.inc').write_text(part(ui, 'static bool breeze_header_cal_visible(void) {', '// Shared service screens') + part(ui, '// Shared H4 status header:', '// End shared H4 status header.'))

# Compile the actual launcher/native transitions with a small UI hardware stub.
navigation = [part(ui, '#ifdef H4_GRID_MENU\n#include "breeze_cal_steps.h"', 'static UI_FUNCTION_ADV_CALLBACK(menu_cal_enh_acb)'),
              part(ui, 'static const menuitem_t menu_calop[] = {', '\nconst menuitem_t menu_save[]'),
              part(ui, 'static UI_FUNCTION_CALLBACK(menu_settings_open_cb)', '// UI-only limits'),
              part(ui, 'static const menuitem_t menu_profi_cal[]={', '\n#endif\n\n#ifdef H4_GRID_MENU\nstatic const menuitem_t menu_files'),
              part(ui, '#ifdef H4_GRID_MENU\nstatic const menuitem_t menu_files[]={', '\n#ifdef H4_GRID_MENU\nstatic bool band_back_apply'),
              part(ui, 'static int current_menu_get_count(void) {', '\n/*\nstatic void\nmenu_move_top'),
              part(ui, '#ifdef H4_GRID_MENU\nstatic bool launcher_available(int i) {', '\n//===='),
              part(ui, 'typedef struct {int x,y,w,h;} grid_rect_t;', 'static void menu_tile_paint('),
              part(ui, 'static int grid_hit_test(int x, int y) {', '\n// UI 0.2:'),
              part(ui, 'static void breeze_show_launcher(void) {', '\n#endif\n\n//  Menu mode processing'),
              part(ui, 'static void ui_mode_menu(void) {', 'static void ui_menu_lever'),
              part(ui, 'static void ui_mode_normal(void) {', '#define MARKER_SPEEDUP'),
              part(ui, 'static bool menu_is_grid(void) {', '// Group menus'),
              part(ui, 'static void ui_menu_lever(uint16_t status) {', '//====================================== end menu processing')]
Path(sys.argv[1]).with_name('navigation_shared.inc').write_text('\n'.join(navigation))

# Exercise actual plot-cache ownership, public access guards and redraw dispatch.
cache = [part(plot, '// Trace data cache, for faster redraw cells', '\n#if 1'),
         part(plot, '#if STORED_TRACES > 0\nstatic uint8_t enabled_store_trace', '\n//*******'),
         part(plot, 'void request_to_draw_marker(uint16_t mk_idx)', '// Calculate marker area size'),
         part(plot, 'static bool _greater(', '\n//*******'),
         part(plot, 'static void plot_into_index(void) {', '\n//*******'),
         part(plot, 'void redraw_marker(int8_t marker)', 'static void draw_frequencies(void)'),
         part(plot, 'void draw_all(void) {', '\n//*******')]
Path(sys.argv[1]).with_name('cache_shared.inc').write_text('\n'.join(cache))

# Use the actual launcher renderer for the icon and redraw test.
Path(sys.argv[1]).with_name('launcher_shared.inc').write_text(part(ui, '#include "breeze_icons.h"', 'static int grid_hit_test(int x, int y) {'))

# Use the actual firmware numeric and line token converters for S2P import.
common = (root / 'common.c').read_text()
Path(sys.argv[1]).with_name('s2p_common_shared.inc').write_text(part(common, '#define _isdigit(c)', '/*\n * Swap byte order'))
Path(sys.argv[1]).with_name('s2p_load_shared.inc').write_text(part(ui, 'static FILE_LOAD_CALLBACK(load_snp)', '//=====================================================================================================\n// Bitmap file header'))
