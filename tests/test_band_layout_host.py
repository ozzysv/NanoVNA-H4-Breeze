"""Host checks for Band range geometry, labels and menu redraw routing.
Run: python3 tests/test_band_layout_host.py. Does not emulate LCD hardware.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
s = (root / 'ui.c').read_text()
def part(a, b):
    start = s.index(a)
    return s[start:s.index(b, start)]
head = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "bands.h"
#define H4_GRID_MENU 1
#define H4_UI_CCM_ZERO
#define H4_UI_CCM_INIT
#define LCD_WIDTH 480
#define LCD_HEIGHT 320
#define FREQUENCY_MIN 600u
#define FREQUENCY_MAX 2000000000u
#define GRID_BG 1
#define GRID_HEADER 2
#define BREEZE_HEADER_BG GRID_HEADER
#define BREEZE_HEADER_RULE GRID_HEADER
#define GRID_TEXT 3
#define GRID_SECONDARY 4
#define GRID_EXIT 5
#include <stdarg.h>
#define ARM_MATH_CM4 1
#define CHPRINTF_USE_FLOAT 0
#define S_MICRO "\x1d"
#define S_Hz "Hz"
#define _base_sequential_stream_methods void *write; void *read; int (*put)(void *,uint8_t); void *get;
typedef int msg_t;
#define MSG_OK 0
struct mock_vmt { _base_sequential_stream_methods };
typedef struct { const struct mock_vmt *vmt; } BaseSequentialStream;
#define streamPut(s,c) ((s)->vmt->put((s),(c)))
typedef int menuitem_t;
static const menuitem_t menu_band_range[]={1}, ordinary[]={2}, launcher[]={3}, advanced[]={5}, menu_swr[]={6},menu_response[]={7};
static const menuitem_t menu_reset_settings[]={7},menu_reset_cal[]={8},menu_reset_adv[]={11},menu_reset_profiles[]={9},menu_reset_factory[]={10};
static menuitem_t band_picker[]={4};
static const menuitem_t menu_grid_sweep[]={13},menu_sweep_points[]={14,18},menu_bandwidth[]={15},menu_power[]={16},menu_cal[]={17},menu_load_calibration[]={19},menu_save[]={20};
static const menuitem_t menu_mode_actions[1],menu_mode_cable_actions[1],menu_mode_tdr_actions[1],menu_mode_cable[1],menu_cable_range[1],menu_mode_loss_actions[1],menu_loss_length[1];
static const menuitem_t menu_theme[]={11}, menu_config[]={12};
static const menuitem_t *menu_stack[1]={menu_band_range};
static int menu_current_level;
static unsigned count=8;
static h4_range_t band_draft={6940000,14455000};
static uint32_t band_mask;
static unsigned band_count;
static const h4_band_t *band_table;
static bool grid_menu_visible, profi_active;
static void menu_draw_buttons(const menuitem_t *m,uint32_t mask){(void)m;(void)mask;assert(!"unexpected native menu");}
static void plot_cache_set_native(bool native){assert(!native);}
static int menu_drawn_layout=-1;
static const char *menu_drawn_title;
static unsigned fills, body_clears, full_clears, plot_labels, tile_writes, range_labels, range_clears;
static char last_range[40];
static unsigned menu_tile_valid;
static struct {uint32_t state; char label[64];} menu_tile_cache[16];
#define H4_TILE_CACHE_MAX 16u
typedef int aa_font_t;
static const aa_font_t aa_font_22=22,aa_font_17=17,aa_font_13=13;
static unsigned char painted[320][480];
static bool checking;
static void grid_fill(int x,int y,int w,int h,int color) {
 if(checking)for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)++painted[j][i];
 assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=480&&y+h<=320); ++fills;
 if(x==0&&y==19&&w==330&&h==16&&color==BREEZE_HEADER_BG) ++range_clears;
 if(x==0&&y==36&&w==480&&h==284&&color==GRID_BG) ++body_clears;
 if(x==0&&y==0&&w==480&&h==320&&color==GRID_BG) ++full_clears;
}
static void grid_text(int x,int y,const char *t,const int *font,int width,int fg,int bg){
 (void)x;(void)y;(void)font;(void)width;(void)fg;(void)bg;
 if(!strcmp(t,"Plot")) ++plot_labels;
 if(strstr(t,"Hz")) {assert(x==10+width/2&&y==27&&width<=320&&*font==13);++range_labels;snprintf(last_range,sizeof(last_range),"%s",t);}
}
static int aa_width(const int *font,const char *t){(void)font;return (int)strlen(t)*8;}
static void breeze_header_status(bool force){(void)force;}
static void breeze_header_begin(const char *title,int h){assert(title&&h==36);}
static void breeze_header_title(const char *title,int y,int w){assert(title&&y==10&&w==320);}
static void set_area_size(int w,int h){assert(!w&&!h);}
static bool menu_is_launcher(void){return menu_stack[0]==launcher;}
static bool menu_is_grid(void){return menu_is_launcher();}
static int current_menu_get_count(void){return count;}
static const char *sub_title(void){return menu_stack[0]==menu_band_range?"Band range":menu_stack[0]==band_picker?"Select bands":"Ordinary";}
'''
cache = part('static bool menu_tile_changed(', '\n#endif')
flip = part('      lcd_set_flip(VNA_MODE(VNA_MODE_FLIP_DISPLAY));', '    break;')
cache += '''
#define VNA_MODE(x) true
static void lcd_set_flip(bool f){assert(f);}
static void draw_all(void){}
static void flip_menu(void){
''' + flip + '}\n'
label = part('static unsigned band_selected_count(', 'static void band_sync_plot(') + part('static void band_selection_label(', 'static UI_FUNCTION_ADV_CALLBACK(menu_band_select_acb)')
geometry = part('#define SUB_X 7', 'static const char *sub_title(')
# Draw only mock tiles through the actual cache; count header/body fills from
# actual menu_draw to distinguish geometry changes from ordinary updates.
stubs = r'''
static int changed_index=-1;
static void sub_draw(uint32_t mask){
 for(unsigned i=0;i<count;++i) if((mask&(1u<<i))&&menu_tile_changed(i,i==changed_index,"Tile")) ++tile_writes;
}
static void grid_draw(uint32_t mask){sub_draw(mask);}
'''.replace('i==changed_index','(int)i==changed_index')
render = part('typedef struct {int x,y,w,h;} grid_rect_t;', 'static void menu_tile_paint(') + part('static void menu_clear_gaps(', 'static bool sub_keep_word(') + part('static void menu_draw(uint32_t mask) {', '\n#if 0\nstatic void erase_menu_buttons')
picker = (root/'cable_picker.inc').read_text()
render += '\n#define H4_CABLE_PAGE 6\n' + picker[picker.index('static sub_rect_t cable_picker_rect'):picker.index('// Paint one row')]
main = r'''
static void geometry_check(void){
 for(int i=0;i<8;i++){
  sub_rect_t a=sub_rect(i,8);
  assert(a.x>=0&&a.y>=36&&a.x+a.w<=480&&a.y+a.h<=315);
  assert(sub_hit_test(a.x+a.w/2,a.y+a.h/2,8)==i);
  assert(sub_hit_test(a.x,a.y,8)==i);
  assert(sub_hit_test(a.x+a.w-1,a.y+a.h-1,8)==i);
  for(int j=0;j<i;j++){
   sub_rect_t b=sub_rect(j,8);
   assert(a.x>=b.x+b.w||b.x>=a.x+a.w||a.y>=b.y+b.h||b.y>=a.y+a.h);
  }
 }
 assert(sub_rect(0,8).w==467&&sub_rect(0,8).h>=60);
 assert(sub_rect(1,8).w==231&&sub_rect(2,8).w==231&&sub_rect(1,8).y==sub_rect(2,8).y);
 assert(sub_rect(3,8).y==sub_rect(4,8).y);
 assert(sub_rect(5,8).y==sub_rect(6,8).y&&sub_rect(6,8).y==sub_rect(7,8).y);
 assert(sub_hit_test(425,18,8)==-1&&sub_hit_test(240,126,8)==-1);
}
static void sweep_geometry_check(void){
 const menuitem_t *menus[]={menu_grid_sweep,menu_sweep_points+1,menu_bandwidth,menu_power};
 const int counts[]={5,6,7,6};
 for(int k=0;k<4;++k){
  menu_stack[0]=menus[k];int n=counts[k];
  for(int i=0;i<n;++i){
   sub_rect_t r=sub_rect(i,n);
   assert(r.x>=0&&r.y>=36&&r.x+r.w<=480&&r.y+r.h<=315);
   assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,n)==i);
   for(int j=0;j<i;++j){sub_rect_t a=sub_rect(j,n);assert(r.x>=a.x+a.w||a.x>=r.x+r.w||r.y>=a.y+a.h||a.y>=r.y+r.h);}
  }
  assert(sub_hit_test(100,280,n)==n-1&&sub_hit_test(350,280,n)==-1);
 }
 menu_stack[0]=menu_sweep_points+1;
 assert(sub_hit_test(350,210,6)==-1); // no sixth preset or manual entry
 menu_stack[0]=menu_grid_sweep;
 for(int i=0;i<4;++i){sub_rect_t r=sub_rect(i,5);assert(r.w==231&&r.h==99&&r.x==7+236*(i%2)&&r.y==41+105*(i/2));}
 assert(sub_rect(4,5).x==7&&sub_rect(4,5).y==251);
 menu_stack[0]=menu_cal;
 for(int n=5;n<=6;++n){
  for(int i=0;i<n;++i){sub_rect_t r=sub_rect(i,n);assert(r.x>=0&&r.y>=36&&r.x+r.w<=480&&r.y+r.h<=315);assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,n)==i);for(int j=0;j<i;++j){sub_rect_t a=sub_rect(j,n);assert(r.x>=a.x+a.w||a.x>=r.x+r.w||r.y>=a.y+a.h||a.y>=r.y+r.h);}}
  sub_rect_t r=sub_rect(n-1,n);assert(r.x==7&&r.y==251);
 }
 menu_stack[0]=ordinary;
 for(int n=2;n<=12;n++){
  for(int i=0;i<n;i++){sub_rect_t a=sub_rect(i,n);assert(sub_hit_test(a.x+a.w/2,a.y+a.h/2,n)==i);}
  assert(sub_hit_test(10,300,n)==n-1);
 }
 menu_stack[0]=menu_save;
 assert(sub_rect(0,3).x==7&&sub_rect(1,3).x==243&&sub_rect(1,3).y==41);
 assert(sub_rect(2,3).x==7&&sub_rect(2,3).y==251&&sub_hit_test(300,270,3)<0);
 menu_stack[0]=menu_load_calibration;
 for(int i=0;i<9;++i){
  sub_rect_t r=sub_rect(i,9);assert(i>=6||(r.w==231&&r.h==64));assert(r.x>=0&&r.y>=36&&r.x+r.w<=480&&r.y+r.h<=315);
  assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,9)==i);
  for(int j=0;j<i;++j){sub_rect_t a=sub_rect(j,9);assert(r.x>=a.x+a.w||a.x>=r.x+r.w||r.y>=a.y+a.h||a.y>=r.y+r.h);}
 }
 assert(sub_rect(6,9).x==7&&sub_rect(6,9).y==251&&sub_rect(7,9).x==243&&sub_rect(8,9).x==361);
 const menuitem_t *profiles[]={menu_swr,menu_response,menu_mode_loss_actions};
 for(int k=0;k<3;++k){menu_stack[0]=profiles[k];
  for(int i=0;i<7;++i){
   sub_rect_t r=sub_rect(i,7);
   assert(r.x>=0&&r.y>=36&&r.x+r.w<=480&&r.y+r.h<=315);
   assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,7)==i);
   for(int j=0;j<i;++j){sub_rect_t a=sub_rect(j,7);assert(r.x>=a.x+a.w||a.x>=r.x+r.w||r.y>=a.y+a.h||a.y>=r.y+r.h);}
  }
  assert(sub_rect(0,7).w==467&&sub_rect(3,7).x==7&&sub_rect(3,7).w==231);
  assert(sub_rect(4,7).x==243&&sub_rect(4,7).w==231&&sub_rect(4,7).y==181);
  assert(sub_hit_test(240,205,7)==-1&&sub_hit_test(350,205,7)==4);
  assert(sub_rect(5,7).x==7&&sub_rect(5,7).y==251&&sub_rect(6,7).x==243);
 }
 menu_stack[0]=menu_mode_cable_actions;
 for(int i=0;i<5;++i){
  sub_rect_t r=sub_rect(i,5);
  assert(r.h==(i<3?99:64)&&r.y>=37&&r.y+r.h<=315);
  assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,5)==i);
  for(int j=0;j<i;++j){sub_rect_t a=sub_rect(j,5);assert(r.x>=a.x+a.w||a.x>=r.x+r.w||r.y>=a.y+a.h||a.y>=r.y+r.h);}
 }
 assert(sub_hit_test(120,180,5)==-1);
 assert(sub_hit_test(350,180,5)==2);
 for(int i=0;i<5;++i){
  sub_rect_t a=sub_rect(i,5);
  menu_stack[0]=menu_mode_tdr_actions;
  sub_rect_t b=sub_rect(i+(i>=2),6);
  assert(a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h);
  menu_stack[0]=menu_mode_cable_actions;
 }
 assert(sub_rect(3,5).x==7&&sub_rect(3,5).y==251&&sub_rect(4,5).x==243);
 menu_stack[0]=menu_mode_tdr_actions;
 for(int i=0;i<6;++i){
  sub_rect_t r=sub_rect(i,6);
  assert(r.x>=0&&r.y>=37&&r.x+r.w<=480&&r.y+r.h<=315);
  assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,6)==i);
  for(int j=0;j<i;++j){sub_rect_t a=sub_rect(j,6);assert(r.x>=a.x+a.w||a.x>=r.x+r.w||r.y>=a.y+a.h||a.y>=r.y+r.h);}
 }
 assert(sub_rect(0,6).w==231&&sub_rect(0,6).h==99&&sub_rect(3,6).y==146);
 assert(sub_rect(4,6).x==7&&sub_rect(4,6).y==251&&sub_rect(5,6).x==243);
 puts("TDR: 2x2 setup tiles, bottom-left Back, Plot, gaps and touch targets: PASS");
 puts("Separate Cable Analysis and shared profile Sweep Points / Plot geometry: PASS");
 menu_stack[0]=menu_band_range;
 puts("Sweep tiles and option lists: order / gaps / touch targets / bottom-left Back: PASS");
}
int main(void){
 geometry_check();sweep_geometry_check();
 band_table=h4_default_bands;band_count=h4_default_band_count;
 char text[64];
 band_mask=(1u<<4)|(1u<<5)|(1u<<6);
 band_selection_label(text,sizeof(text)); assert(!strcmp(text,"Bands\n40m + 30m + 20m\n7.000 000 MHz - 14.350 000 MHz"));
 // The selected preset's raw endpoints must not depend on the draft.
 band_draft=(h4_range_t){4900000,18655000};
 band_selection_label(text,sizeof(text)); assert(!strcmp(text,"Bands\n40m + 30m + 20m\n7.000 000 MHz - 14.350 000 MHz"));
 band_draft=(h4_range_t){6940000,14455000};
 band_mask=0;band_selection_label(text,sizeof(text));assert(!strcmp(text,"Bands\nCustom range"));
 h4_band_t long_bands[32];
 for(unsigned i=0;i<32;i++) {memset(&long_bands[i],0,sizeof(long_bands[i]));snprintf(long_bands[i].name,16,"WWWWWWWWWWWWW%02u",i);long_bands[i].start=1000000000u;long_bands[i].stop=1500000000u;}
 band_table=long_bands;band_count=32;band_mask=UINT32_MAX;
 for(unsigned cap=24;cap<=64;cap++) {memset(text,0x55,sizeof(text));band_selection_label(text,cap);assert(strlen(text)<cap&&strchr(text,'\n'));if(cap<64)assert(text[cap]==0x55);if(cap==64)assert(strstr(text,"\n1.000 000 000 GHz - 1.500 000 000 GHz"));}
 menu_draw(UINT32_MAX);assert(full_clears==0&&plot_labels==0&&tile_writes==8);
 unsigned oldfills=fills;menu_draw(UINT32_MAX);assert(fills==oldfills&&tile_writes==8);
 changed_index=2;menu_draw(UINT32_MAX);assert(fills==oldfills&&tile_writes==9);
 menu_stack[0]=ordinary;menu_draw(UINT32_MAX);assert(body_clears==0&&plot_labels==0&&tile_writes==17);
 assert(sub_hit_test(425,18,8)==-1);
 menu_stack[0]=menu_band_range;menu_draw(UINT32_MAX);assert(body_clears==0&&plot_labels==0&&tile_writes==25);
 menu_stack[0]=band_picker;menu_draw(UINT32_MAX);assert(body_clears==0&&plot_labels==0&&sub_hit_test(425,18,8)==-1);
 assert(range_labels==1&&!strcmp(last_range,"6.940 000 MHz - 14.455 000 MHz"));
 oldfills=fills;menu_draw(UINT32_MAX);assert(fills==oldfills&&range_labels==1);
 band_draft=(h4_range_t){5897500,15452500};menu_draw(UINT32_MAX);
 assert(range_labels==2&&range_clears==1&&!strcmp(last_range,"5.897 500 MHz - 15.452 500 MHz"));
 assert(body_clears==0&&full_clears==0);
 menu_stack[0]=launcher;count=9;menu_draw(UINT32_MAX);assert(menu_drawn_layout==101&&plot_labels==0);
 menu_stack[0]=advanced;menu_draw(UINT32_MAX);assert(menu_drawn_layout==(int)count&&plot_labels==0);
 unsigned prior=tile_writes;
 flip_menu();assert(!menu_tile_valid && !menu_drawn_title && menu_drawn_layout<0);
 menu_draw(UINT32_MAX);assert(tile_writes==prior+9 && menu_stack[0]==advanced);
 menu_draw(UINT32_MAX);assert(tile_writes==prior+9);
 const struct {const menuitem_t *menu;unsigned n;} cases[]={
   {launcher,9},{menu_swr,7},{menu_response,7},{menu_mode_cable,4},
   {menu_mode_cable_actions,5},{menu_mode_loss_actions,7},{menu_mode_tdr_actions,6},
   {menu_mode_actions,6},{menu_theme,8},{menu_band_range,8},{menu_cal,5},{menu_cal,6},
   {menu_grid_sweep,5},{menu_load_calibration,9},{menu_save,3},{menu_cable_range,3},
   {menu_loss_length,4},{menu_reset_cal,2},{menu_reset_adv,2},{band_picker,10},{band_picker,11},
   {band_picker,12},{ordinary,1},{ordinary,2},{ordinary,3},{ordinary,4},
   {ordinary,5},{ordinary,6},{ordinary,7},{ordinary,8},{ordinary,9},{NULL,9}
 };
 checking=true;
 for(unsigned k=0;k<sizeof cases/sizeof cases[0];k++){
   menu_stack[0]=cases[k].menu;count=cases[k].n;memset(painted,0,sizeof painted);
   bool cables=!menu_stack[0];
   menu_clear_gaps(!k,count,cables?cable_picker_rect:NULL);
   for(unsigned i=0;i<count;i++){
     if(k){sub_rect_t r=cables?cable_picker_rect(i):sub_rect(i,count);grid_fill(r.x,r.y,r.w,r.h,0);}
     else {grid_rect_t r=grid_rect(i);grid_fill(r.x,r.y,r.w,r.h,0);}
   }
   for(int y=0;y<320;y++)for(int x=0;x<480;x++)assert(painted[y][x]==(y>=36));
 }
 puts("Menu coverage: 31 layouts, no gaps, overlap or header writes: PASS");
 puts("Band layout, labels, hidden Plot, and partial redraw routing passed.");
}
'''
menu = part('static const menuitem_t menu_band_range[]={', '\n#endif')
expected = ['menu_band_select_acb', 'KM_BAND_EXPANSION', 'menu_show_bands_cb', 'KM_BAND_START', 'KM_BAND_STOP', 'menu_back_cb', 'menu_band_cancel_cb', 'menu_band_apply_acb']
positions = [menu.index(x) for x in expected]
assert positions == sorted(positions) and menu.count('{MT_') == 9
assert 'Reset range' not in menu and 'Reload bands' not in menu
# Check production menu routing and ensure the legacy Profi root is separate.
sweep = part('static const menuitem_t menu_grid_sweep[] = {', '\n};')
assert sweep.count('{ MT_') == 5 and 'menu_pause_acb' not in sweep
assert [sweep.index(x) for x in ('menu_points_sel_acb','menu_bandwidth_sel_acb','menu_power_sel_acb','menu_cal_enh_acb','menu_back')] == sorted(sweep.index(x) for x in ('menu_points_sel_acb','menu_bandwidth_sel_acb','menu_power_sel_acb','menu_cal_enh_acb','menu_back'))
cal = part('const menuitem_t menu_cal[] = {', '\n};')
assert 'menu_grid_sweep' not in cal
assert 'RECALL' not in cal
assert 'menu_cal_range_acb' in cal
assert 'cal_pick_open()' in part('static UI_FUNCTION_ADV_CALLBACK(menu_cal_range_acb)', 'static UI_FUNCTION_ADV_CALLBACK(menu_cal_apply_acb)')
assert 'menu_cal_apply_acb' not in cal.split('#else')[0] and 'menu_cal_enh_acb' not in cal.split('#else')[0]
settings=part('const menuitem_t menu_config[] = {','\n};')
screen=part('static const menuitem_t menu_screen[] = {','\n};')
firmware=part('const menuitem_t menu_dfu[] = {','\n};')
expert=part('const menuitem_t menu_device[] = {','static const menuitem_t menu_screen[] = {')
assert settings.splitlines()[1].strip().startswith('{ MT_CALLBACK, MENU_CONFIG_SAVE,')
assert '"Screen", menu_screen' in settings and '"Firmware", menu_dfu' in settings
for item in ('MENU_CONFIG_TOUCH_CAL','MENU_CONFIG_TOUCH_TEST','menu_brightness_acb','VNA_MODE_FLIP_DISPLAY'):
 assert item in screen and item not in settings and item not in expert
assert 'menu_dfu_cb' in firmware and 'FMT_BIN_FILE' in firmware
assert 'menu_device1' not in s and 'FMT_CMD_FILE' not in s and 'load_cmd' not in s
assert all(x in expert for x in ('menu_band_sel_acb','VNA_MODE_SEPARATOR','VNA_MODE_USB_UID'))
assert 'menu_dfu' not in expert and 'FMT_BIN_FILE' not in expert
assert '"Sweep", menu_grid_sweep' in part('const menuitem_t menu_config[] = {','\n};')
assert 'Reload bands' not in part('const menuitem_t menu_device[] = {','\n};')
for name in ('menu_swr','menu_response'):
    assert '"Calibration",menu_cal' in part(f'static const menuitem_t {name}[]={{','\n};')
profi = part('static const menuitem_t menu_profi_cal[]={','\n};')
assert 'menu_power_sel_acb' in profi and 'menu_grid_sweep' not in profi
assert 'menu_calop' in profi and 'menu_calop' in cal
assert 'menu_breeze_calop' not in s
assert 'DONE IN RAM' in part('static const menuitem_t menu_calop[] = {','\n};')
assert 'if (!profi_active && m==&menu_calop[6]) ++m;' in s
assert 'menu_stack[menu_current_level]==menu_calop) breeze_cal_restore()' in s
assert 'Calibration\\nC' not in s
# Compile the actual selector, preset callbacks and menu table, including
# native chained Back traversal. No hardware or calibration is emulated.
assert '{menu_sweep_points + 1,"Sweep points"}' in s
native_header=(root/'nanovna.h').read_text()
preset_defs=native_header[native_header.index('// Optional sweep point (in UI menu)'):native_header.index('extern float measured')]
points_head=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define H4_GRID_MENU 1
#define SWEEP_POINTS_MAX 401
#define R_LINK_COLOR ""
#define UI_FUNCTION_ADV_CALLBACK(name) void name(uint16_t data, button_t *b)
#define BUTTON_ICON_GROUP_CHECKED 1
#define BUTTON_ICON_GROUP 0
enum {MT_NEXT, MT_CALLBACK, MT_ADV_CALLBACK, KM_POINTS=9};
typedef struct {int icon;struct {unsigned u;} p1;} button_t;
typedef struct {int type,data;const char *label;const void *reference;} menuitem_t;
#define SWEEP_POINTS_MIN 21
#define BANDWIDTH_1000 7
#include "breeze_sweep_settings.h"
static struct {uint8_t _reserved[3];} config;
static bool profi_active,settings_session;
static unsigned sweep_points=101, manual_calls;
static const menuitem_t *opened;
static void menu_push_submenu(const menuitem_t *m){opened=m;}
static void set_sweep_points(unsigned n){sweep_points=n;}
static void menu_keyboard_acb(uint16_t d,button_t *b){assert(d==KM_POINTS&&!b);manual_calls++;}
static const menuitem_t menu_back[]={{MT_CALLBACK,0,"Back",NULL},{MT_NEXT,0,NULL,NULL}};
static bool breeze_osl(void){return false;}
static const menuitem_t menu_calop[8]={{0}};
'''
points_code=part('const menuitem_t menu_sweep_points[];', 'const menuitem_t menu_power[];')+part('const menuitem_t menu_sweep_points[] = {','\n#ifdef H4_GRID_MENU')+part('static const menuitem_t *menu_next_item(', 'static const menuitem_t *current_menu_item(')
points_main=r'''
int main(void){
 const unsigned values[]={51,101,201,301,401};
 button_t b={0};menu_points_sel_acb(0,&b);assert(b.p1.u==101&&!opened);
 menu_points_sel_acb(0,NULL);assert(opened==menu_sweep_points+1);
 const menuitem_t *m=opened;
 for(unsigned i=0;i<5;i++,m=menu_next_item(m)){
  assert(m->type==MT_ADV_CALLBACK&&m->reference==menu_points_acb);
  menu_points_acb(m->data,&b);assert(b.p1.u==values[i]);
  menu_points_acb(m->data,NULL);assert(sweep_points==values[i]);
  menu_points_acb(m->data,&b);assert(b.icon==BUTTON_ICON_GROUP_CHECKED);
 }
 assert(m==menu_back&&menu_next_item(m)==NULL&&!manual_calls);
 settings_session=true; menu_points_acb(1,NULL);assert(breeze_sweep_read(config._reserved).points==101);
 sweep_points=201;menu_points_sel_acb(0,&b);assert(b.p1.u==101);
 menu_points_acb(1,&b);assert(b.icon==BUTTON_ICON_GROUP_CHECKED);
 settings_session=false;
 profi_active=true;menu_points_sel_acb(0,NULL);assert(opened==menu_sweep_points);
 assert(opened->data==KM_POINTS&&opened->reference==menu_keyboard_acb);
 menu_keyboard_acb(opened->data,NULL);assert(manual_calls==1);
 assert(menu_next_item(opened)==menu_sweep_points+1);
 puts("Breeze preset-only selector; native Profi manual entry: PASS");
}
'''
fmt=(root/'chprintf.c').read_text()
formatter=fmt[fmt.index('// Enable [flags]'):]
with tempfile.TemporaryDirectory(prefix='h4-band-layout-') as tmp:
    source=Path(tmp)/'test.c'; binary=Path(tmp)/'test'
    source.write_text(head+formatter+cache+label+geometry+stubs+render+main)
    subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-const-variable','-no-pie','-fsanitize=address,undefined','-g','-I',str(root),str(source),str(root/'bands.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
    source.write_text(points_head+preset_defs+points_code+points_main)
    subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=gnu11','-Wall','-Wextra','-Werror','-no-pie','-fsanitize=address,undefined','-g','-I',str(root),str(source),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
