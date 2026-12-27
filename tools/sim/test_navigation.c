/* Host test of actual ui.c navigation logic; no emulated native renderer. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "modes.h"
#define H4_GRID_MENU 1
#define __SD_FILE_BROWSER__ 1
#define S_LARROW "<"
#define SWEEP_ENABLE 1
#define SWEEP_ONCE 2
#define AREA_WIDTH_NORMAL 480
#define AREA_HEIGHT_NORMAL 320
#define MENU_BUTTON_WIDTH 100
#define MENU_BUTTON_MIN 8
#define MENU_BUTTON_MAX 16
#define MENU_BUTTON_HEIGHT(n) (320/(n))
#define REDRAW_ALL 1
#define REDRAW_PLOT 2
#define UI_FUNCTION_CALLBACK(name) void name(uint16_t data)
enum { UI_NORMAL, UI_MENU, UI_KEYPAD, UI_BROWSER, UI_TUNE, UI_MULTI, UI_RESPONSE };
enum { MT_NEXT, MT_SUBMENU, MT_CALLBACK, MT_ADV_CALLBACK };
typedef struct { uint8_t type, data; const char *label; const void *reference; } menuitem_t;
typedef void (*menuaction_cb_t)(uint16_t);
typedef void (*menuaction_acb_t)(uint16_t, void *);
#define STUB_MENU(n) static const menuitem_t n[]={{MT_CALLBACK,0,"stub",NULL},{MT_NEXT,0,NULL,NULL}}
STUB_MENU(menu_config); STUB_MENU(menu_save);
STUB_MENU(menu_recall); STUB_MENU(menu_display); STUB_MENU(menu_marker);
STUB_MENU(menu_stimulus); STUB_MENU(menu_sdcard);
STUB_MENU(menu_mode_cable);
#define STUB_CB(n) static void n(uint16_t d){(void)d;}
#define STUB_ACB(n) static void n(uint16_t d,void *b){(void)d;(void)b;}
static int opened_mode=-1;
static void menu_mode_open_cb(uint16_t d){opened_mode=d;}
STUB_CB(menu_measure_cb) STUB_CB(menu_cal_reset_cb)
enum {CAL_LOAD, CAL_OPEN, CAL_SHORT, CAL_THRU, CAL_ISOLN, CAL_TYPE_COUNT};
enum {CALSTAT_LOAD=1,CALSTAT_OPEN=2,CALSTAT_SHORT=4,CALSTAT_THRU=8,CALSTAT_ISOLN=16};
#define UI_FUNCTION_ADV_CALLBACK(name) void name(uint16_t data,button_t *b)
typedef struct {int icon;} button_t;
#define BUTTON_ICON_CHECK 1
static int last_button,cal_status=31;
static void cal_collect(unsigned d){cal_status|=1u<<d;}
static void breeze_cal_prepare(void){}
static void breeze_apply_global_enhanced(void){}
static int done_calls,done_data,restore_calls;
static void menu_caldone_cb(uint16_t d){++done_calls;done_data=d;}
static void menu_back_cb(uint16_t d);
static const menuitem_t menu_back[]={{MT_CALLBACK,0,"BACK",menu_back_cb},{MT_NEXT,0,NULL,NULL}};
STUB_ACB(menu_power_sel_acb) STUB_ACB(menu_cal_range_acb) STUB_ACB(menu_cal_apply_acb)
STUB_ACB(menu_cal_enh_acb) STUB_ACB(menu_pause_acb)
static bool profi_active,settings_session,band_applied,grid_menu_visible;
static uint8_t ui_mode, menu_current_level, sweep_mode, file_view;
static int8_t selection;
static uint16_t menu_button_height;
static h4_mode_id mode_active=H4_MODE_NONE,mode_last_breeze=H4_MODE_NONE;
static int area_w,area_h,draws,saves,disk_saves;
static unsigned redraw;
static bool native_owned=true;
static void plot_cache_set_native(bool native){native_owned=native;}
static bool mode_available(h4_mode_id id){return id==H4_MODE_SWR||id==H4_MODE_MULTI;}
static bool mode_apply(h4_mode_id id){mode_active=id;band_applied=id!=H4_MODE_PROFI;return true;}
static void mode_save(void){++saves;}
static void mode_disk_save(bool force){(void)force;++saves;++disk_saves;}
static void menu_draw(uint32_t mask){(void)mask;++draws;if(!profi_active)grid_menu_visible=true;}
static void menu_invalidate_display(void){}
static void theme_menu_cancel(void){}
static void breeze_apply_global_sweep(void){}
static void breeze_cal_restore(void){++restore_calls;}
static void set_area_size(int w,int h){area_w=w;area_h=h;}
static void tune_restore_range(void){}
static void response_restore_range(void){}
static void multi_leave(void){}
static void request_to_redraw(unsigned mask){redraw|=mask;}
static void request_to_draw_cells_behind_menu(void){}
static void ui_mode_normal(void);
static void breeze_show_launcher(void);
static void menu_push_submenu(const menuitem_t *);
static void menu_set_submenu(const menuitem_t *);
static const menuitem_t menu_profi[];
static bool loss_menu_disabled(const menuitem_t *m){(void)m;return false;}
static bool cal_pick_disabled(const menuitem_t *m){(void)m;return false;}
static const menuitem_t menu_cable_calibration[]={{0,0,NULL,NULL}};
static void cable_cal_menu_abandon(void){}
static bool cable_cal_menu_disabled(const menuitem_t *m){(void)m;return false;}
#define FMT_BMP_FILE 1
#define FMT_S2P_FILE 2
static void menu_sdcard_browse_cb(uint16_t data){assert(data==FMT_BMP_FILE || data==FMT_S2P_FILE);}
static void lc_enter(uint16_t data){opened_mode=data;}
#define EVT_UP 1
#define EVT_DOWN 2
#define EVT_BUTTON_SINGLE_CLICK 4
#define LCD_WIDTH 480
#define MENU_BUTTON_Y_OFFSET 0
STUB_MENU(menu_response);
static int antenna_graph(void){return 0;}
static int sub_hit_test(int x,int y,int n){(void)x;(void)y;(void)n;return -1;}
static unsigned menu_selection_mask(int i){return i<0?0:1u<<i;}
static void touch_wait_release(void){}
static void chThdSleepMilliseconds(int ms){(void)ms;}
static int btn_wait_release(void){return 0;}
static bool short_menu;
static bool breeze_osl(void){return short_menu;}
#define cal_slot_scan(bounds,native,terms) ((void)0)
#define cal_bar_menu(item,m) ((void)0)
#include "navigation_shared.inc"
static void menu_back_cb(uint16_t d){(void)d;menu_move_back(false);}
static void solt_navigation_check(void){
  breeze_show_launcher();
  restore_calls=0;
  // Use the shared Calibrate submenu entry, with stale completion flags.
  solt_progress=31;
  menu_push_submenu(menu_profi_cal);
  menu_invoke(0);
  assert(!solt_progress && !selection);
  assert(current_menu_get_count()==7);
  for(int i=0;i<6;i++)assert(current_menu_item(i)==&menu_calop[i]);
  assert(current_menu_item(6)==menu_back);
  assert(current_menu_item(7)==NULL);
  menu_invoke(5);assert(!done_calls);
  menu_invoke(2);assert(selection==0);
  menu_invoke(0);assert(selection==1);
  menu_invoke(0);assert(selection==1);
  menu_invoke(1);assert(selection==3);
  menu_invoke(4);assert(selection==3);
  menu_invoke(5);assert(!done_calls);
  menu_invoke(3);assert(selection==5);
  menu_invoke(5);assert(done_calls==1 && done_data==0);
  menu_invoke(6);assert(menu_current_level==1 && done_calls==1 && restore_calls==1);
  menu_invoke(0);assert(!solt_progress && selection==0);
  menu_invoke(5);assert(done_calls==1);
  menu_invoke(6);
  menu_move_back(false);
  profi_active=true;
  menu_push_submenu(menu_calop);
  assert(current_menu_get_count()==8);
  assert(current_menu_item(6)==&menu_calop[6]);
  assert(current_menu_item(7)==menu_back);
  menu_invoke(6);assert(done_calls==2 && done_data==1);
  menu_invoke(7);assert(menu_current_level==0 && restore_calls==2);
  profi_active=false;short_menu=true;
  menu_push_submenu(menu_profi_cal);menu_invoke(0);
  assert(current_menu_get_count()==5 && current_menu_item(3)==&menu_calop[5] && current_menu_item(4)==menu_back);
  cal_status=255;menu_invoke(1);assert(cal_status==4);
  menu_invoke(3);assert(done_calls==2);
  menu_invoke(0);menu_invoke(2);assert(selection==3 && solt_progress==7);
  menu_invoke(3);assert(done_calls==3 && !done_data);
  menu_invoke(4);menu_move_back(false);short_menu=false;profi_active=true;
  puts("Shared SOLT: Breeze skips RAM entry, Back works; Profi retains both: PASS");
}
static void focus_check(void){
  for(int touch=0;touch<2;touch++)for(int i=0;i<9;i++){
    grid_rect_t r=grid_rect(i);
    if(touch)ui_menu_touch(r.x+r.w/2,r.y+r.h/2);
    else{
      for(int n=0;n<9 && selection!=i;n++)ui_menu_lever(EVT_UP);
      assert(selection==i);
      ui_menu_lever(EVT_BUTTON_SINGLE_CLICK);
    }
    // Mode callbacks are stubbed. Reproduce their submenu or direct return.
    if(i<4)menu_push_submenu(menu_response);
    selection=-1;
    if(i==8){ui_mode_menu();menu_invoke(7);}
    else if(i==5 || i==7)breeze_show_launcher();
    else{
      menu_push_submenu(menu_display);
      menu_move_back(false);
      selection=0;
      menu_move_back(false);
    }
    assert(!profi_active && ui_mode==UI_MENU && menu_is_grid() && selection==i);
    ui_menu_touch(2,2);
    assert(selection==i);
  }
  puts("Launcher focus: nine tiles, touch, joystick, nested Back and direct returns: PASS");
}
int main(void){
  breeze_show_launcher();
  assert(ui_mode==UI_MENU && !profi_active && menu_stack[0]==menu_top && area_w==0);
  assert(current_menu_get_count()==9 && !native_owned && selection==1);
  menu_invoke(5);assert(opened_mode==H4_MODE_COMPONENTS && menu_current_level==0);
  menu_invoke(2);assert(opened_mode==H4_MODE_ANTENNA_ANALYSIS && menu_current_level==0);
  assert(!strcmp(menu_top[6].label,"Settings") && !strcmp(menu_top[7].label,"Files") && !strcmp(menu_top[8].label,"Profi"));
  for(int i=0;i<9;i++){
    grid_rect_t r=grid_rect(i);
    assert(r.x>=0 && r.y>=36 && r.x+r.w<=480 && r.y+r.h<=320);
    assert(grid_hit_test(r.x,r.y)==i && grid_hit_test(r.x+r.w-1,r.y+r.h-1)==i);
  }
  assert(grid_hit_test(240,290)==7 && grid_hit_test(20,290)==6 && grid_hit_test(450,290)==8);
  assert(menu_top[7].reference==menu_files && menu_top[7].type==MT_SUBMENU);
  menu_invoke(7);assert(menu_current_level==1 && menu_stack[1]==menu_files && selection==0);
  assert(menu_files[0].data==FMT_BMP_FILE && menu_files[1].data==FMT_S2P_FILE);
  menu_invoke(0);menu_invoke(1);menu_invoke(2);assert(menu_current_level==0 && selection==7);
  menu_invoke(7);ui_mode=UI_RESPONSE;file_view=4|SWEEP_ENABLE|SWEEP_ONCE;sweep_mode=0;
  breeze_show_launcher();assert(!file_view && sweep_mode==3 && selection==7);
  sweep_mode=0;saves=disk_saves=0;
  menu_invoke(6);assert(settings_session && menu_current_level==1 && menu_stack[1]==menu_config);
  menu_move_back(true);assert(ui_mode==UI_MENU && !settings_session && menu_current_level==0);
  menu_invoke(6);ui_mode_normal();assert(ui_mode==UI_MENU && !settings_session && menu_current_level==0);
  mode_active=H4_MODE_SWR;band_applied=true;int old=draws;
  menu_invoke(8);assert(profi_active && ui_mode==UI_NORMAL && menu_stack[0]==menu_profi);
  assert(native_owned);
  assert(draws==old && area_w==AREA_WIDTH_NORMAL && mode_active==H4_MODE_PROFI && !band_applied);
  assert(saves==1 && disk_saves==1 && (sweep_mode&SWEEP_ONCE) && (redraw&REDRAW_PLOT));
  ui_mode_menu();assert(ui_mode==UI_MENU && area_w==AREA_WIDTH_NORMAL-MENU_BUTTON_WIDTH && current_menu_get_count()==9);
  assert(menu_profi[3].reference==menu_profi_cal && menu_profi[4].reference==menu_recall);
  for(int i=0;i<9;i++)assert(strcmp(menu_profi[i].label,"CONFIG"));
  menu_invoke(0);assert(menu_current_level==1 && menu_stack[1]==menu_display);
  ui_mode_normal();assert(profi_active && ui_mode==UI_NORMAL && disk_saves==1);
  ui_mode_menu();assert(menu_current_level==1 && menu_stack[1]==menu_display);
  menu_move_back(false);menu_invoke(7);assert(!profi_active && ui_mode==UI_MENU && menu_stack[0]==menu_top && area_w==0);
  assert(menu_current_level==0 && !settings_session && disk_saves==1 && saves==2 && !native_owned && mode_active==H4_MODE_SWR);
  menu_invoke(8);ui_mode_menu();menu_invoke(7);assert(!profi_active && ui_mode==UI_MENU && menu_stack[0]==menu_top);
  menu_invoke(4);assert(menu_current_level==1 && menu_stack[1]==menu_mode_cable);
  menu_move_back(false);assert(menu_current_level==0);
  puts("Measurements / Settings / Profi transitions, disabled modes and cache ownership: PASS");
  focus_check();
  solt_navigation_check();
  return 0;
}
