/* Host-only Antenna Tune harness for Breeze, GPL-3.0-or-later.
 * Firmware rendering code is included, not reimplemented. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include "bands.h"
#include "modes.h"
#include "sim_rf.h"
#ifndef HEADLESS
#include <SDL.h>
#endif
#define LCD_WIDTH 480
#define LCD_HEIGHT 320
#define SWEEP_POINTS_MAX 401
#define SPI_BUFFER_SIZE 2048
#define H4_UI_CCM_ZERO
#define H4_UI_CCM_INIT
#define _USE_MARKER_SET_ 2
#define MARKERS_MAX 8
#define _BMP8(d) ((d)&255)
#define _BMP16(d) (((d)>>8)&255),((d)&255)
#define _BMP24(d) (((d)>>16)&255),_BMP16(d)
#define _BMP32(d) (((d)>>24)&255),_BMP24(d)
#define RGB565(r,g,b) ((((g)&0x1c)<<11)|(((b)&0xf8)<<5)|((r)&0xf8)|(((g)&0xe0)>>5))
typedef uint16_t pixel_t;
static pixel_t frame[LCD_HEIGHT][LCD_WIDTH], reference[LCD_HEIGHT][LCD_WIDTH];
static pixel_t spi_buffer[SPI_BUFFER_SIZE],background_color;
static unsigned bulk_calls, pixels_written;
// Instrument LCD traffic in the Smith text margins, excluding header and
// temporary controls. A completed sweep must not erase these regions.
static unsigned smith_side_bulk,smith_side_fill,smith_static_bulk;
static bool smith_text_margin(int x,int y,int w,int h) {
  return (x+w<=100 || x>=380) && y<282 && y+h>36;
}
static void lcd_bulk_finish(void) {}
static void lcd_bulk(int x,int y,int w,int h) {
  assert(x>=0 && y>=0 && w>0 && h>0 && x+w<=LCD_WIDTH && y+h<=LCD_HEIGHT && w*h<=SPI_BUFFER_SIZE);
  for(int j=0;j<h;++j) memcpy(&frame[y+j][x],spi_buffer+j*w,w*sizeof(pixel_t));
  ++bulk_calls; pixels_written+=w*h;
  if(smith_text_margin(x,y,w,h)) {
    ++smith_side_bulk;
    if(x<100 && y!=79)++smith_static_bulk;
  }
}
static void lcd_fill(int x,int y,int w,int h) {
  assert(x>=0 && y>=0 && w>=0 && h>=0 && x+w<=LCD_WIDTH && y+h<=LCD_HEIGHT);
  for(int j=y;j<y+h;++j) for(int i=x;i<x+w;++i) frame[j][i]=background_color;
  if(w && h) {++bulk_calls; pixels_written+=w*h;}
  if(smith_text_margin(x,y,w,h))++smith_side_fill;
}
#define LCD_LINK_COLOR 0
#define LCD_TXT_SHADOW_COLOR 0
#define LCD_FG_COLOR 0
#define LCD_BG_COLOR 0
#define GET_PALTETTE_COLOR(i) ((pixel_t)0)
static void lcd_set_colors(int f,int b){(void)f;(void)b;}
#define ARM_MATH_CM4 1
#define CHPRINTF_USE_FLOAT 1
#define S_OHM "\x1e"
#define S_MICRO "\x1d"
#define S_INFINITY "\x19"
#define DIGIT_SEPARATOR '.'
#define _base_sequential_stream_methods void *write; void *read; int (*put)(void *,uint8_t); void *get;
typedef int msg_t;
#define MSG_OK 0
struct mock_vmt { _base_sequential_stream_methods };
typedef struct { const struct mock_vmt *vmt; } BaseSequentialStream;
#define streamPut(s,c) ((s)->vmt->put((s),(c)))
#define vna_isinff isinf
#define vna_sqrtf sqrtf
#define get_l(x,y) ((x)*(x)+(y)*(y))
static bool grid_menu_visible;
static int menu_drawn_layout;
static const char *menu_drawn_title;
static void chThdSleepMilliseconds(unsigned ms);
static void lcd_read_memory(int x,int y,int w,int h,uint16_t *out){
  assert(out>=spi_buffer && (size_t)(out-spi_buffer)*2+w*h*3<=sizeof spi_buffer);
  for(int j=0;j<h;j++)memcpy(out+j*w,&frame[y+j][x],w*sizeof(pixel_t));
}
#define H4_DEBUG_SCREENSHOT 1
#include "shared.inc"
#undef H4_DEBUG_SCREENSHOT
enum { UI_MENU, UI_TUNE, UI_MULTI, UI_RESPONSE, UI_CABLE, UI_TDR, UI_LC, UI_KEYPAD, UI_BROWSER };
#define EVT_UP 1
#define EVT_DOWN 2
#define EVT_BUTTON_SINGLE_CLICK 4
#define EVT_BUTTON_DOWN_LONG 8
#define BUTTON_PUSH 1
#define MARKER_SPEEDUP 3
#define TD_MARKER_TRACK 1
#define DOMAIN_MODE 2
#define CALSTAT_ED (1u<<0)
#define CALSTAT_EX (1u<<4)
#define CALSTAT_ES (1u<<5)
#define CALSTAT_ER (1u<<6)
#define CALSTAT_ET (1u<<7)
#define CALSTAT_APPLY (1u<<8)
#define CALSTAT_INTERPOLATED (1u<<9)
#define SIM_FULL_CAL (CALSTAT_APPLY|CALSTAT_ED|CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_EX)
#define SWEEP_ENABLE 1
#define SWEEP_ONCE 2
#define MS2ST(ms) ((uint32_t)(ms))
static uint32_t host_ticks;
static bool host_manual_clock;
static uint32_t chVTGetSystemTimeX(void) {
#ifdef HEADLESS
  return host_ticks;
#else
  return host_manual_clock?host_ticks:SDL_GetTicks();
#endif
}
// Simulate the RTOS one-shot timer independently of the sweep/UI dispatch.
#define OP_UI_TIMER 8
static uint8_t operation_requested;
typedef struct {uint32_t start, delay;void (*fn)(void *);void *arg;} virtual_timer_t;
static void chVTSet(virtual_timer_t *v,uint32_t delay,void (*fn)(void *),void *arg){
  *v=(virtual_timer_t){chVTGetSystemTimeX(),delay,fn,arg};
}
static void chVTReset(virtual_timer_t *v){v->fn=NULL;}
static void host_timer_poll(virtual_timer_t *v){
  if(v->fn && (uint32_t)(chVTGetSystemTimeX()-v->start)>=v->delay){
    void (*fn)(void *)=v->fn;v->fn=NULL;fn(v->arg);
  }
}
static int ui_mode, selection, props_mode, active_marker, sweep_mode;
static uint8_t file_view;
static void breeze_show_launcher(void);
static int cal_status=SIM_FULL_CAL, cal_power;
static float real_cable_len;
static unsigned velocity_factor=66;
static struct {int _power;} current_props;
static struct {int index;bool enabled;} markers[1];
static int sweep_points=SWEEP_POINTS_MAX;
static uint32_t sweep_start,sweep_stop;
static float measured[2][SWEEP_POINTS_MAX][2];
static float host_logmag(int i,const float *v){(void)i;return 20.0f*log10f(hypotf(v[0],v[1]));}
static float host_phase(int i,const float *v){(void)i;return atan2f(v[1],v[0])*180.0f/3.14159265358979323846f;}
enum {TRC_SWR,TRC_LOGMAG,TRC_PHASE,TRC_R,TRC_X,TRC_Z,TRC_ZPHASE,TRC_SMITH};
static float host_r(int i,const float *v){(void)i;float d=(1-v[0])*(1-v[0])+v[1]*v[1];return fabsf(100*(1-v[0])/d-50);}
static float host_x(int i,const float *v){(void)i;return 100*v[1]/((1-v[0])*(1-v[0])+v[1]*v[1]);}
static float host_z(int i,const float *v){return hypotf(host_r(i,v),host_x(i,v));}
static float host_zphase(int i,const float *v){(void)i;return atan2f(2*v[1],1-v[0]*v[0]-v[1]*v[1])*180.0f/3.14159265358979323846f;}
static const struct {float (*get_value_cb)(int,const float *);} trace_info_list[]={{swr},{host_logmag},{host_phase},{host_r},{host_x},{host_z},{host_zphase}};
static struct {unsigned type,channel;uint8_t smith_format;bool enabled;} trace[4]={[1]={.enabled=true}};
static void set_trace_type(int t,int type,int ch){trace[t].type=type;trace[t].channel=ch;}
static void set_trace_enable(int t,bool enabled){trace[t].enabled=enabled;}
static void set_active_trace(int t){(void)t;}

static int band_index=6;
static double detune=0.035, resistance=55.0;
typedef uint32_t freq_t;
#define FREQUENCY_MIN 600u
#define FREQUENCY_MAX 2000000000u
#define ST_START 0
#define ST_STOP 1
#define S_Hz "Hz"
#define S_RARROW "\x1b"
#define S_LARROW "\x1a"
#define BUTTON_ICON_CHECK 1
#define BUTTON_ICON_NOCHECK 0
#define BUTTON_ICON_NONE -1
#define UI_FUNCTION_ADV_CALLBACK(name) void name(uint16_t data, button_t *b)
#define UI_FUNCTION_CALLBACK(name) void name(uint16_t data)
typedef struct {char label[64];int icon;} button_t;
enum { MT_ADV_CALLBACK, MT_CALLBACK, MT_SUBMENU, MT_NEXT };
typedef struct {int type;uint16_t data;const char *label;const void *reference;} menuitem_t;
enum { KM_BAND_EXPANSION, KM_BAND_START, KM_BAND_STOP, KM_CABLE_LEN, KM_CABLE_VF, KM_START, KM_STOP, KM_SET_MIN, KM_SET_MAX };
#define S_METRE "m"
static unsigned menu_current_level;
static const menuitem_t menu_swr[], menu_response[], menu_band_range[], menu_mode_loss_actions[], menu_loss_length[];
static const menuitem_t menu_mode_cable_actions[], menu_mode_tdr_actions[], menu_cable_range[], menu_mode_cable[]={{MT_NEXT,0,NULL,NULL}};
static const menuitem_t menu_theme[]={{MT_NEXT,0,NULL,NULL}}, menu_config[]={{MT_NEXT,0,NULL,NULL}};
// The host UI does not expose destructive resets; these identities let it
// compile the shared geometry without any simulated Flash erase actions.
static const menuitem_t menu_reset_settings[]={{MT_NEXT,0,"settings",NULL}},
  menu_reset_adv[]={{MT_NEXT,0,"adv",NULL}},
  menu_reset_cal[]={{MT_NEXT,0,"calibration",NULL}},
  menu_reset_profiles[]={{MT_NEXT,0,"profiles",NULL}},
  menu_reset_factory[]={{MT_NEXT,0,"factory",NULL}};
static const menuitem_t *menu_stack[4];
static const menuitem_t menu_cal[]={{MT_NEXT,0,NULL,NULL}}, menu_save[]={{MT_NEXT,0,NULL,NULL}}, menu_load_calibration[]={{MT_NEXT,0,NULL,NULL}};
static const menuitem_t menu_grid_sweep[]={{MT_NEXT,0,NULL,NULL}}, menu_sweep_points[2]={{MT_NEXT,0,NULL,NULL},{MT_NEXT,0,NULL,NULL}}, menu_bandwidth[]={{MT_NEXT,0,NULL,NULL}}, menu_power[]={{MT_NEXT,0,NULL,NULL}};
static void menu_back(void){}
static char kp_buf[32];
static int editing=-1;
static uint32_t cal_frequency0=FREQUENCY_MIN,cal_frequency1=FREQUENCY_MAX;
static int cal_sweep_points=SWEEP_POINTS_MAX;
static rf_model_t rf_model=RF_ANTENNA;
static rf_file_t rf_file;
static const char *bands_path;
static bool host_cal=false, host_trace=false, host_launcher=false, settings_session=false;
static h4_mode_id mode_active=H4_MODE_SWR;
static void tune_open(uint16_t data);
static void response_open(void);
static void cable_open(void);
static bool response_frame(bool completed);
static bool cable_frame(bool completed);
static bool tdr_frame(bool completed);
static void tdr_open(uint16_t data);
static bool tune_band_return(void);
static void band_reload(void);
static void input_band_range(uint16_t data,button_t *b);
static void menu_keyboard_acb(uint16_t data,button_t *b);
static void menu_back_cb(uint16_t data);
static void ui_mode_normal(void);
static void ui_mode_keypad(int mode);
static void draw_numeric_input(const char *text);
static void menu_push_submenu(const menuitem_t *m){assert(menu_current_level+1<4);menu_stack[++menu_current_level]=m;menu_invalidate_display();}
static void menu_set_submenu(const menuitem_t *m){menu_stack[menu_current_level]=m;menu_invalidate_display();}
static uint32_t getFrequency(int i){assert(i>=0 && i<sweep_points);return sweep_start+(uint32_t)(((uint64_t)(sweep_stop-sweep_start)*i)/(sweep_points-1));}
static void set_marker_index(int m,int i){assert(m==0 && i>=0 && i<sweep_points);markers[m].index=i;}
static void set_sweep_points(uint16_t n){assert(n>=51&&n<=SWEEP_POINTS_MAX);sweep_points=n;}
static void set_sweep_range(uint32_t a,uint32_t b){assert(a<b);sweep_start=a;sweep_stop=b;}
static void set_area_size(int w,int h){(void)w;(void)h;}
#include "breeze_plot_memory.h"
breeze_plot_memory_t breeze_plot_memory;
static bool host_native_owned,host_response_owned,host_antenna_owned,host_cable_owned,host_tdr_owned;
static bool plot_cache_response_owned(void){return host_response_owned;}
static bool plot_cache_antenna_owned(void){return host_antenna_owned;}
static bool plot_cache_breeze_owned(void){return !host_native_owned && !host_response_owned && !host_antenna_owned && !host_cable_owned && !host_tdr_owned;}
static void plot_cache_set_response(void){if(!host_response_owned){memset(&breeze_plot_memory,0,sizeof(breeze_plot_memory));host_response_owned=true;host_native_owned=false;host_antenna_owned=host_cable_owned=host_tdr_owned=false;}}
static void plot_cache_set_antenna(void){if(!host_antenna_owned){memset(&breeze_plot_memory,0,sizeof(breeze_plot_memory));host_antenna_owned=true;host_native_owned=host_response_owned=host_cable_owned=host_tdr_owned=false;}}
static void plot_cache_set_native(bool native){
  if(host_native_owned==native && !host_response_owned && !host_antenna_owned && !host_cable_owned && !host_tdr_owned)return;
  host_response_owned=host_antenna_owned=host_cable_owned=host_tdr_owned=false;host_native_owned=native;
  memset(&breeze_plot_memory,0,sizeof(breeze_plot_memory));
}
static bool plot_cache_cable_owned(void){return host_cable_owned;}
static void plot_cache_set_cable(void){if(!host_cable_owned){memset(&breeze_plot_memory,0,sizeof(breeze_plot_memory));host_cable_owned=true;host_native_owned=host_response_owned=host_antenna_owned=host_tdr_owned=false;}}
static bool plot_cache_tdr_owned(void){return host_tdr_owned;}
static void plot_cache_set_tdr(void){if(!host_tdr_owned){memset(&breeze_plot_memory,0,sizeof(breeze_plot_memory));host_tdr_owned=true;host_native_owned=host_response_owned=host_antenna_owned=host_cable_owned=false;}}
static unsigned host_flash_requests;
static uint32_t host_flash_start,host_flash_stop;
static void mode_disk_write(bool force){
  if(force){++host_flash_requests;host_flash_start=breeze_plot_memory.response.base.start;host_flash_stop=breeze_plot_memory.response.base.stop;}
}
static void mode_disk_save(bool force){
  if(force){++host_flash_requests;host_flash_start=sweep_start;host_flash_stop=sweep_stop;}
}
static uint32_t get_sweep_frequency(int type){return type==ST_START?sweep_start:sweep_stop;}
static void menu_move_back(bool draw){(void)draw;if(menu_current_level)--menu_current_level;menu_invalidate_display();}
static uint8_t cable_sd_header;
static bool breeze_sd_cal_check(void);
static void mode_open_actions(void){menu_current_level=0;plot_cache_set_native(false);menu_stack[0]=(mode_active==H4_MODE_RESPONSE || mode_active==H4_MODE_ANTENNA_ANALYSIS)?menu_response:mode_active==H4_MODE_CABLE_LOSS?menu_mode_loss_actions:mode_active==H4_MODE_CABLE?menu_mode_cable_actions:mode_active==H4_MODE_TDR?menu_mode_tdr_actions:menu_swr;host_cal=false;host_launcher=false;editing=-1;if(mode_active==H4_MODE_CABLE || mode_active==H4_MODE_TDR)cable_sd_header=breeze_sd_cal_check();}
static void menu_draw(int mask);
static void touch_wait_release(void){}
static bool host_long_push;
static unsigned sim_q_repeats;
static uint16_t btn_wait_release(void){
  if(sim_q_repeats){--sim_q_repeats;return EVT_UP;}
  if(host_long_push){host_long_push=false;return EVT_BUTTON_DOWN_LONG;}return 0;}
static unsigned get_buttons(void){return 0;}
static void chThdSleepMilliseconds(unsigned ms){host_ticks+=ms;}
static int simulated_mv=3980;
static int adc_vbat_read(void){return simulated_mv;}
#define BREEZE_ADAPTIVE_SD 1
#define CH_CFG_ST_FREQUENCY 1000u
#include "breeze_cable_adaptive.h"
static bool menu_is_grid(void){return host_launcher;}
#define BREEZE_LC 1
static bool lc_active;
static void lc_enter(uint16_t data);
static bool lc_frame(void);
static unsigned sim_stack_free=1024;
#ifdef BREEZE_SHOW_STACK
static unsigned breeze_sweep_stack_free(void){return sim_stack_free;}
#endif
static bool sim_no_sd;
#define STA_NOINIT 1
static int disk_status(unsigned drive){assert(!drive);return sim_no_sd?STA_NOINIT:0;}
static const menuitem_t menu_files[]={{MT_NEXT,0,"Files",NULL}};
#define __SD_FILE_BROWSER__
#include "header_shared.inc"
#undef __SD_FILE_BROWSER__
static bool save_ppm(const char *path){
  FILE *fp=fopen(path,"wb"); if(!fp){perror(path);return false;}
  fprintf(fp,"P6\n%d %d\n255\n",LCD_WIDTH,LCD_HEIGHT);
  for(int y=0;y<LCD_HEIGHT;++y)for(int x=0;x<LCD_WIDTH;++x){
    unsigned v=frame[y][x];v=((v&255)<<8)|(v>>8);
    unsigned char rgb[3]={(unsigned char)((v>>11)*255/31),(unsigned char)(((v>>5)&63)*255/63),(unsigned char)((v&31)*255/31)};
    if(fwrite(rgb,1,3,fp)!=3){fclose(fp);return false;}
  }
  return fclose(fp)==0;
}
static void cable_back_cb(uint16_t data){(void)data;menu_move_back(false);}
static unsigned host_screen_captures,host_s2p_exports;
static void h4_save_numbered(bool s2p);
static void h4_capture_screen(void){if(save_ppm("breeze-screenshot.ppm")){++host_screen_captures;puts("Saved breeze-screenshot.ppm");}}
// Hardware boundary for the separate cable OSL menu; actual callback and
// layout code are shared with the firmware. No real SD writes in simulator.
#define CAL_TYPE_COUNT 5
#define CAL_LOAD 0
#define CAL_OPEN 1
#define CAL_SHORT 2
#define CAL_THRU 3
#define CAL_ISOLN 4
static unsigned host_cable_cal_mask, last_button;
static bool host_cable_cal_active;
static bool cable_cal_begin(void){host_cable_cal_mask=0;return host_cable_cal_active=true;}
static bool cable_cal_collect(unsigned data){if(!host_cable_cal_active)return false;host_cable_cal_mask|=1u<<data;return true;}
static bool cable_cal_done(void){if(host_cable_cal_mask!=7)return false;host_cable_cal_active=false;host_cable_cal_mask=0;return true;}
static bool cable_cal_discard(void){host_cable_cal_active=false;host_cable_cal_mask=0;return true;}
static unsigned cable_cal_progress(void){return host_cable_cal_active?host_cable_cal_mask:0;}
static void ui_message_box(const char *header,const char *text,unsigned delay){(void)header;(void)text;(void)delay;}
#include "cable_calibration_menu.inc"
#include "band_shared.inc"
#define BREEZE_RESPONSE_UI 1
#define BREEZE_CABLE_UI 1
#define BREEZE_TDR_UI 1
#include "breeze_graph.inc"
#include "antenna_tune.inc"
/* Hardware boundary only: exercise the exact shared adaptive UI branches. */
static unsigned host_sd_status=BR_SD_ABSENT,host_sd_searches,host_sd_points=76,host_sd_ms=350;
static float host_sd_length=20;
static unsigned host_sd_term=BR_CABLE_TERM_OPEN;
static bool host_sd_result_valid=true;
static bool breeze_sd_cal_check(void){return host_sd_status==BR_SD_USED;}
static unsigned breeze_sd_cable_search(bool measure_vf,float known,breeze_cable_result_t *r,uint16_t *samples) {
  ++host_sd_searches;*samples=0;
  *r=(breeze_cable_result_t){.status=BR_CABLE_CHECK_RANGE};
  if(host_sd_status==BR_SD_USED) {
    *samples=host_sd_points;host_ticks+=host_sd_ms; // demonstration clock, not a measured hardware duration
    *r=(breeze_cable_result_t){.quarter_hz=2473288,.length_m=host_sd_length,.vf_percent=66,
      .z0_ohm=50,.delay_ns=101.08,.valid=15,.termination=host_sd_term,.status=BR_CABLE_OK};
    if(measure_vf)r->length_m=known;else r->vf_percent=known;
    if(!host_sd_result_valid)*r=(breeze_cable_result_t){.status=BR_CABLE_CHECK_REFLECTION};
  }
  return host_sd_status;
}
#include "s2p_common_shared.inc"
#include "frequency_response.inc"
// Exercise the actual load_snp streaming entry point with a mock FatFs read.
// The native-only callbacks are forbidden for these Breeze viewer fixtures.
typedef struct {const char *data;size_t left;unsigned reads,fail_after;} FIL;
typedef int FILINFO,FRESULT;
typedef unsigned UINT;
enum {FR_OK,FR_DISK_ERR,FMT_S2P_FILE};
static FRESULT f_read(FIL *f,void *buf,UINT size,UINT *n){
  if(f->fail_after && f->reads++>=f->fail_after){*n=0;return FR_DISK_ERR;}
  *n=f->left<size?f->left:size;
  memcpy(buf,f->data,*n);f->data+=*n;f->left-=*n;return FR_OK;
}
static void pause_sweep(void){assert(!"native loader called");}
static void set_sweep_frequency(int kind,freq_t f){(void)kind;(void)f;assert(!"native loader called");}
static void request_to_redraw(unsigned mask){(void)mask;assert(!"native loader called");}
static struct {float _electrical_delay[2];uint16_t _sweep_points;} host_snp_props;
static const bool profi_active=false;
#define current_props host_snp_props
#define H4_GRID_MENU 1
#define REDRAW_PLOT 1
#define FILE_LOAD_CALLBACK(name) const char *name(FIL *f,FILINFO *fno,uint8_t format)
#include "s2p_load_shared.inc"
#undef FILE_LOAD_CALLBACK
#undef REDRAW_PLOT
#undef H4_GRID_MENU
#undef current_props

static char host_last_s2p[GRAPH_S2P_HEADER_SIZE];
static void h4_save_numbered(bool s2p){
  assert(s2p);++host_s2p_exports;
  unsigned n=graph_s2p_header(host_last_s2p);
  assert(n==strlen(host_last_s2p) && n<sizeof host_last_s2p);
}
static void check_compact_header(const char *header){
  assert(strstr(header,"! B1 ") && strstr(header,"# Hz S RI R 50\r\n"));
  assert(!strstr(header,"! Axis") && !strstr(header,"! Scale") &&
         !strstr(header,"! Calibration") && !strstr(header,"! Zoom"));
}
static void check_response_s2p(void){
  char header[GRAPH_S2P_HEADER_SIZE];
  unsigned n=graph_s2p_header(header);
  assert(n && n==strlen(header) && n<sizeof header);
  check_compact_header(header);
}
#include "cable_analysis.inc"
/* RF/SD boundary is mocked here; real FFT/calibration tests are separate.
 * Link the real TDR planner, but do not invoke the FFT in this renderer. */
void fft(float a[][2],const uint8_t dir){(void)a;(void)dir;assert(0);}
float breeze_tdr_window_weight(uint32_t k,uint32_t n,uint16_t beta){(void)k;(void)n;(void)beta;assert(0);return 0;}
static unsigned host_tdr_status=BR_SD_USED,host_tdr_scans;
static bool host_tdr_uhf=true,host_tdr_short;
static unsigned breeze_sd_tdr_scan(breeze_tdr_workspace_t *w,unsigned range,unsigned vf,unsigned window){
  (void)window;++host_tdr_scans;
  w->ready=false;memset(w->impulse,0,sizeof w->impulse);
  if(host_tdr_status!=BR_SD_USED)return host_tdr_status;
  assert(breeze_tdr_plan(&w->plan,range,vf,host_tdr_uhf));
  for(unsigned i=0;i<BR_TDR_SAMPLES;++i){float d=i*w->plan.spacing_m-range*.5f;w->impulse[i]=(host_tdr_short?-1:1)*.8f*expf(-d*d/(4*w->plan.spacing_m*w->plan.spacing_m));}
  w->ready=true;return BR_SD_USED;
}
#include "cable_tdr_setup.inc"
static const menuitem_t menu_mode_tdr_actions[]={{MT_CALLBACK,0,"Plot",tdr_open},{MT_NEXT,0,NULL,NULL}};
/* Host storage and input adapters. Band logic and tile geometry above come from ui.c. */
static void band_reload(void){
  band_table=h4_default_bands;band_count=h4_default_band_count;band_source=BAND_DEFAULT;
  if(!bands_path)return;
  FILE *fp=fopen(bands_path,"r");if(!fp){perror(bands_path);band_source=BAND_INVALID;return;}
  char line[H4_BAND_LINE+2];unsigned count=0;bool ok=true,header=false;
  while(fgets(line,sizeof(line),fp)){
    size_t n=strlen(line);if(n && line[n-1]=='\n')line[--n]=0;
    if(n>=H4_BAND_LINE){ok=false;break;}
    if(!header){header=h4_band_header(line);if(!header){ok=false;break;}continue;}
    h4_band_t row;int r=h4_band_parse(line,&row);
    if(r<0 || (r>0 && (row.start<FREQUENCY_MIN || row.stop>FREQUENCY_MAX || !h4_band_append(band_sd,&count,&row)))){ok=false;break;}
  }
  if(ferror(fp))ok=false;
  fclose(fp);
  if(ok && header && count){band_table=band_sd;band_count=count;band_source=BAND_SD;}
  else {band_source=BAND_INVALID;fprintf(stderr,"Invalid bands file; using defaults\n");}
}
static void menu_keyboard_acb(uint16_t data,button_t *b){
  if(b){input_band_range(data,b);return;}
  editing=data;kp_buf[0]=0;menu_invalidate_display();
}
static void ui_mode_normal(void){mode_open_actions();tune_open(0);}
static void ui_mode_keypad(int mode){ui_mode=UI_KEYPAD;editing=mode;kp_buf[0]=0;menu_draw(-1);}
static void draw_numeric_input(const char *text){grid_fill(0,40,480,38,GRID_BG);grid_text(240,57,text,&aa_font_22,455,GRID_TEXT,GRID_BG);}
static void host_show_launcher(void){
  host_launcher=true;ui_mode=UI_MENU;menu_invalidate_display();
}
// Render actual LC control and display code with mock RF/SD boundary.
#define meter (breeze_plot_memory.lc)
static void plot_cache_set_lc(void){plot_cache_set_cable();}
static void breeze_show_launcher(void){
  if(file_view){sweep_mode=(sweep_mode&~(SWEEP_ENABLE|SWEEP_ONCE))|(file_view&3);file_view=0;plot_cache_set_native(false);}
  lc_active=false;host_show_launcher();
}
static bool breeze_usb_storage_active(void){return false;}
#include "breeze_lc.inc"
static bool sim_q_read(uint32_t f,lc_sample *v){
  if(meter.z_plot){
    double omega=2*M_PI*f;
    v->x=omega*4.052847e-9-1/(omega*1e-8);
    v->r=.16;v->mag2=v->r*v->r+v->x*v->x;
    return true;
  }
  double mhz=f*1.e-6,w=2*M_PI*mhz,r=.38+.82*sqrt(mhz),x=w*4.7;
  double a=1-w*.000005*x,b=w*.000005*r;
  v->r=r/(a*a+b*b);v->x=(x*a-r*b)/(a*a+b*b);return true;
}
static void lc_refresh(void){
  meter.first=false;meter.cal=true;meter.ready=true;meter.notice[0]=0;
  if(meter.plot)lc_q_scan(&meter,sim_q_read);
}
static bool lc_track(void){return true;}
static void lc_reset_adapter(void){meter.mask=0;meter.ready=false;}
#include "lc_meter.inc"
static void host_open_mode(h4_mode_id id){
  mode_active=id;mode_open_actions();ui_mode=UI_MENU;
}
static void menu_back_cb(uint16_t data){(void)data;
  if(!band_back_apply())return;
  if(menu_current_level)menu_move_back(false);else host_show_launcher();
}
static int menu_count(const menuitem_t *m){int n=0;while(m[n].type!=MT_NEXT)++n;return n+(m[n].reference!=NULL);}
static void menu_draw(int mask){
  (void)mask;
  const menuitem_t *m=menu_stack[menu_current_level];
  grid_fill(0,0,480,320,GRID_BG);
  if(host_launcher && ui_mode!=UI_KEYPAD){
    breeze_header_begin("Measurements",36);
    const char *names[]={"Antenna SWR","Multi Band SWR","Frequency response"};
    for(int i=0;i<3;++i){int y=42+i*86;grid_fill(7,y,466,80,GRID_BORDER);grid_fill(8,y+1,464,78,GRID_TILE);grid_text(240,y+40,names[i],&aa_font_22,450,GRID_TEXT,GRID_TILE);}
    return;
  }
  if(editing>=0){
    const char *label=editing==KM_SET_MIN?"Set MIN":editing==KM_SET_MAX?"Set MAX":editing==KM_BAND_EXPANSION?"Expansion (%)":editing==KM_BAND_START?"Start (Hz)":"Stop (Hz)";
    breeze_header_begin(label,36);
    grid_text(240,57,kp_buf[0]?kp_buf:"Enter value",&aa_font_22,455,GRID_TEXT,GRID_BG);
    if(ui_mode==UI_KEYPAD){
      const char *keys[]={"7","8","9","-","4","5","6",".","1","2","3","Del","Cancel","0","OK",""};
      for(int i=0;i<15;++i){int x=7+(i%4)*118,y=83+(i/4)*58;grid_fill(x,y,112,53,GRID_TILE);grid_text(x+56,y+26,keys[i],&aa_font_22,108,GRID_TEXT,GRID_TILE);}return;
    }
    const char *keys[]={"7","8","9","4","5","6","1","2","3","Cancel","0","OK"};
    for(int i=0;i<12;++i){int x=7+(i%3)*157,y=83+(i/3)*58;grid_fill(x,y,152,53,GRID_TILE);grid_text(x+76,y+26,keys[i],&aa_font_22,148,GRID_TEXT,GRID_TILE);}return;
  }
  if(host_cal){breeze_header_begin(breeze_osl()?"Calibration (OSL)":"Calibration (SOLT)",36);grid_text(240,95,(cal_status&CALSTAT_APPLY)?"Correction enabled":"Correction disabled",&aa_font_22,460,GRID_TEXT,GRID_BG);grid_text(240,145,"Click to toggle simulated CAL",&aa_font_17,460,GRID_TEXT,GRID_BG);grid_text(240,280,"Back",&aa_font_22,460,GRID_TEXT,GRID_BG);return;}
  const char *title=m==menu_cable_calibration?(lc_active?"LC OSL Adv.":cable_cal_title):m==menu_mode_cable_actions?"Cable Analysis":m==menu_mode_tdr_actions?"Cable TDR":m==menu_mode_loss_actions?"Cable Loss":m==menu_loss_length?"Cable length":m==menu_response?(mode_active==H4_MODE_ANTENNA_ANALYSIS?"Antenna analysis":"Frequency response"):m==menu_swr?(mode_active==H4_MODE_MULTI?"Multi Band SWR":"Antenna SWR"):m==menu_band_range?"Band range":"Select bands";
  if(m==band_picker){
    breeze_header_begin("",36);breeze_header_title(title,10,320);
    char range[48];plot_printf(range,sizeof(range),"%qHz - %qHz",band_draft.start,band_draft.stop);
    int w=aa_width(&aa_font_13,range);if(w>320)w=320;
    grid_text(10+w/2,27,range,&aa_font_13,w,GRID_SECONDARY,BREEZE_HEADER_BG);
  }else breeze_header_begin(title,36);
  int count=menu_count(m);
  for(int i=0;i<count;++i){sub_rect_t r=sub_rect(i,count);button_t b={.icon=BUTTON_ICON_NONE};
    const menuitem_t *item=m+i;
    bool disabled=loss_menu_disabled(item) || cable_cal_menu_disabled(item) || (m==menu_response && i==2 && mode_active==H4_MODE_ANTENNA_ANALYSIS && antenna_graph()==3);
    if(item->type==MT_ADV_CALLBACK){
      ((void(*)(uint16_t,button_t*))item->reference)(item->data,&b);
      if(m==menu_cable_calibration && !b.label[0])snprintf(b.label,sizeof(b.label),"%s",item->label);
    }else snprintf(b.label,sizeof(b.label),"%s",item->type==MT_NEXT?"Back":item->label);
    if((m==menu_swr || m==menu_response) && i==0)sub_sweep_label(b.label,sizeof(b.label),r.w-16);
    if(m==menu_mode_loss_actions && i==0)plot_printf(b.label,sizeof(b.label),"Frequency range\n%qHz - %qHz",sweep_start,sweep_stop);
    bool back=item->type==MT_NEXT || item->reference==(const void*)menu_back_cb || item->reference==(const void*)cable_back_cb || item->reference==(const void*)cable_cal_back_cb || (item->reference==(const void*)menu_band_page_cb && item->data==0);
    pixel_t bg=back?GRID_EXIT:GRID_TILE,fg=disabled?GRID_SECONDARY:GRID_TEXT;
    if(back)strcpy(b.label,S_LARROW " Back");
    if(item->reference==(const void*)menu_show_bands_cb)strcpy(b.label,band_visibility.draft?"Show bands\nON":"Show bands\nOFF");
    unsigned band_state=band_tile_state(item);
    if(m==menu_cable_calibration)band_state=cable_cal_tile_state(i);
    if(band_state){
      bg=band_state==3?breeze_theme.cal_next_bg:band_state==2?GRID_BAND_SELECTED_BG:GRID_BAND_UNSELECTED_BG;
      fg=band_state==3?breeze_theme.cal_next_text:band_state==2?GRID_BAND_SELECTED_TEXT:GRID_BAND_UNSELECTED_TEXT;
    }
    int edge=m==menu_cable_calibration && i==selection?2:1;
    grid_fill(r.x,r.y,r.w,r.h,edge==2?GRID_HIGHLIGHT:GRID_BORDER);
    grid_fill(r.x+edge,r.y+edge,r.w-2*edge,r.h-2*edge,bg);
    if(b.icon>=0){grid_fill(r.x+8,r.y+r.h/2-7,14,14,GRID_GREEN);if(!b.icon)grid_fill(r.x+10,r.y+r.h/2-5,10,10,bg);}
    if(band_state)
      grid_text(r.x+r.w/2,r.y+r.h/2,b.label,band_tile_font(b.label,r.w-16,r.h-4),r.w-16,fg,bg);
    else sub_label(r,b.label,r.x+(b.icon>=0?27:8),r.x+r.w-8,bg,fg,((m==menu_mode_loss_actions && i==6)||(m==menu_mode_cable_actions&&i==4))?GRID_SECONDARY:fg);
  }
}
static void select_band(int i){
  multi_leave();mode_active=H4_MODE_SWR;
  band_index=i;band_last_mask=UINT32_C(1)<<i;
  bool ok=h4_band_range(band_table,band_count,band_last_mask,band_last_expansion,FREQUENCY_MIN,FREQUENCY_MAX,&band_last);assert(ok);
  band_last_manual=false;band_applied=true;set_sweep_range(band_last.start,band_last.stop);mode_open_actions();tune_open(0);
}
static void simulate_measurements(void){
  double center=((double)band_table[band_index].start+band_table[band_index].stop)/2;
  if(band_applied && band_last_mask){for(unsigned j=0;j<band_count;++j)if(band_last_mask&(UINT32_C(1)<<j)){center=((double)band_table[j].start+band_table[j].stop)/2;break;}}
  for(int i=0;i<sweep_points;++i){
    float out[4];rf_sample(rf_model,&rf_file,getFrequency(i),center*(1.0+detune),resistance,out);
    memcpy(measured[0][i],out,2*sizeof(float));memcpy(measured[1][i],out+2,2*sizeof(float));
  }
}
static void tick(void){
  if(ui_mode==UI_MULTI){simulate_measurements();ui_tune_frame(true);}
  else if(ui_mode==UI_TUNE){simulate_measurements();ui_tune_frame(true);if(!at.ready)ui_tune_frame(true);}
  else if(ui_mode==UI_RESPONSE){simulate_measurements();ui_tune_frame(true);if(!breeze_plot_memory.response.ready){simulate_measurements();ui_tune_frame(true);}}
  else if(ui_mode==UI_TDR)ui_tune_frame(false);
}
static bool file_range(void){
  double lo=fmax(FREQUENCY_MIN,ceil(rf_file.points[0].f)),hi=fmin(FREQUENCY_MAX,floor(rf_file.points[rf_file.count-1].f));
  if(lo>=hi){fprintf(stderr,"Touchstone has no usable range within instrument limits\n");return false;}
  multi_leave();mode_active=H4_MODE_SWR;band_applied=false;band_last_mask=0;set_sweep_range((uint32_t)lo,(uint32_t)hi);mode_open_actions();tune_open(0);return true;
}
static bool init(void){band_reload();band_index=0;for(unsigned i=0;i<band_count;++i)if(!strcmp(band_table[i].name,"20m")){band_index=i;break;}
  select_band(band_index);if(rf_model==RF_FILE&&!file_range())return false;tick();return true;}
static void change_setting(bool limit){
  tune_setting(limit,NULL);menu_invalidate_display();if(ui_mode==UI_TUNE){at.fresh=true;tick();}else if(ui_mode==UI_MULTI){mb.full=true;multi_draw();}else menu_draw(-1);
}
static void edit_key(int k){
  if(ui_mode==UI_KEYPAD){
    if(k==10 || k==11){response_scale_keypad_done(editing==KM_SET_MAX,k==11);if(ui_mode!=UI_KEYPAD)editing=-1;return;}
    size_t n=strlen(kp_buf);
    if(k==12 && n<10 && !strchr(kp_buf,'.')){kp_buf[n]='.';kp_buf[n+1]=0;}
    else if(k==13 && n<10){if(kp_buf[0]=='-')memmove(kp_buf,kp_buf+1,n);else{memmove(kp_buf+1,kp_buf,n+1);kp_buf[0]='-';}}
    else if(k==-1 && n)kp_buf[n-1]=0;
    else if(k>=0 && k<=9 && n<10){kp_buf[n]='0'+k;kp_buf[n+1]=0;}
    menu_draw(-1);return;
  }
  if(k==10){editing=-1;}else if(k==11){input_band_range(editing,NULL);editing=-1;}
  else if(k==-1){size_t n=strlen(kp_buf);if(n)kp_buf[n-1]=0;}
  else if(k>=0 && k<=9 && strlen(kp_buf)<10){size_t n=strlen(kp_buf);kp_buf[n]='0'+k;kp_buf[n+1]=0;}
  menu_draw(-1);
}
static void click(int x,int y){
  if(ui_mode==UI_KEYPAD){if(x>=7 && x<479 && y>=83 && y<315){const int keys[]={7,8,9,13,4,5,6,12,1,2,3,-1,10,0,11,-2};edit_key(keys[(y-83)/58*4+(x-7)/118]);}return;}
  if(ui_mode==UI_RESPONSE){response_touch(x,y);tick();return;}
  if(ui_mode==UI_TDR){tdr_touch(x,y);tick();return;}
  if(ui_mode==UI_TUNE){tune_touch(x,y);tick();return;}
  if(ui_mode==UI_MULTI){multi_touch(x,y);tick();return;}
  if(host_launcher){
    if(x>=7 && x<473){if(y>=42 && y<122)host_open_mode(H4_MODE_SWR);else if(y>=128 && y<208)host_open_mode(H4_MODE_MULTI);else if(y>=214 && y<294)host_open_mode(H4_MODE_RESPONSE);}
    menu_draw(-1);return;
  }
  if(editing>=0){if(x>=7 && x<478 && y>=83 && y<315){const int keys[]={7,8,9,4,5,6,1,2,3,10,0,11};edit_key(keys[(y-83)/58*3+(x-7)/157]);}return;}
  if(host_cal){if(y>240)host_cal=false;else cal_status^=CALSTAT_APPLY;menu_draw(-1);return;}
  const menuitem_t *m=menu_stack[menu_current_level];int i=sub_hit_test(x,y,menu_count(m));if(i<0)return;
  if(loss_menu_disabled(m+i) || cable_cal_menu_disabled(m+i) || (m==menu_response && i==2 && mode_active==H4_MODE_ANTENNA_ANALYSIS && antenna_graph()==3))return;
  const menuitem_t *item=m+i;
  if(item->type==MT_ADV_CALLBACK)((void(*)(uint16_t,button_t*))item->reference)(item->data,NULL);
  else if(item->type==MT_CALLBACK)((void(*)(uint16_t))item->reference)(item->data);
  else if(item->type==MT_NEXT)menu_move_back(false);
  else if(item->type==MT_SUBMENU)host_cal=true;
  if(ui_mode==UI_MENU)menu_draw(-1);else tick();
}
/* Host-only diagnostic view for both channels; not the Breeze plot.c UI. */
static void trace_dot(int x,int y,pixel_t color){if(x>=35&&x<=469&&y>=48&&y<=272)frame[y][x]=color;}
static void trace_segment(int x,int y,int x1,int y1,pixel_t color){
  int dx=abs(x1-x),sx=x<x1?1:-1,dy=-abs(y1-y),sy=y<y1?1:-1,err=dx+dy;
  for(;;){trace_dot(x,y,color);if(x==x1&&y==y1)break;int e=2*err;if(e>=dy){err+=dy;x+=sx;}if(e<=dx){err+=dx;y+=sy;}}
}
static void trace_preview(void){
  simulate_measurements();grid_fill(0,0,480,320,GRID_BG);
  grid_text(240,18,"Host diagnostic: S11 / S21",&aa_font_22,470,GRID_TEXT,GRID_BG);
  for(int j=0;j<=6;++j){int y=48+j*224/6;grid_fill(35,y,435,1,AT_RULE);char b[12];snprintf(b,sizeof(b),"%d",-10*j);at_text(2,y,b,&aa_font_13,GRID_SECONDARY,GRID_BG);}
  for(int j=0;j<=10;++j)grid_fill(35+j*434/10,48,1,225,AT_RULE);
  for(int ch=0;ch<2;++ch){int px=-1,py=0;pixel_t color=ch?GRID_GREEN:AT_YELLOW;
    if(ch && (rf_model==RF_ANTENNA||rf_model==RF_CABLE||rf_model==RF_OPEN||rf_model==RF_SHORT||rf_model==RF_LOAD))continue;
    for(int i=0;i<sweep_points;++i){double m=hypot(measured[ch][i][0],measured[ch][i][1]);if(!isfinite(m)){px=-1;continue;}
      double db=m>0?20*log10(m):-60;int y=48+(int)(fmin(60,fmax(0,-db))*224/60);int x=35+i*434/(sweep_points-1);if(px>=0)trace_segment(px,py,x,y,color);px=x;py=y;}
  }
  char b[48];plot_printf(b,sizeof(b),"%qHz",sweep_start);at_text(35,283,b,&aa_font_13,GRID_SECONDARY,GRID_BG);plot_printf(b,sizeof(b),"%qHz",sweep_stop);at_text(469-aa_width(&aa_font_13,b),283,b,&aa_font_13,GRID_SECONDARY,GRID_BG);
  at_text(35,305,"S11 dB",&aa_font_13,AT_YELLOW,GRID_BG);at_text(130,305,"S21 dB",&aa_font_13,GRID_GREEN,GRID_BG);grid_text(370,305,"T / Esc: return",&aa_font_13,200,GRID_TEXT,GRID_BG);
}
static bool compare_full(void){
  memcpy(reference,frame,sizeof(frame));menu_invalidate_display();at.dirty=true;tune_background();tune_status();char s[28];plot_printf(s,sizeof(s),"%qHz",at.start);at_text(7,280,s,&aa_font_13,GRID_SECONDARY,AT_BG);plot_printf(s,sizeof(s),"%qHz",at.stop);at_text(473-aa_width(&aa_font_13,s),280,s,&aa_font_13,GRID_SECONDARY,AT_BG);tune_update();
  if(memcmp(reference,frame,sizeof(frame))){unsigned n=0;for(int y=0;y<LCD_HEIGHT;++y)for(int x=0;x<LCD_WIDTH;++x)n+=reference[y][x]!=frame[y][x];fprintf(stderr,"Redraw mismatch: %u pixels (M1=%d, zoom=%u)\n",n,markers[0].index,at.zoom);return false;}return true;
}
/* Verify the shared renderer, not merely agreement between two redraws. */
static bool test_band_overlays(void){
  static const h4_band_t custom[]={
    {6000000u,16000000u,"Wide sweep",false},
    {6900000u,7200000u,"40m EU",true},
    {10100000u,10150000u,"30m",false},
    {14000000u,14350000u,"20m",true},
  };
  band_table=h4_default_bands;band_count=h4_default_band_count;band_index=6;
  band_applied=false;band_last_mask=0;rf_model=RF_LOAD;
  set_sweep_range(6000000u,16000000u);tune_open(0);tick();
  assert(at.band<0);
  assert(frame[AT_GY+1][tune_x(7100000u)]==AT_BAND);
  assert(frame[AT_GY+1][tune_x(10125000u)]==AT_BAND);
  assert(frame[AT_GY+1][tune_x(14200000u)]==AT_BAND);
  assert(frame[AT_GY+1][tune_x(12000000u)]==AT_GRAPH);
  bool ok=compare_full();
  band_visibility.applied=false;tune_graph(markers[0].index,tune_limits[tune_limit]/10.0f);
  assert(frame[AT_GY+1][tune_x(7100000u)]==AT_GRAPH);
  band_visibility.applied=true;tune_graph(markers[0].index,tune_limits[tune_limit]/10.0f);
  assert(frame[AT_GY+1][tune_x(7100000u)]==AT_BAND);
  // Custom names, Quick=false, no selection, and a clipped Zoom view.
  band_table=custom;band_count=sizeof(custom)/sizeof(custom[0]);band_index=3;
  set_sweep_range(6000000u,16000000u);tune_open(0);tick();
  assert(frame[AT_GY+1][tune_x(6950000u)]==AT_BAND);
  assert(frame[AT_GY+1][tune_x(10125000u)]==AT_BAND);
  assert(frame[AT_GY+1][tune_x(12000000u)]==AT_GRAPH);
  tune_move(tune_nearest(14000000u));tick();
  for(int z=0;z<2;++z){tune_zoom();tick();ok=compare_full()&&ok;}
  assert(at.zoom==4 && frame[AT_GY+1][tune_x(14200000u)]==AT_BAND);
  // A range beginning inside a band must shade from the first graph column.
  set_sweep_range(14100000u,15000000u);tune_open(0);tick();
  assert(frame[AT_GY+1][AT_GX]==AT_BAND);
  assert(frame[AT_GY+1][tune_x(14500000u)]==AT_GRAPH);
  ok=compare_full()&&ok;
  printf("Automatic band overlays / clipping: %s\n",ok?"PASS":"FAIL");return ok;
}
static void test_header(void){
  int flags=cal_status,power=cal_power,oldmv=simulated_mv,points=cal_sweep_points;
  uint32_t f0=cal_frequency0,f1=cal_frequency1;
  cal_frequency0=sweep_start;cal_frequency1=sweep_stop;cal_sweep_points=sweep_points;
  cal_power=current_props._power;cal_status=SIM_FULL_CAL;
  assert(breeze_cal_state()==BREEZE_CAL_OK);
  for(unsigned bit=1;bit<=CALSTAT_APPLY;bit<<=1) if(SIM_FULL_CAL&bit){
    cal_status=SIM_FULL_CAL&~bit;assert(breeze_cal_state()==BREEZE_CAL_OFF);
  }
  h4_mode_id old_id=mode_active;
  cal_status=SIM_FULL_CAL&~(CALSTAT_ET|CALSTAT_EX);
  mode_active=H4_MODE_CABLE_LOSS;
  h4_mode_range *loss=h4_mode_range_for(mode_active);
  unsigned old_method=loss->swr_limit;loss->swr_limit=0;
  assert(breeze_cal_state()==BREEZE_CAL_OK);
  loss_method_acb(0,NULL);assert(breeze_cal_state()==BREEZE_CAL_S21 && !(cal_status&CALSTAT_APPLY));
  loss_method_acb(0,NULL);assert(breeze_cal_state()==BREEZE_CAL_OK);
  loss->swr_limit=old_method;
  mode_active=H4_MODE_RESPONSE;assert(breeze_cal_state()==BREEZE_CAL_S21);
  breeze_cal_sync(true);assert(!(cal_status&CALSTAT_APPLY));
  breeze_header_status(true);assert(frame[4][337]==BREEZE_STATUS_RED);
  mode_active=H4_MODE_SWR;breeze_cal_sync(true);
  mode_active=H4_MODE_SWR;assert(breeze_cal_state()==BREEZE_CAL_OK);
  mode_active=H4_MODE_MULTI;assert(breeze_cal_state()==BREEZE_CAL_OK);
  mode_active=H4_MODE_ANTENNA_ANALYSIS;assert(breeze_cal_state()==BREEZE_CAL_OK);
  mode_active=old_id;
  cal_status=SIM_FULL_CAL;cal_sweep_points--;
  assert(breeze_cal_state()==BREEZE_CAL_INT);cal_sweep_points++;
  cal_frequency0--;cal_frequency1++;assert(breeze_cal_state()==BREEZE_CAL_INT);
  cal_frequency0++;cal_frequency1--;
  breeze_header_begin("Test",36);assert(frame[4][337]==BREEZE_HEADER_BG);
  unsigned n=pixels_written;breeze_header_status(false);assert(n==pixels_written);
  cal_status|=CALSTAT_INTERPOLATED;assert(breeze_cal_state()==BREEZE_CAL_INT);
  breeze_header_status(false);assert(frame[4][337]==BREEZE_HEADER_BG);
  cal_power++;assert(breeze_cal_state()==BREEZE_CAL_PWR);
  breeze_header_status(false);assert(frame[4][337]==BREEZE_STATUS_ORANGE);
  cal_status&=~CALSTAT_APPLY;assert(breeze_cal_state()==BREEZE_CAL_PWR);
  cal_status&=~CALSTAT_EX;assert(breeze_cal_state()==BREEZE_CAL_OFF);
  breeze_header_status(false);assert(frame[4][337]==BREEZE_STATUS_RED);
  cal_status=SIM_FULL_CAL;cal_power=current_props._power;
  cal_frequency0++;assert(breeze_cal_state()==BREEZE_CAL_OFF);cal_frequency0--;
  cal_status&=~CALSTAT_APPLY;assert(breeze_cal_state()==BREEZE_CAL_OFF);
  simulated_mv=4100;breeze_header_status(false);assert(frame[11][466]==BREEZE_BAT_GREEN);
  simulated_mv=3300;breeze_header_status(false);assert(frame[11][466]==BREEZE_HEADER_BG);
  cal_status=flags;cal_power=power;cal_frequency0=f0;cal_frequency1=f1;cal_sweep_points=points;simulated_mv=oldmv;
  at.fresh=true;tick();
  // Runtime palette roles must be read by the shared header, not captured
  // as compile-time constants. A full repaint is required after a change.
  pixel_t old_off=breeze_theme.cal_off;
  int old_flags=cal_status;
  breeze_theme.cal_off=RGB565(180,20,50);
  cal_status=0;
  breeze_header_status(true);
  assert(frame[4][337]==RGB565(180,20,50));
  breeze_theme.cal_off=old_off;cal_status=old_flags;
  breeze_header_status(true);
  // Launcher hides CAL even if its value changes, but battery updates continue.
  int oldmode=ui_mode;bool oldlauncher=host_launcher;
  ui_mode=UI_MENU;host_launcher=true;cal_status=0;simulated_mv=4100;
  breeze_header_begin("Measurements",36);
  assert(breeze_header_cal==BREEZE_CAL_HIDDEN && frame[4][337]==BREEZE_HEADER_BG);
  assert(frame[11][466]==BREEZE_BAT_GREEN);
  n=pixels_written;cal_status=SIM_FULL_CAL;breeze_header_status(false);assert(n==pixels_written);
  simulated_mv=3300;breeze_header_status(false);assert(frame[11][466]==BREEZE_HEADER_BG);
  assert(frame[4][337]==BREEZE_HEADER_BG);
  host_launcher=false;cal_status=0;breeze_header_status(false);
  assert(frame[4][337]==BREEZE_STATUS_RED);
  sim_no_sd=true;
  breeze_header_status(false);
  assert(sd_badge_x==20+aa_width(&aa_font_17,"Measurements"));
  assert(frame[5][sd_badge_x]==RGB565(255,255,0)&&frame[4][337]==BREEZE_STATUS_RED);
  n=pixels_written;breeze_header_status(false);assert(n==pixels_written);
  sim_no_sd=false;breeze_header_status(false);
  assert(frame[5][sd_badge_x]==BREEZE_HEADER_BG&&frame[4][337]==BREEZE_STATUS_RED);
  // Cable tools must not inherit the previous mode's calibration.
  const menuitem_t *oldmenu=menu_stack[menu_current_level];
  const menuitem_t *hidden[]={menu_config,menu_theme,menu_reset_adv,menu_files};
  for(unsigned i=0;i<4;i++){
    settings_session=hidden[i]!=menu_files;
    menu_stack[menu_current_level]=hidden[i];
    breeze_header_status(false);
    assert(breeze_header_cal==BREEZE_CAL_HIDDEN && frame[4][337]==BREEZE_HEADER_BG);
  }
  ui_mode=UI_BROWSER;
  breeze_header_begin("Files / microSD",36);
  assert(breeze_header_cal==BREEZE_CAL_HIDDEN);
  ui_mode=UI_MENU;menu_stack[menu_current_level]=oldmenu;
  breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_OFF);
  h4_mode_id oldid=mode_active;unsigned oldsd=cable_sd_header;
  const h4_mode_id modes[]={H4_MODE_SWR,H4_MODE_CABLE,H4_MODE_TDR,H4_MODE_CABLE_LOSS};
  for(unsigned i=0;i<sizeof modes/sizeof *modes;++i) {
    mode_active=modes[i];menu_stack[menu_current_level]=menu_mode_cable;
    for(cable_sd_header=0;cable_sd_header<3;++cable_sd_header) {
      breeze_header_status(false);
      assert(breeze_header_cal==BREEZE_CAL_HIDDEN && frame[4][337]==BREEZE_HEADER_BG);
    }
    if(i==3) {
      menu_stack[menu_current_level]=menu_mode_loss_actions;
      for(cable_sd_header=0;cable_sd_header<3;++cable_sd_header){
        breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_OFF);
      }
    } else if(i) {
      menu_stack[menu_current_level]=menu_mode_cable_actions;cable_sd_header=2;
      breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_HIDDEN);
      cable_sd_header=0;breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_CA_BAD);
      cable_sd_header=1;breeze_header_status(false);
      assert(breeze_header_cal==BREEZE_CAL_CA_OK);
    }
  }
  mode_active=oldid;cable_sd_header=oldsd;menu_stack[menu_current_level]=oldmenu;
  host_launcher=oldlauncher;ui_mode=oldmode;cal_status=flags;simulated_mv=oldmv;
  breeze_header_status(true);
  puts("Shared status header / calibration states / battery / launcher and Cable tools hidden / pending cable checks: PASS");
}
// Keep the full existing SWR format, including the two-dash placeholder.
static void test_swr_digits(void) {
  static const char *const values[]={"1.00","1.25","1.99","8.88","9.99","10.0","99.9","100.0","999.9","--","1.11"};
  const pixel_t sentinel=RGB565(45,67,89);
  for(int y=0;y<LCD_HEIGHT;++y) for(int x=0;x<LCD_WIDTH;++x) frame[y][x]=sentinel;
  menu_invalidate_display();
  for(unsigned i=0;i<sizeof(values)/sizeof(values[0]);++i) {
    at_digits(values[i],GRID_TEXT);
    bool visible=false;
    for(int y=0;y<LCD_HEIGHT;++y) for(int x=0;x<LCD_WIDTH;++x) {
      if(x>=AT_DIGIT_X && x<AT_DIGIT_X+AT_DIGIT_W && y>=AT_DIGIT_Y && y<AT_DIGIT_Y+AT_DIGIT_H)
        visible|=frame[y][x]==GRID_TEXT;
      else assert(frame[y][x]==sentinel);
    }
    assert(visible);
    memcpy(reference,frame,sizeof(frame));
    unsigned n=pixels_written;
    at_digits(values[i],GRID_TEXT);
    assert(n==pixels_written);
    menu_invalidate_display();
    at_digits(values[i],GRID_TEXT);
    assert(!memcmp(reference,frame,sizeof(frame)));
  }
  menu_invalidate_display();
  at.fresh=true;tick();tick();
  puts("SWR single raster / fit / redraw: PASS");
}
static bool compare_multi_full(void){
  memcpy(reference,frame,sizeof(frame));mb.full=true;multi_draw();
  return memcmp(reference,frame,sizeof(frame))==0;
}
static void test_multi(void){
  assert(multi_segments(100)==5 && multi_segments(120)==5 && multi_segments(121)==4);
  assert(multi_segments(150)==4 && multi_segments(151)==3 && multi_segments(200)==3);
  assert(multi_segments(201)==2 && multi_segments(250)==2 && multi_segments(251)==1);
  assert(multi_segments(300)==1 && multi_segments(301)==0 && multi_segments(499)==0 && multi_segments(500)==0);
  if(band_count<2)return;
  uint32_t mask=0;unsigned n=0;
  for(unsigned i=0;i<band_count && n<10;++i)if(band_table[i].quick){mask|=UINT32_C(1)<<i;++n;}
  if(n<2){mask=3;n=2;}
  band_last_mask=mask;band_last_manual=false;band_applied=true;
  assert(h4_band_range(band_table,band_count,mask,band_last_expansion,FREQUENCY_MIN,FREQUENCY_MAX,&band_last));
  h4_range_t original=band_last;set_sweep_range(original.start,original.stop);
  // The same band selection must not select the screen: the active mode does.
  unsigned writes=host_flash_requests;
  host_open_mode(H4_MODE_SWR);click(350,280);assert(ui_mode==UI_TUNE && !mb.active);
  assert(host_flash_requests==writes+1&&host_flash_start==original.start&&host_flash_stop==original.stop);
  assert(sweep_start==original.start && sweep_stop==original.stop);
  tune_menu(false);click(100,280);assert(host_launcher);
  click(240,168);assert(mode_active==H4_MODE_MULTI && !host_launcher);
  rf_model=RF_LOAD;
  click(350,280);assert(ui_mode==UI_MULTI && mb.count==n);
  assert(host_flash_requests==writes+2&&host_flash_start==original.start&&host_flash_stop==original.stop);
  unsigned first=mb.list[0];
  // The host click consumes the first (discarded) frame after changing range.
  assert(mb.scan==0 && !mb.result[first].swr);
  tick();assert(mb.scan==1 && mb.result[first].swr==100);
  assert(compare_multi_full());
  rf_model=RF_OPEN;unsigned second=mb.list[1];tick();
  assert(mb.result[second].swr==MB_HIGH && compare_multi_full());
  // 4.99 is still numeric; 5.0 and above are HIGH. Missing samples are not HIGH.
  for(int i=0;i<sweep_points;++i){measured[0][i][0]=0.666f;measured[0][i][1]=0;}
  multi_collect();assert(mb.result[mb.list[mb.scan]].swr<MB_HIGH);
  for(int i=0;i<sweep_points;++i){measured[0][i][0]=0.668f;measured[0][i][1]=0;}
  multi_collect();assert(mb.result[mb.list[mb.scan]].swr==MB_HIGH);
  for(int i=0;i<sweep_points;++i){measured[0][i][0]=NAN;measured[0][i][1]=NAN;}
  multi_collect();assert(!mb.result[mb.list[mb.scan]].swr);
  multi_draw();
  // The scanning marker follows the selected range and wraps back to zero.
  for(unsigned k=0;k<n*2;++k){tick();assert(compare_multi_full());}
  if(n>MB_ROWS){while(mb.scan<MB_ROWS)tick();assert(mb.top>0);}
  // H4 lever direction matches the other firmware menus.
  multi_select(0);
  multi_lever(EVT_UP);assert(mb.selected==1);
  multi_lever(EVT_DOWN);assert(mb.selected==0);
  // The touchscreen arrows still navigate in their labelled direction.
  multi_touch(260,300);assert(mb.selected==1);
  multi_touch(143,300);assert(mb.selected==0);
  multi_select(n-1);unsigned top=mb.top,scan=mb.scan;
  for(unsigned k=0;k<n;++k){tick();assert(mb.top==top && compare_multi_full());}
  assert(mb.scan==scan && mb.selected==n-1);
  unsigned id=mb.list[mb.selected];
  breeze_multi_state_t saved_multi=mb;
  multi_lever(EVT_BUTTON_SINGLE_CLICK);tick();
  assert(!memcmp(saved_multi.result,mb.result,sizeof(mb.result)));
  assert(ui_mode==UI_TUNE && mb.detail && at.band==(int)id && at.zoom==1);
  assert(band_last_mask==mask && band_last.start==original.start && band_last.stop==original.stop);
  tune_zoom();tick();tune_menu(false);tick();
  assert(ui_mode==UI_MULTI && !mb.detail && mb.selected==n-1 && mb.scan==scan);
  assert(!memcmp(saved_multi.result,mb.result,sizeof(mb.result)));
  assert(compare_multi_full());
  assert(host_flash_requests==writes+2); // scans, zoom, detail and Back never persist
  multi_back();assert(ui_mode==UI_MENU && !mb.active && sweep_start==original.start && sweep_stop==original.stop && band_last_mask==mask);
  // One selected band stays in the overview and scans repeatedly.
  band_last_mask=1;band_last_manual=false;band_applied=true;
  assert(h4_band_range(band_table,band_count,1,band_last_expansion,FREQUENCY_MIN,FREQUENCY_MAX,&band_last));
  set_sweep_range(band_last.start,band_last.stop);
  tune_open(0);assert(ui_mode==UI_MULTI && mb.count==1);rf_model=RF_LOAD;
  tick();tick();tick();assert(mb.scan==0 && mb.result[0].swr==100 && compare_multi_full());
  multi_open();assert(ui_mode==UI_TUNE && mb.detail);tune_menu(false);assert(ui_mode==UI_MULTI && mb.count==1);
  multi_back();assert(ui_mode==UI_MENU);
  // No selected bands: show an empty overview, never index a nonexistent row.
  band_last_mask=0;band_last_manual=true;
  tune_open(0);assert(ui_mode==UI_MULTI && mb.count==0);
  tick();multi_lever(EVT_UP);multi_lever(EVT_DOWN);multi_lever(EVT_BUTTON_SINGLE_CLICK);multi_touch(420,302);
  assert(ui_mode==UI_MULTI && compare_multi_full());multi_back();assert(ui_mode==UI_MENU);
  host_open_mode(H4_MODE_SWR);click(350,280);assert(ui_mode==UI_TUNE && !mb.active);
  puts("Mode-specific Plot dispatch / single band / empty selection: PASS");
  rf_model=RF_ANTENNA;select_band(band_count>6?6:0);tick();
  printf("Multi Band SWR: thresholds / cyclic scan / selection / resume / redraw: PASS (state %zu B)\n",sizeof(mb));
}
static void test_shared_workspace(void){
  // Native bytes can look like active SWR state. Cleanup must not interpret them.
  plot_cache_set_native(true);
  memset(&breeze_plot_memory,0x01,sizeof(breeze_plot_memory));
  uint32_t lo=sweep_start,hi=sweep_stop;
  multi_leave();tune_restore_range();
  assert(sweep_start==lo && sweep_stop==hi);
  for(size_t i=0;i<sizeof(breeze_plot_memory);++i)
    assert(((const unsigned char *)&breeze_plot_memory)[i]==1);
  plot_cache_set_native(false);
  assert(!mb.active && !mb.detail && !at.zoom && !at.ready);
  // Restore the active host Tune screen after the synthetic owner round trip.
  tune_open_single();tick();tick();
  printf("Shared SWR workspace: %zu + %zu = %zu B, reserve %zu B: PASS\n",
         sizeof(at),sizeof(mb),sizeof(breeze_plot_memory.swr),
         sizeof(breeze_plot_memory)-sizeof(breeze_plot_memory.swr));
}
static void test_theme_marker_ink(void){
  const pixel_t dark=RGB565(21,62,176), light=RGB565(248,211,72);
  assert(breeze_theme_marker_ink(dark)==0xffffu);
  assert(breeze_theme_marker_ink(light)==0);
  const uint8_t *symbol=MARKER_BITMAP(1),*plate=MARKER_BITMAP(0);
  for(unsigned k=0;k<2;++k){
    pixel_t color=k?dark:light, ink=k?0xffffu:0;
    int x=5,y=100;
    tune_row_marker(x,y+MARKER_HEIGHT/2,1,color);
    unsigned seen=0;
    for(int r=0;r<MARKER_HEIGHT;++r)for(int c=0;c<MARKER_WIDTH;++c){
      unsigned mask=0x80u>>(c%8),pos=r*((MARKER_WIDTH+7)/8)+c/8;
      if(symbol[pos]&mask){assert(frame[y+r][x+c]==ink);++seen;}
      else assert(frame[y+r][x+c]==((plate[pos]&mask)?color:AT_BG));
    }
    assert(seen);
  }
  pixel_t old=breeze_theme.header;
  breeze_theme.header=RGB565(220,230,240);
  breeze_header_begin("Test",36);
  assert(frame[0][0]==breeze_theme.header);
  breeze_theme.header=old;
  at.fresh=true;tick();
  puts("Theme header / marker ink on light and dark fills: PASS");
}
static unsigned memory_plot_pixels(void) {
  unsigned n=0;
  for(int y=FR_Y;y<FR_Y+FR_H;++y)for(int x=FR_X;x<FR_X+FR_W;++x)
    if(frame[y][x]==breeze_theme.trace_memory)++n;
  return n;
}
static void memory_sample(float db,float reflection,float phase) {
  for(int i=0;i<sweep_points;++i){
    measured[1][i][0]=powf(10.0f,db/20.0f)*cosf(phase);
    measured[1][i][1]=powf(10.0f,db/20.0f)*sinf(phase);
    measured[0][i][0]=reflection;measured[0][i][1]=0;
  }
  ui_tune_frame(true);
}
static bool test_s2p_line(const char *text){
  char line[128];assert(strlen(text)<sizeof line);strcpy(line,text);return file_view_line(line);
}
static void test_file_view(void){
  const char *row1="1000000 0.1 0 0.5 0 0 0 0 0";
  const char *row2="2000000 0.2 0 0.1 0 0 0 0 0";
  const char *row3="3000000 0.1 0 0.5 0 0 0 0 0";
  const char *header="# Hz S RI R 50";
  h4_mode_id old_mode=mode_active;
  unsigned old_sw=sweep_mode;int old_points=sweep_points;
  uint32_t old_start=sweep_start,old_stop=sweep_stop;
  unsigned writes=host_flash_requests;
  mode_active=H4_MODE_CABLE_LOSS; // do not inherit this mode or alter its profile
  for(unsigned g=0;g<BR_GRAPH_COUNT;++g){
    file_view_begin();
    char graph[32];snprintf(graph,sizeof graph,"! B1 0 %u 4",g);
    assert(test_s2p_line(graph));
    assert(test_s2p_line("! Axis1=-48.0,12.0"));
    if(g!=BR_GRAPH_S21_ONLY)assert(test_s2p_line("! Axis2=-180,180"));
    assert(test_s2p_line(header) && test_s2p_line(row1) && test_s2p_line(row2) && test_s2p_line(row3));
    assert(file_view_finish());
    sweep_mode=SWEEP_ENABLE|SWEEP_ONCE;
    unsigned before_draw=pixels_written;file_view_open();assert(before_draw==pixels_written);
    ui_tune_frame(false);assert(pixels_written>before_draw);
    breeze_response_workspace_t *w=&breeze_plot_memory.response;
    assert(file_view && !sweep_mode && w->ready && w->live.graph==g && !response_is_loss());
    assert(w->axis[0].lo==-60 && w->axis[0].hi==0 && response_analysis()==BR_ANALYSIS_BSF);
    assert(breeze_header_cal==BREEZE_CAL_FILE && w->marker==1);
    assert(fabsf(w->value[0][1]+20)<0.001f);
    response_touch(FR_X,FR_Y+20);assert(w->marker==0);
    assert(response_policy(0)==BR_SCALE_DEFAULT && response_policy(1)==BR_SCALE_DEFAULT);
    response_touch(1,100);assert(w->scale_menu==1);
    response_touch(358,140);response_touch(122,270);
    assert(!w->scale_menu && response_policy(0)==BR_SCALE_DEFAULT);
    response_touch(1,100);response_touch(358,140);response_touch(358,270);
    assert(!w->scale_menu && response_policy(0)==BR_SCALE_AUTO_BOTH && w->axis[0].lo>-60);
    assert(response_policy(1)==BR_SCALE_DEFAULT && w->marker==0 && !sweep_mode);
    if(g!=BR_GRAPH_S21_ONLY){
      response_touch(479,100);assert(w->scale_menu==2);
      response_scale_action(BR_SCALE_AUTO_MAX);response_scale_action(SCALE_APPLY);
      assert(response_policy(1)==BR_SCALE_AUTO_MAX && response_policy(0)==BR_SCALE_AUTO_BOTH);
    }
    response_touch(1,100);assert(w->scale_draft==BR_SCALE_AUTO_BOTH);
    response_scale_action(0);response_scale_action(SCALE_APPLY);assert(w->axis[0].lo==-60);
    response_touch(1,100);response_touch(120,209);
    assert(ui_mode==UI_KEYPAD && editing==KM_SET_MIN);
    strcpy(kp_buf,"15");response_scale_keypad_done(0,true);
    assert(ui_mode==UI_KEYPAD && w->scale_edit[0]==-60);
    strcpy(kp_buf,"-35.5");response_scale_keypad_done(0,true);editing=-1;
    assert(ui_mode==UI_RESPONSE && w->scale_draft==SCALE_MANUAL && w->axis[0].lo==-60);
    response_scale_action(SCALE_SET_MAX);strcpy(kp_buf,"5");response_scale_keypad_done(1,true);editing=-1;
    response_scale_action(SCALE_APPLY);
    assert(w->axis[0].lo==-35.5f && w->axis[0].hi==5 && (w->manual_scale&1));
    response_scale_open(0);response_scale_action(SCALE_SET_MIN);strcpy(kp_buf,"-45");
    response_scale_keypad_done(0,false);editing=-1;
    response_scale_action(SCALE_BACK);assert(w->axis[0].lo==-35.5f);
    breeze_response_scale_reset(w,0);breeze_response_scale_update(w,0,BR_SCALE_AUTO_BOTH);
    assert(w->axis[0].lo==-35.5f && w->axis[0].hi==5);
    response_scale_open(0);response_scale_action(BR_SCALE_DEFAULT);response_scale_action(SCALE_APPLY);
    assert(!w->manual_scale && w->axis[0].lo==-60 && w->axis[0].hi==0);
    response_touch(350,300);assert(!graph_save && !sweep_mode);
    response_zoom();assert(w->zoom==1);
    ui_tune_frame(true);assert(w->ready && w->live.points==3 && !sweep_mode);
    response_lever(EVT_BUTTON_SINGLE_CLICK);
    assert(!file_view && host_launcher && sweep_mode==(SWEEP_ENABLE|SWEEP_ONCE));
    assert(mode_active==H4_MODE_CABLE_LOSS && sweep_points==old_points && sweep_start==old_start && sweep_stop==old_stop);
    assert(host_flash_requests==writes);
  }
  file_view_begin();assert(!test_s2p_line(header));
  assert(test_s2p_line("! Mode=Frequency Response") && !test_s2p_line(header));
  file_view_begin();assert(test_s2p_line("! B1 1 0 0") && !test_s2p_line(header));
  assert(!test_s2p_line("! S=1.7") && !test_s2p_line("! S=2.0x"));
  file_view_begin();assert(!test_s2p_line("! B1 1 1 0"));
  assert(!test_s2p_line("! B1 0 4 0") && !test_s2p_line("! B1 0 3 5"));
  file_view_begin();assert(test_s2p_line("! B1 0 3 0"));
  assert(!test_s2p_line("# MHz S DB R 50"));
  assert(test_s2p_line(header) && !test_s2p_line("1000000 0 0 abc 0 0 0 0 0"));
  assert(!test_s2p_line("1000000 0 0 1e99 0 0 0 0 0"));
  assert(!test_s2p_line("4295967296 0 0 1 0 0 0 0 0"));
  assert(test_s2p_line(row1) && !file_view_finish());
  file_view_begin();assert(test_s2p_line("! B1 0 3 0") && test_s2p_line(header) && test_s2p_line(row1) && test_s2p_line(row2));
  assert(test_s2p_line("4000000 0 0 1 0 0 0 0 0") && !file_view_finish());
  // Cross multiple read chunks, CRLF and LF, tab separators, final row
  // without a newline, and prove that partial read failures do not open a file.
  char data[640];int k=snprintf(data,sizeof data,
      "! B1 0 3 0\n# Hz S RI R 50\r\n");
  for(unsigned j=0;j<12;++j)k+=snprintf(data+k,sizeof data-k,"%u\t0 0 0.1 0 0 0 0 0%s",1000000+1000*j,j==11?"":"\r\n");
  assert(k>256 && (unsigned)k<sizeof data);
  FIL f={data,(size_t)k,0,0};assert(load_snp(&f,NULL,FMT_S2P_FILE)==NULL);
  assert(breeze_plot_memory.response.live.points==12 && !file_view);
  f=(FIL){data,(size_t)k,0,1};assert(load_snp(&f,NULL,FMT_S2P_FILE)!=NULL && !file_view);
  memset(data,'x',sizeof data);f=(FIL){data,sizeof data,0,0};
  assert(load_snp(&f,NULL,FMT_S2P_FILE)!=NULL && !file_view);
  // Round trip the production header and the actual streaming importer.
  ui_mode=UI_RESPONSE;mode_active=H4_MODE_RESPONSE;
  for(unsigned g=0;g<BR_GRAPH_COUNT;++g){
    while(response_graph()!=g)response_graph_acb(0,NULL);
    breeze_response_workspace_t *w=&breeze_plot_memory.response;
    w->live.graph=g;w->ready=true;
    w->axis[0]=(breeze_response_axis_t){-55,5,0,true};
    w->axis[1]=(breeze_response_axis_t){-15,15,0,true};
    unsigned a=response_analysis(),len=graph_s2p_header(data);
    assert(len);check_compact_header(data);len+=snprintf(data+len,sizeof data-len,"%s\r\n%s\r\n",row1,row2);
    f=(FIL){data,len,0,0};assert(!load_snp(&f,NULL,FMT_S2P_FILE));
    assert(w->live.graph==g && w->axis[0].lo==-60 && w->axis[0].hi==0 && w->antenna_saved_analysis==a);
    assert(w->zoom==1 && w->live.range.start==1000000 && w->live.range.stop==2000000);
    static const int bounds[][2]={{1,5},{-60,0},{-180,180}};
    if(g!=BR_GRAPH_S21_ONLY)assert(w->axis[1].lo==bounds[g][0] && w->axis[1].hi==bounds[g][1]);
    else assert(!w->axis[1].valid);
  }
  // Load B1 antenna and transmission records via the firmware FatFs path.
  for(unsigned j=0;j<6;++j){
    const char *tag[]={"2 0 3","2 1 3","2 2 3","2 3 0","3 1 0","3 1 0"};
    int len=snprintf(data,sizeof data,"! B1 %s\r\n%s# Hz S RI R 50\r\n"
      "1000000 0.1 -0.2 0.5 0 0 0 0 0\r\n"
      "2000000 0 0 0.5 0 0 0 0 0\r\n"
      "3000000 0.1 0.2 0.5 0 0 0 0 0\r\n",tag[j],
      j==4?"! L=12.500\r\n! V=0.660\r\n":"");
    f=(FIL){data,len,0,0};assert(!load_snp(&f,NULL,FMT_S2P_FILE));
    breeze_response_workspace_t *w=&breeze_plot_memory.response;
    file_view_open();ui_tune_frame(true);
    assert(!sweep_mode && w->ready && breeze_header_cal==BREEZE_CAL_FILE);
    assert(response_analysis()==BR_ANALYSIS_OFF && response_is_antenna()==(j<4));
    if(j<3){
      assert(w->live.graph==BR_GRAPH_RX+j && w->antenna.res.hz==2000000 && w->antenna.min.hz==2000000);
      assert(fabsf(w->value[0][1]-(j==1?1:50))<0.001f);
      response_touch(410,240);assert(!w->detail_menu && !sweep_mode);
      response_touch(479,100);assert(w->scale_menu==2);
      response_scale_action(BR_SCALE_AUTO_MIN);response_scale_action(SCALE_APPLY);
      assert(response_policy(1)==BR_SCALE_AUTO_MIN && response_policy(0)==BR_SCALE_DEFAULT);
      assert(!sweep_mode && w->antenna.min.hz==2000000);
    }else if(j==3){
      assert(response_is_s11_group() && w->value[1][0]<0 && w->value[1][2]>0);
      response_touch(470,100);assert(!w->detail_menu);
      response_touch(100,300);assert(w->s11_controls);
      host_ticks+=S11_TIMEOUT+1;ui_tune_frame(false);assert(!w->s11_controls);
      response_touch(100,300);assert(w->s11_controls);
    }else{
      response_touch(1,100);assert(!w->scale_menu);
      assert(response_is_loss() && w->loss_length==(j==4?12.5f:0));
      assert(fabsf(w->value[0][1]-6.0206f)<0.001f && w->axis[0].valid);
      if(j==4)assert(fabsf(w->value[0][1]*100/w->loss_length-48.1648f)<0.002f);
    }
    response_touch(60,300);assert(!file_view && host_launcher && !s11_timer.fn);
    assert(host_flash_requests==writes && mode_active==H4_MODE_RESPONSE);
  }
  file_view_begin();assert(!test_s2p_line("! B1 2 3 1") && !test_s2p_line("! B1 3 0 0"));
  assert(test_s2p_line("! B1 3 1 0") && !test_s2p_line("! L=-1"));
  // Load all four thresholds independently of the live marker and sweep.
  int saved_marker=markers[0].index;
  unsigned saved_limit=tune_limit,saved_scale=tune_scale;
  tune_scale=1;
  for(unsigned k=0;k<sizeof tune_limits;++k){
    tune_limit=k;ui_mode=UI_TUNE;plot_cache_set_native(false);at.ready=true;
    unsigned len=graph_s2p_header(data);
    assert(len && strstr(data,"! B1 1 0 0"));
    len+=snprintf(data+len,sizeof data-len,
      "1000000 0.6 0 0 0 0 0 0 0\r\n2000000 0 0 0 0 0 0 0 0\r\n3000000 0.6 0 0 0 0 0 0 0\r\n");
    tune_limit=(k+1)%sizeof tune_limits;
    f=(FIL){data,len,0,0};assert(!load_snp(&f,NULL,FMT_S2P_FILE));
    file_view_open();ui_tune_frame(true);
    assert(ui_mode==UI_TUNE && file_view && !sweep_mode && at.ready && at.best==1);
    assert(at.n==3 && at.file_marker==1 && at.zoom==1 && at.value[1]==1 && at.band==-1);
    assert(tune_display_limit()==k && tune_graph_top(2)>2 && breeze_header_cal==BREEZE_CAL_FILE);
    assert(tune_frequency(0)==1000000 && tune_frequency(2)==3000000);
    char bw[32];tune_bandwidth(bw,sizeof bw,2);assert(strcmp(bw,"---") && bw[0]!='>');
    tune_touch(8,201);ui_tune_frame(false);assert(!at.file_marker);
    tune_lever(EVT_UP);assert(at.file_marker==1);
    tune_touch(471,201);ui_tune_frame(true);assert(at.file_marker==2 && at.best==1);
    tune_zoom();assert(at.zoom==1 && !sweep_mode);
    if(k==0){unsigned shots=host_screen_captures;tune_touch(350,300);assert(host_screen_captures==shots+1);}
    if(k&1)tune_touch(60,300);else tune_lever(EVT_BUTTON_SINGLE_CLICK);
    assert(!file_view && host_launcher && markers[0].index==saved_marker);
    assert(tune_limit==(k+1)%sizeof tune_limits && tune_scale==1 && sweep_points==old_points);
    assert(sweep_start==old_start && sweep_stop==old_stop && host_flash_requests==writes);
  }
  file_view_begin();
  assert(test_s2p_line("! B1 1 0 0") && test_s2p_line("! S=2.0") && test_s2p_line(header));
  for(unsigned i=0;i<401;++i){
    snprintf(data,sizeof data,"%u 0.%u 0 0 0 0 0 0 0",1000000+1000*i,i==200?0:5);
    assert(test_s2p_line(data));
  }
  assert(file_view_finish());file_view_open();ui_tune_frame(false);
  assert(at.best==200 && at.n==401 && at.file_marker==200 && tune_frequency(400)==1400000);
  assert(at.value[400]>2.99f && at.value[400]<3.01f);
  char width[32],expected_bw[32];tune_bandwidth(width,sizeof width,2.0f);
  plot_printf(expected_bw,sizeof expected_bw,"%qHz",1000u);assert(!strcmp(width,expected_bw));
  tune_lever(EVT_BUTTON_SINGLE_CLICK);
  tune_limit=saved_limit;tune_scale=saved_scale;
  ui_mode=UI_MENU;
  plot_cache_set_native(false);mode_active=old_mode;sweep_mode=old_sw;
  puts("S2P viewer: SWR limits, marker, BMP, Response, antenna RES/MIN, Smith and Cable Loss S21, default axes, mandatory B1 metadata, FILE status, invalid inputs, profile and sweep isolation: PASS");
}
static void test_response_memory(void) {
  host_open_mode(H4_MODE_RESPONSE);
  h4_mode_range *r=h4_mode_range_for(H4_MODE_RESPONSE);
  r->swr_scale=r->swr_limit=BR_SCALE_DEFAULT;
  h4_mode_view_for(H4_MODE_RESPONSE)->measure=BR_ANALYSIS_OFF;
  int previous_points=sweep_points;sweep_points=5;
  pixel_t old_mem=breeze_theme.trace_memory;
  breeze_theme.trace_memory=RGB565(255,0,255);
  for(unsigned g=0;g<BR_GRAPH_COUNT;++g) {
    while(response_graph()!=g)response_graph_acb(0,NULL);
    set_sweep_range(10000000,30000000);
    response_plot_cb(0);ui_tune_frame(true);
    memory_sample(-20,0.2f,0.7f);
    breeze_response_workspace_t *w=&breeze_plot_memory.response;
    unsigned writes=host_flash_requests,marker=w->marker;
    assert(w->ready && !w->memory_valid);
    response_touch(414,298);assert(w->memory_menu);
    response_touch(240,175);assert(!w->memory_valid); // Empty has no action
    response_touch(122,81);assert(w->memory_valid && w->memory_visible && w->stored_trace==0);
    float saved=w->memory[2];assert(fabsf(saved+20)<0.001f);
    memory_sample(-10,0.4f,-0.7f); // acquisition continues inside menu
    assert(w->memory_menu && w->memory[2]==saved && fabsf(w->value[0][2]+10)<0.001f);
    assert(frame[140][16]==breeze_theme.band_selected_bg);
    response_touch(122,270);assert(!w->memory_menu && w->marker==marker);
    assert(memory_plot_pixels()>100 && frame[288][365]==breeze_theme.band_selected_bg);
    // Visibility toggles without touching samples, marker, range or storage.
    response_touch(414,298);response_touch(240,175);response_touch(122,270);
    assert(w->memory_valid && !w->memory_visible && w->memory[2]==saved && !memory_plot_pixels());
    response_touch(414,298);response_touch(240,175);response_touch(122,270);
    assert(memory_plot_pixels()>100);
    // Zoom and new point counts retain native stored frequency coordinates.
    response_touch(180,298);ui_tune_frame(false);memory_sample(-10,0.4f,-0.7f);
    assert(w->zoom==2 && w->stored.range.start==10000000 && w->stored.range.stop==30000000);
    assert(memory_plot_pixels()>100 && w->axis[0].lo==-60 && w->axis[0].hi==0);
    // Save the second curve, replacing the first. Use joystick to return.
    response_touch(414,298);response_touch(358,81);
    unsigned curve=g==BR_GRAPH_S21_ONLY?0:1;
    assert(w->stored_trace==curve && w->stored.graph==g && w->memory_visible);
    assert(!strcmp(response_memory_name(),curve?response_second_names[g]:"S21 LogMag"));
    if(!curve)assert(!breeze_response_store(w,1));
    response_lever(EVT_DOWN);response_lever(EVT_DOWN);assert(w->memory_focus==3);
    response_lever(EVT_BUTTON_SINGLE_CLICK);assert(!w->memory_menu);
    memory_sample(-5,0.1f,0.2f);assert(memory_plot_pixels()>100);
    response_touch(414,298);response_touch(358,270);assert(!w->memory_valid && !w->memory_visible);
    response_touch(122,270);assert(!memory_plot_pixels());
    // Leaving the plot releases the buffer; no settings/Flash writes.
    response_touch(414,298);response_touch(122,81);response_touch(122,270);
    assert(w->memory_valid && host_flash_requests==writes);
    response_back();assert(plot_cache_breeze_owned());
    response_plot_cb(0);assert(!w->memory_valid);response_back();
  }
  // Use distinct saved and live frequency grids. No extrapolation beyond
  // the saved range, and keep the exact saved peak even with two live points.
  while(response_graph()!=BR_GRAPH_S21_SWR)response_graph_acb(0,NULL);
  set_sweep_range(10000000,30000000);response_plot_cb(0);ui_tune_frame(true);
  breeze_response_workspace_t *w=&breeze_plot_memory.response;
  assert(breeze_response_begin(w,(h4_range_t){15000000,25000000},3,BR_GRAPH_S21_SWR));
  w->value[0][0]=-30;w->value[0][1]=-10;w->value[0][2]=-30;
  breeze_response_commit(w);assert(breeze_response_store(w,0));
  assert(breeze_response_begin(w,(h4_range_t){10000000,30000000},2,BR_GRAPH_S21_SWR));
  w->value[0][0]=w->value[0][1]=-50;w->value[1][0]=w->value[1][1]=2;
  breeze_response_commit(w);w->marker=0;
  for(unsigned c=0;c<2;++c)breeze_response_scale_update(w,c,BR_SCALE_DEFAULT);
  response_background();
  assert(frame[FR_Y+35][FR_X+211]==breeze_theme.trace_memory || frame[FR_Y+35][FR_X+210]==breeze_theme.trace_memory);
  for(int y=FR_Y;y<FR_Y+FR_H;++y)for(int x=FR_X;x<FR_X+100;++x)assert(frame[y][x]!=breeze_theme.trace_memory);
  response_back();sweep_points=previous_points;breeze_theme.trace_memory=old_mem;
  puts("Memory Trace UI: 3 graphs / saved sample positions / Zoom / menu / Hide / Clear / joystick / no persistence: PASS");
}
/* Exercise the shared raster primitives independently of menu/plot state.
 * Tile clipping, SWR thickness and marker bitmaps are part of the UI ABI. */
static void test_graph_primitives(void) {
  const pixel_t bg=RGB565(8,16,24),fg=RGB565(240,200,40);
  const int left=10,w=8,h=6;
  for (int thick=0;thick<=1;++thick) {
    for (int i=0;i<SPI_BUFFER_SIZE;++i) spi_buffer[i]=bg;
    breeze_graph_line(8,0,15,7,left,w,h,fg,thick);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
      int d=left+x-8;
      bool on=y==d || (thick && y==d+1);
      assert(spi_buffer[y*w+x]==(on?fg:bg));
    }
    for (int i=w*h;i<SPI_BUFFER_SIZE;++i) assert(spi_buffer[i]==bg);
    for (int i=0;i<w*h;++i) spi_buffer[i]=bg;
    breeze_graph_line(12,5,12,1,left,w,h,fg,thick);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x)
      assert(spi_buffer[y*w+x]==(x==2 && y>=1?fg:bg));
    breeze_graph_line(17,5,17,5,left,w,h,fg,thick);
    assert(spi_buffer[5*w+7]==fg && spi_buffer[w*h]==bg);
  }
  /* Partial marker clipping at both tile edges and at the top/bottom.
   * Compare the actual raster to original marker plate/symbol bitmaps. */
  for (int reverse=0;reverse<=1;++reverse) for (int number=1;number<=2;++number) {
    const int mw=MARKER_WIDTH-2,mh=MARKER_HEIGHT-2;
    const int mx=left-1,my=reverse?-2:0;
    int top=my+(reverse?1:-Y_MARKER_OFFSET);
    const uint8_t *plate=reverse?MARKER_RBITMAP(0):MARKER_BITMAP(0);
    const uint8_t *symbol=reverse?MARKER_RBITMAP(number):MARKER_BITMAP(number);
    const pixel_t ink=breeze_theme_marker_ink(fg);
    for (int i=0;i<SPI_BUFFER_SIZE;++i) spi_buffer[i]=bg;
    breeze_graph_marker(left,mw,mh,mx,my,number,fg,reverse);
    for (int y=0;y<mh;++y) for (int x=0;x<mw;++x) {
      int c=left+x-mx,r=y-top;
      pixel_t expected=bg;
      if (c>=0 && c<MARKER_WIDTH && r>=0 && r<MARKER_HEIGHT) {
        unsigned k=r*((MARKER_WIDTH+7)/8)+c/8,mask=0x80u>>(c%8);
        if (plate[k]&mask) expected=fg;
        if (symbol[k]&mask) expected=ink;
      }
      assert(spi_buffer[y*mw+x]==expected);
    }
    for (int i=mw*mh;i<SPI_BUFFER_SIZE;++i) assert(spi_buffer[i]==bg);
  }
  puts("Shared raster: line thickness / clipping / single point / vertical line / marker orientation / buffer guard: PASS");
}
/* Exercise the shared setup, antenna plots and the deferred Smith selection. */
static void test_profile_points_setup(void) {
  const h4_mode_id modes[]={H4_MODE_RESPONSE,H4_MODE_SWR,H4_MODE_ANTENNA_ANALYSIS,H4_MODE_MULTI,H4_MODE_CABLE_LOSS};
  const char *files[]={"build/profile-response.ppm","build/profile-swr.ppm","build/profile-antenna.ppm","build/profile-multi.ppm","build/profile-loss.ppm"};
  const unsigned expected[]={51,101,201,301,401};
  int oldpoints=sweep_points;
  for(unsigned k=0;k<sizeof(modes)/sizeof(modes[0]);++k) {
    h4_mode_range *p=h4_mode_range_for(modes[k]);uint16_t saved=p->points;
    host_open_mode(modes[k]);set_sweep_points(401);menu_draw(-1);
    const menuitem_t *menu=menu_stack[menu_current_level];unsigned level=menu_current_level;
    assert(menu_count(menu)==7 && menu[3].reference==(const void*)profile_points_acb);
    assert(aa_width(&aa_font_13,"Sweep Points")<=sub_rect(3,7).w-16);
    for(unsigned j=0;j<5;++j){
      click(60,205);assert(ui_mode==UI_MENU&&menu_current_level==level&&menu_stack[level]==menu);
      assert(sweep_points==(int)expected[j]&&p->points==expected[j]);
    }
    click(240,205);assert(sweep_points==401); // gap must not invoke either action
    click(60,205);click(60,205);click(60,205);assert(sweep_points==201);
    assert(save_ppm(files[k]));
    p->points=saved;
  }
  host_open_mode(H4_MODE_CABLE);menu_draw(-1);
  assert(menu_count(menu_mode_cable_actions)==5);
  assert(menu_mode_cable_actions[2].reference==(const void*)cable_cal_open_cb);
  assert(menu_mode_cable_actions[4].reference==(const void*)cable_measure_acb);
  assert(sub_hit_test(120,180,5)<0);
  for(unsigned i=0;i<5;++i)assert(strcmp(menu_mode_cable_actions[i].label,"Frequency range")&&strcmp(menu_mode_cable_actions[i].label,"Sweep Points"));
  assert(save_ppm("build/profile-cable-analysis.ppm"));
  set_sweep_points(oldpoints);host_open_mode(H4_MODE_SWR);
  puts("Profile setup: five modes / direct 51..401 cycle / separate Cable Analysis / screenshots: PASS");
}
/* Menu layout previews with fixture values (the real H4 geometry, fonts and
 * palette; no simulated calibration operation or native UI side effects). */
static void test_cable_calibration_menu(void) {
  assert(aa_width(&aa_font_17,cable_cal_title)<=160);
  host_open_mode(H4_MODE_CABLE);cable_sd_header=0;menu_draw(-1);
  click(350,180);assert(menu_stack[menu_current_level]==menu_cable_calibration && menu_count(menu_cable_calibration)==5);
  assert(cable_cal_menu_disabled(&menu_cable_calibration[3]));
  sub_rect_t done=sub_rect(3,5);click(done.x+done.w/2,done.y+done.h/2);
  assert(host_cable_cal_active && !cable_cal_progress());
  assert(save_ppm("build/cable-calibration-start.ppm"));
  for(int i=0;i<3;++i){sub_rect_t r=sub_rect(i,5);click(r.x+r.w/2,r.y+r.h/2);assert(cable_cal_progress()&(1u<<menu_cable_calibration[i].data));
    if(i==1)assert(save_ppm("build/cable-calibration-mid.ppm"));
  }
  assert(!cable_cal_menu_disabled(&menu_cable_calibration[3]));
  assert(save_ppm("build/cable-calibration-ready.ppm"));
  click(done.x+done.w/2,done.y+done.h/2);assert(!host_cable_cal_active && menu_stack[menu_current_level]==menu_mode_cable_actions && cable_sd_header==1);
  click(350,180);assert(host_cable_cal_active);sub_rect_t back=sub_rect(4,5);click(back.x+back.w/2,back.y+back.h/2);assert(!host_cable_cal_active && menu_stack[menu_current_level]==menu_mode_cable_actions);
  click(350,280);cable_cal_menu_abandon();assert(!host_cable_cal_active);host_open_mode(H4_MODE_SWR);
  puts("Cable OSL menu: shared layout / touch / disabled Done / checkmarks / Back / Done: PASS");
}
static void test_settings_layout(void) {
  const menuitem_t *menus[]={menu_grid_sweep,menu_cal};
  const char *titles[]={"Sweep","Calibration"};
  const char *paths[]={"build/global-sweep.ppm","build/calibration-menu.ppm"};
  const char *labels[2][5]={{"Sweep Points\n401","Bandwidth\n1000 Hz","Output power\nAuto","Enhanced Response\nOFF","Back"},
                           {"Calibrate","Save","Reset","C0: 401p\nStart 50 kHz\nStop 900 MHz","Back"}};
  unsigned oldlevel=menu_current_level;
  const menuitem_t *oldmenu=menu_stack[oldlevel];
  for(unsigned j=0;j<2;++j){
    menu_stack[oldlevel]=menus[j];grid_fill(0,0,480,320,GRID_BG);
    breeze_header_begin(titles[j],36);
    for(int i=0;i<5;++i){
      sub_rect_t r=sub_rect(i,5);
      assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,5)==i);
      pixel_t bg=i==4?GRID_EXIT:GRID_TILE;
      grid_tile_frame(r.x,r.y,r.w,r.h,bg,false);
      sub_label(r,labels[j][i],r.x+8,r.x+r.w-8,bg,GRID_TEXT,GRID_TEXT);
    }
    assert(save_ppm(paths[j]));
  }
  // Same real tile geometry and source-name formatter as the firmware.
  sub_rect_t cr=sub_rect(3,5);
  char source[64];
  sub_cal_file_label(source,sizeof source,cr.w-16,"HF.CAL",": 401p\nStart 1 MHz\nStop 30 MHz");
  grid_tile_frame(cr.x,cr.y,cr.w,cr.h,GRID_TILE,false);
  sub_label(cr,source,cr.x+8,cr.x+cr.w-8,GRID_TILE,GRID_TEXT,GRID_TEXT);
  assert(save_ppm("build/calibration-source.ppm"));
  menu_stack[oldlevel]=menu_load_calibration;
  grid_fill(0,0,480,320,GRID_BG);breeze_header_begin("Load calibration",36);
  const char *pick[]={"C0\n50 kHz\n900 MHz",
      "ANT.CAL\n1 MHz\n300 MHz","CABLOW.CAL\n50 kHz\n5 MHz","CABHIGH.CAL\n4 MHz\n250 MHz",
      "HF.CAL\n1 MHz\n30 MHz","VHF.CAL\n100 MHz\n200 MHz","Back","Prev","Next"};
  for(int i=0;i<9;++i){
    sub_rect_t r=sub_rect(i,9);assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,9)==i);
    pixel_t bg=i==6?GRID_EXIT:GRID_TILE;
    grid_tile_frame(r.x,r.y,r.w,r.h,bg,false);
    sub_label(r,pick[i],r.x+8,r.x+r.w-8,bg,i==7?GRID_SECONDARY:GRID_TEXT,i==7?GRID_SECONDARY:GRID_TEXT);
  }
  assert(save_ppm("build/load-calibration.ppm"));
  menu_stack[oldlevel]=oldmenu;menu_invalidate_display();
  puts("Sweep and Calibration previews: shared geometry, fonts and theme: PASS");
}
static void test_antenna_setup(void){
  unsigned response_saved=h4_mode_view_for(H4_MODE_RESPONSE)->measure;
  host_open_mode(H4_MODE_ANTENNA_ANALYSIS);
  antenna_set_graph(0);
  h4_mode_view_for(H4_MODE_ANTENNA_ANALYSIS)->measure=H4_ANT_ANALYSIS_BOTH;
  assert(menu_stack[menu_current_level]==menu_response);
  menu_draw(-1);
  assert(sub_rect(0,7).w==467 && sub_rect(3,7).w==231 && sub_rect(4,7).w==231);
  assert(sub_rect(5,7).x==7 && sub_rect(5,7).y==251);
  unsigned level=menu_current_level;
  for(unsigned a=0;a<H4_ANT_ANALYSIS_COUNT;++a){
    click(350,140);
    assert(antenna_analysis()==a);
    assert(menu_stack[menu_current_level]==menu_response && menu_current_level==level);
    button_t b={.icon=BUTTON_ICON_NONE};
    response_analysis_acb(0,&b);
    assert(strstr(b.label,antenna_analysis_names[a]));
    assert(antenna_analysis()==a);
  }
  assert(antenna_analysis()==H4_ANT_ANALYSIS_BOTH);
  for(unsigned g=0;g<4;++g){
    assert(antenna_graph()==g && antenna_analysis()==H4_ANT_ANALYSIS_BOTH);
    click(100,140);
  }
  unsigned writes=host_flash_requests;
  for(unsigned g=0;g<3;++g){
    antenna_set_graph(g);set_sweep_range(10000000,20000000);
    click(350,280);assert(ui_mode==UI_RESPONSE && plot_cache_antenna_owned());
    breeze_response_workspace_t *w=&breeze_plot_memory.response;
    assert(w->ready && w->live.graph==BR_GRAPH_RX+g && w->marker==sweep_points/2);
    check_response_s2p();
    // Gamma=0.2+j0.1 -> Z=73.076923+j15.384615 Ohm; S21 is deliberately unrelated.
    for(int i=0;i<sweep_points;++i){measured[0][i][0]=0.2f;measured[0][i][1]=0.1f;measured[1][i][0]=0.001f;measured[1][i][1]=0;}
    response_frame(true);
    float r=73.076923f,x=15.384615f;
    float a=g==0?r:g==1?(1+hypotf(.2f,.1f))/(1-hypotf(.2f,.1f)):hypotf(r,x);
    float b=g==2?atan2f(x,r)*180/3.14159265358979323846f:x;
    assert(fabsf(w->value[0][w->marker]-a)<0.001f && fabsf(w->value[1][w->marker]-b)<0.001f);
    assert(!w->filter.valid);
    // M1 overlay opens details. Only completed samples can update the screen.
    unsigned detail_marker=w->marker,detail_writes=host_flash_requests;
    int old_sweep=sweep_mode;sweep_mode&=~(SWEEP_ENABLE|SWEEP_ONCE);
    response_touch(400,244);assert(w->detail_menu && w->marker==detail_marker && (sweep_mode&SWEEP_ONCE));
    sweep_mode=old_sweep;
    response_frame(true);
    uint16_t detail_pixel=frame[80][7];assert(detail_pixel==GRID_TILE || detail_pixel==GRID_BORDER);
    static uint16_t detail_frame[LCD_HEIGHT][LCD_WIDTH];
    memcpy(detail_frame,frame,sizeof(frame));
    measured[0][detail_marker][1]=-.1f;
    response_frame(false);assert(!memcmp(detail_frame,frame,sizeof(frame)));
    response_frame(true);assert(memcmp(detail_frame,frame,sizeof(frame)));
    response_touch(350,298);assert(w->detail_menu);
    response_lever(EVT_UP);assert(w->detail_menu && w->marker==detail_marker);
    response_touch(122,298);assert(!w->detail_menu && w->ready && w->marker==detail_marker);
    assert(host_flash_requests==detail_writes);
    measured[0][detail_marker][1]=.1f;response_frame(true);
    response_touch(414,298);response_touch(122,81);assert(w->memory_valid);response_touch(122,270);
    assert(w->antenna.min.hz==10000000 && !w->antenna.res.hz);
    response_touch(400,244);assert(w->detail_menu && w->memory_valid);
    response_frame(true);response_lever(EVT_BUTTON_SINGLE_CLICK);
    assert(!w->detail_menu && w->memory_valid && w->marker==detail_marker);
    // Two samples straddle X=0; all other points have worse SWR.
    for(int i=0;i<sweep_points;++i){measured[0][i][0]=0.5f;measured[0][i][1]=0.2f;}
    measured[0][0][0]=0.1f;measured[0][0][1]=-0.1f;
    measured[0][1][0]=0.1f;measured[0][1][1]=0.1f;
    response_frame(true);
    assert(w->antenna.res.hz>10000000 && w->antenna.min.hz==10000000);
    uint32_t res_hz=w->antenna.res.hz;
    unsigned marker=w->marker, old_writes=host_flash_requests;
    for(unsigned a=0;a<H4_ANT_ANALYSIS_COUNT;++a){
      response_touch(180,298);
      assert(antenna_analysis()==a && w->zoom==1 && w->ready && w->memory_valid);
      assert(w->marker==marker && w->antenna.res.hz==res_hz && host_flash_requests==old_writes);
      assert(sweep_start==10000000 && sweep_stop==20000000);
    }
    // Changing Analysis on the plot persists once on Back, not per click.
    response_touch(180,298);assert(antenna_analysis()==H4_ANT_ANALYSIS_OFF);
    response_touch(6,140);assert(w->scale_menu==1);response_scale_action(BR_SCALE_AUTO_BOTH);response_scale_action(SCALE_APPLY);
    assert(h4_mode_range_for(H4_MODE_ANTENNA_ANALYSIS)->swr_scale==BR_SCALE_AUTO_BOTH);
    old_writes=host_flash_requests;
    response_back();assert(ui_mode==UI_MENU && plot_cache_breeze_owned() && sweep_start==10000000 && sweep_stop==20000000);
    assert(host_flash_requests==old_writes+1);
    h4_mode_view_for(H4_MODE_ANTENNA_ANALYSIS)->measure=H4_ANT_ANALYSIS_BOTH;
  }
  antenna_set_graph(3);menu_draw(-1);
  unsigned saved_smith_analysis=antenna_analysis();
  // The disabled Analysis tile is visible in the themed secondary color.
  assert(frame[115][250]==GRID_TILE);
  unsigned disabled_ink=0;
  for(int y=110;y<170;++y)for(int x=250;x<470;++x)
    if(frame[y][x]==GRID_SECONDARY)++disabled_ink;
  assert(disabled_ink);click(350,140);
  assert(antenna_analysis()==saved_smith_analysis && antenna_graph()==3);
  writes=host_flash_requests;
  click(350,280);assert(ui_mode==UI_RESPONSE && plot_cache_antenna_owned() && host_flash_requests==writes+1);
  breeze_response_workspace_t *w=&breeze_plot_memory.response;
  assert(w->ready && w->live.graph==BR_GRAPH_SMITH);
  check_response_s2p();
  for(int i=0;i<sweep_points;++i){measured[0][i][0]=.5f;measured[0][i][1]=.2f;}
  measured[0][0][0]=.2f;measured[0][0][1]=-.1f;
  measured[0][1][0]=.1f;measured[0][1][1]=0;
  measured[0][2][0]=.2f;measured[0][2][1]=.1f;
  response_frame(true);assert(!w->antenna.res.hz && !w->antenna.min.hz);
  assert(!w->s11_controls && w->smith_labels_valid);
  // The trace travels leftward, then rightward; inspect the actual raster.
  assert(response_smith_grid(0,0) && response_smith_grid(SMITH_R,0));
  assert(!response_smith_grid(SMITH_R+2,0));
  assert(S11_TOP==36 && SMITH_CX==240 && SMITH_R==139);
  assert(S11_SIDE==100 && aa_font_17.height==18);
  assert(aa_width(&aa_font_17,"Z0: 50 Ohm")<=S11_SIDE);
  assert(aa_width(&aa_font_17,"433.123456")<=S11_SIDE);
  assert(aa_width(&aa_font_17,"1500.000000")>S11_SIDE);
  assert(S11_SIDE*aa_font_17.height<=SPI_BUFFER_SIZE);
  assert(frame[S11_TOP][SMITH_CX]==breeze_theme.graph_grid);
  assert(frame[S11_TOP+2*SMITH_R][SMITH_CX]==breeze_theme.graph_grid);
  assert(frame[S11_TOP][S11_SIDE+2]==breeze_theme.background);
  // The SWR=2 guide has a one-pixel radius of 46 (139/3 rounded),
  // gaps, no fill, and the theme's softened limit color. No extra LCD pass.
  const int sr=SMITH_SWR2_R;
  const pixel_t guide=aa_mix(breeze_theme.limit_line,breeze_theme.graph_grid,8);
  assert(sr==46 && guide!=breeze_theme.graph_grid && guide!=breeze_theme.trace_1);
  assert(frame[S11_TOP+SMITH_CY][SMITH_CX-sr]==guide);
  assert(frame[S11_TOP+SMITH_CY][SMITH_CX+sr]==guide);
  assert(frame[S11_TOP+SMITH_CY-sr][SMITH_CX]==guide);
  assert(frame[S11_TOP+SMITH_CY+sr][SMITH_CX]==guide);
  assert(frame[S11_TOP+SMITH_CY+4][SMITH_CX-sr]!=guide);
  assert(frame[S11_TOP+SMITH_CY+10][SMITH_CX]!=guide);
  unsigned guide_pixels=0;
  for(int y=SMITH_CY-sr;y<=SMITH_CY+sr;++y)for(int x=SMITH_CX-sr;x<=SMITH_CX+sr;++x) {
    if(frame[S11_TOP+y][x]!=guide)continue;
    int dx=x-SMITH_CX,dy=y-SMITH_CY,d=dx*dx+dy*dy;
    assert(d>=(sr-1)*(sr-1) && d<=(sr+1)*(sr+1));
    ++guide_pixels;
  }
  assert(guide_pixels>100 && guide_pixels<220);
  // Verify a different theme limit color is used immediately on redraw.
  pixel_t old_limit=breeze_theme.limit_line;
  breeze_theme.limit_line=RGB565(200,40,120);
  response_s11_draw();
  assert(frame[S11_TOP+SMITH_CY][SMITH_CX-sr]==aa_mix(breeze_theme.limit_line,breeze_theme.graph_grid,8));
  breeze_theme.limit_line=old_limit;response_s11_draw();
  // Endpoint symbols use the active grid color. Frequencies occupy the
  // bottom corners, including the portions inside the central tile area.
  unsigned short_ink=0,open_ink=0,start_ink=0,stop_ink=0;
  for(int y=S11_TOP+SMITH_CY-7;y<=S11_TOP+SMITH_CY+7;++y) {
    for(int x=3;x<S11_SIDE;++x)if(frame[y][x]==breeze_theme.graph_grid)++short_ink;
    for(int x=LCD_WIDTH-S11_SIDE;x<LCD_WIDTH;++x)if(frame[y][x]==breeze_theme.graph_grid)++open_ink;
  }
  for(int y=SMITH_FREQ_Y-7;y<=SMITH_FREQ_Y+7;++y) {
    for(int x=10;x<160;++x)if(frame[y][x]!=breeze_theme.background)++start_ink;
    for(int x=320;x<LCD_WIDTH-10;++x)if(frame[y][x]!=breeze_theme.background)++stop_ink;
  }
  assert(short_ink && open_ink && start_ink && stop_ink);
  // Check exact alignment against independently composed margin rows.
  assert(SMITH_FREQ_MARGIN==10);
  char range_label[28];
  for(int side=0;side<2;++side) {
    int left=side?LCD_WIDTH-S11_SIDE:0;
    plot_printf(range_label,sizeof(range_label),"%qHz",side?w->live.range.stop:w->live.range.start);
    int x=side?LCD_WIDTH-10-aa_width(&aa_font_17,range_label):10;
    for(int i=0;i<S11_SIDE*18;++i)spi_buffer[i]=breeze_theme.background;
    response_overlay_font(left,S11_SIDE,18,x,9,range_label,GRID_SECONDARY,&aa_font_17);
    for(int j=0;j<18;++j)
      assert(!memcmp(&frame[SMITH_FREQ_Y-9+j][left],&spi_buffer[j*S11_SIDE],S11_SIDE*sizeof(pixel_t)));
  }

  // Both the normal font and the compact fallback use an identical row
  // extent: switching size must never leave the old larger glyphs behind.
  memcpy(reference,frame,sizeof(frame));
  response_smith_label(LCD_WIDTH-S11_SIDE,68,"1500.000000",breeze_theme.marker_manual);
  pixel_t compact[18][100];
  for(int j=0;j<18;++j)memcpy(compact[j],&frame[59+j][LCD_WIDTH-S11_SIDE],sizeof(compact[j]));
  response_smith_label(LCD_WIDTH-S11_SIDE,68,"433.123456",breeze_theme.marker_manual);
  response_smith_label(LCD_WIDTH-S11_SIDE,68,"1500.000000",breeze_theme.marker_manual);
  for(int j=0;j<18;++j)assert(!memcmp(compact[j],&frame[59+j][LCD_WIDTH-S11_SIDE],sizeof(compact[j])));
  w->smith_labels_valid=false;response_smith_labels();
  assert(!memcmp(reference,frame,sizeof(frame)));
  float re[]={.5f,-.5f},im[]={0,0};
  for(int i=0;i<SPI_BUFFER_SIZE;++i)spi_buffer[i]=GRID_BG;
  response_smith_trace(SMITH_CX-3,7,re,im,2,breeze_theme.trace_1);
  for(int i=0;i<7;++i)assert(spi_buffer[SMITH_CY*7+i]==breeze_theme.trace_1);
  assert(w->value[0][1]==.1f && w->value[1][0]==-.1f);
  host_manual_clock=true;host_ticks=1000;
  int sx,sy;assert(breeze_smith_xy(.1f,0,SMITH_CX,SMITH_CY,SMITH_R,&sx,&sy));
  response_touch(sx,S11_TOP+sy);assert(w->marker==1 && w->s11_controls);
  // No visible text erasure, nor even a text write, on unchanged scans.
  smith_side_bulk=smith_side_fill=smith_static_bulk=0;
  memcpy(reference,frame,sizeof(frame));
  response_frame(true);
  assert(!smith_side_bulk && !smith_side_fill && !memcmp(reference,frame,sizeof(frame)));
  // A changed complex sample may update R/X but must not repaint the range
  // labels or blank a margin. Frequency stays at the same marker index.
  measured[0][1][0]=.25f;measured[0][1][1]=.05f;
  response_frame(true);
  assert(smith_side_bulk==2 && !smith_static_bulk && !smith_side_fill);
  assert(!memcmp(reference[282],frame[282],(LCD_HEIGHT-282)*sizeof(frame[0])));
  measured[0][1][0]=.1f;measured[0][1][1]=0;response_frame(true);
  assert(!memcmp(reference,frame,sizeof(frame)));
  // Tap refreshes the deadline; expiry redraws the plot even without a sweep.
  assert(!memcmp(reference[282],frame[282],(LCD_HEIGHT-282)*sizeof(frame[0])));
  host_ticks=5999;host_timer_poll(&s11_timer);assert(!operation_requested);
  response_frame(false);assert(w->s11_controls);
  host_ticks=6000;host_timer_poll(&s11_timer);assert(operation_requested==OP_UI_TIMER);
  operation_requested=0;response_frame(false);assert(!w->s11_controls && !s11_timer.fn);
  // Expiry restores the exact frequency pixels from the unoccluded view.
  memcpy(reference,frame,sizeof(frame));
  response_touch(60,298);assert(ui_mode==UI_RESPONSE && w->s11_controls && w->marker==1);
  host_ticks=10999;response_touch(6,250);assert(w->s11_controls && s11_timer.fn);
  host_ticks=11000;response_frame(false);assert(w->s11_controls);
  host_ticks=15999;response_frame(false);assert(!w->s11_controls);
  assert(!memcmp(reference,frame,sizeof(frame)));
  // Millisecond counter rollover must not hide the controls prematurely.
  host_ticks=UINT32_MAX-2000;response_touch(6,250);assert(w->s11_controls);
  host_ticks=2998;response_frame(false);assert(w->s11_controls);
  host_ticks=2999;response_frame(false);assert(!w->s11_controls);
  // First hidden tap reveals controls; second tap activates Memory.
  response_touch(414,298);assert(!w->memory_menu && w->s11_controls);
  response_touch(414,298);assert(w->memory_menu && !s11_timer.fn);response_touch(350,81);
  assert(w->memory_valid && w->memory[1]==.1f && w->smith_memory_im[0]==-.1f);
  response_touch(122,270);assert(!w->memory_menu && !w->s11_controls);
  response_touch(430,65);assert(w->detail_menu && w->marker==1);
  response_frame(true);response_lever(EVT_BUTTON_SINGLE_CLICK);assert(!w->detail_menu);
  unsigned saved_analysis=antenna_analysis(),old_writes=host_flash_requests;
  uint16_t old_marker=w->marker;
  // Save must capture the full unoccluded Smith chart, including the
  // bottom frequency labels, and must leave the temporary controls hidden.
  assert(!w->s11_controls && !s11_timer.fn);
  memcpy(reference,frame,sizeof(frame));
  unsigned captures=host_screen_captures;
  response_touch(240,298);assert(w->s11_controls && !w->memory_menu);
  assert(host_screen_captures==captures && memcmp(reference,frame,sizeof(frame)));
  response_touch(240,298);
  assert(graph_save==SAVE_BMP && host_screen_captures==captures);
  response_touch(240,298);
  assert(host_screen_captures==captures+1 && !w->s11_controls && !s11_timer.fn);
  assert(w->live.graph==BR_GRAPH_SMITH && !w->smith_restore_bottom);
  assert(!memcmp(reference,frame,sizeof(frame)));
  unsigned exports=host_s2p_exports;
  response_touch(240,298);response_touch(240,298);
  response_lever(EVT_DOWN);response_lever(EVT_BUTTON_SINGLE_CLICK);
  assert(graph_save==SAVE_WAIT && !w->s11_controls);
  ui_tune_frame(false);assert(host_s2p_exports==exports);
  ui_tune_frame(true);assert(host_s2p_exports==exports+1 && !graph_save);
  // Read the actual screenshot file and verify every RGB pixel, rather
  // than only comparing the final framebuffer after Save has returned.
  FILE *shot=fopen("breeze-screenshot.ppm","rb");assert(shot);
  static const char ppm_header[]="P6\n480 320\n255\n";
  char hdr[sizeof(ppm_header)-1];
  assert(fread(hdr,1,sizeof(hdr),shot)==sizeof(hdr) && !memcmp(hdr,ppm_header,sizeof(hdr)));
  for(int y=0;y<LCD_HEIGHT;++y)for(int x=0;x<LCD_WIDTH;++x) {
    unsigned v=reference[y][x];v=((v&255)<<8)|(v>>8);
    assert(fgetc(shot)==(int)(((v>>11)&31)*255/31));
    assert(fgetc(shot)==(int)(((v>>5)&63)*255/63));
    assert(fgetc(shot)==(int)((v&31)*255/31));
  }
  assert(fgetc(shot)==EOF);assert(!fclose(shot));
  assert(w->ready && response_memory_matches() && w->marker==old_marker);
  assert(antenna_analysis()==saved_analysis && !w->antenna.res.hz && !w->antenna.min.hz);
  assert(host_flash_requests==old_writes);
  operation_requested=0;host_ticks+=S11_TIMEOUT;host_timer_poll(&s11_timer);response_frame(false);
  assert(!operation_requested && !w->s11_controls && !memcmp(reference,frame,sizeof(frame)));
  // The next hidden tap only reveals buttons; Back is a second tap.
  response_touch(80,298);assert(ui_mode==UI_RESPONSE && w->s11_controls);
  response_touch(80,298);assert(ui_mode==UI_MENU && host_flash_requests==old_writes && !s11_timer.fn);
  assert(antenna_graph()==3);
  host_manual_clock=false;
  assert(h4_mode_view_for(H4_MODE_RESPONSE)->measure==response_saved);
  puts("Shared antenna setup: touch, direct four-state analysis cycle, unchanged menu, graph independence, S11 plots, M1, Memory, RES/MIN, Analysis cycle, M1 details, scale, Smith-only full-size chart, timed controls, atomic cached labels, complex memory, details and clean Smith screenshot: PASS");
}
static void cable_test_samples(bool shorted, float length, float vf) {
  for(int i=0;i<sweep_points;++i){
    double phase=-4.0*3.14159265358979323846*getFrequency(i)*length/(299792458.0*vf);
    measured[0][i][0]=(shorted?-1:1)*cos(phase);
    measured[0][i][1]=(shorted?-1:1)*sin(phase);
  }
}
static void test_cable_screen(void) {
  unsigned flags=cal_status;int oldvf=velocity_factor;float oldlen=real_cable_len;
  h4_mode_range *p=h4_mode_range_for(H4_MODE_CABLE),saved=*p;
  mode_active=H4_MODE_CABLE;p->swr_scale=0;velocity_factor=66;
  cal_status=0;host_sd_status=BR_SD_USED;host_sd_length=12.48f;
  cable_open();ui_tune_frame(false);
  breeze_cable_workspace_t *w=&breeze_plot_memory.cable;
  assert(w->ready && w->result.valid==15 && breeze_header_cal==BREEZE_CAL_CA_OK);
  assert(breeze_cal_state()==BREEZE_CAL_OFF && frame[4][337]==BREEZE_HEADER_BG);
  assert(!strcmp(cable_termination(),"OPEN"));
  assert(save_ppm("build/cable-analysis.ppm"));
  assert(frame[282][7]==GRID_HIGHLIGHT && frame[283][8]==GRID_HIGHLIGHT && frame[284][9]==GRID_SELECTED);
  assert(frame[166][6]==AT_BG && frame[167][7]==AT_BG);
  // Termination-only updates must not touch the main number, footer or labels.
  memcpy(reference,frame,sizeof(frame));
  int end_x=w->termination_x;
  assert(end_x>=320 && end_x<374);
  pixel_t end_color=aa_mix(AT_YELLOW,GRID_SECONDARY,7);
  bool end_ink=false;
  for(int y=100;y<128;++y) for(int x=end_x;x<end_x+100;++x)
    if(frame[y][x]==end_color) end_ink=true;
  assert(end_ink);
  w->result.termination=BR_CABLE_TERM_SHORT;cable_update();
  assert(w->termination_x==end_x && memcmp(reference,frame,sizeof(frame)));
  for(int y=0;y<LCD_HEIGHT;++y) for(int x=0;x<LCD_WIDTH;++x)
    if(y<100 || y>=128 || x<end_x || x>=end_x+100) assert(reference[y][x]==frame[y][x]);
  w->result.termination=BR_CABLE_TERM_UNKNOWN;cable_update();
  w->result.termination=BR_CABLE_TERM_OPEN;cable_update();
  assert(!memcmp(reference,frame,sizeof(frame)));
  // Footer status changes only the gap between the actual range and point labels.
  char footer_range[48],footer_points[16];
  cable_range_text(footer_range,sizeof(footer_range));
  cable_points_text(footer_points,sizeof(footer_points));
  int footer_left=8+aa_width(&aa_font_13,footer_range)+6;
  int footer_right=472-aa_width(&aa_font_13,footer_points)-6;
  w->result.status=BR_CABLE_CHECK_RANGE;cable_update();
  assert(memcmp(reference,frame,sizeof(frame)));
  for(int y=0;y<LCD_HEIGHT;++y) for(int x=0;x<LCD_WIDTH;++x)
    if(y<266 || y>=282 || x<footer_left || x>=footer_right) assert(reference[y][x]==frame[y][x]);
  w->result.status=BR_CABLE_OK;cable_update();
  assert(!memcmp(reference,frame,sizeof(frame)));
  // Moving the label as the number changes must leave no stale pixels.
  float saved_length=w->result.length_m;cable_background();
  w->result.length_m=124999;cable_update();
  assert(w->termination_x>=end_x && w->termination_x<=374);
  memcpy(reference,frame,sizeof(frame));cable_background();
  assert(!memcmp(reference,frame,sizeof(frame)));
  w->result.length_m=saved_length;cable_update();
  memcpy(reference,frame,sizeof(frame));cable_background();
  assert(!memcmp(reference,frame,sizeof(frame)));
  // Repeating the same sweep makes no writes; a focus change updates only footer tiles.
  bulk_calls=pixels_written=0;ui_tune_frame(true);assert(!pixels_written);
  memcpy(reference,frame,sizeof(frame));
  cable_lever(EVT_UP);assert(w->focus==1 && !memcmp(reference,frame,282*LCD_WIDTH*sizeof(pixel_t)));
  assert(frame[282][7]==GRID_BORDER && frame[283][8]==GRID_EXIT && frame[283][164]==GRID_HIGHLIGHT);
  cable_lever(EVT_DOWN);assert(w->focus==0 && !memcmp(reference,frame,sizeof(frame)));
  // Different menu/measurement backgrounds must not form a rectangle behind the large digits.
  pixel_t old_menu_bg=breeze_theme.menu_background,old_plot_bg=breeze_theme.background;
  breeze_theme.menu_background=RGB565(20,40,60);breeze_theme.background=RGB565(7,11,15);
  cable_background();assert(frame[60][0]==AT_BG && frame[64][8]==AT_BG && frame[64][471]==AT_BG && frame[165][0]==AT_BG);
  breeze_theme.menu_background=old_menu_bg;breeze_theme.background=old_plot_bg;cable_background();
  host_sd_term=BR_CABLE_TERM_SHORT;ui_tune_frame(false);assert(!strcmp(cable_termination(),"SHORT"));
  memcpy(reference,frame,sizeof(frame));cable_background();assert(!memcmp(reference,frame,sizeof(frame)));
  host_sd_result_valid=false;ui_tune_frame(false);
  assert(!w->result.valid && !strcmp(cable_termination(),"Unknown") && breeze_header_cal==BREEZE_CAL_CA_OK);
  host_sd_result_valid=true;p->swr_scale=1;real_cable_len=12.48f;ui_tune_frame(false);
  assert(w->ready && w->measure_vf && w->result.vf_percent==66);
  assert(save_ppm("build/cable-vf.ppm"));
  cable_touch(240,298);assert(w->details);assert(save_ppm("build/cable-details.ppm"));
  cable_touch(60,298);assert(!w->details);
  unsigned captures=host_screen_captures;cable_touch(420,298);assert(host_screen_captures==captures+1);
  host_sd_status=BR_SD_ABSENT;cal_status=SIM_FULL_CAL;ui_tune_frame(true);
  assert(!w->ready&&!w->result.valid&&breeze_header_cal==BREEZE_CAL_CA_BAD);
  assert(frame[4][337]==BREEZE_STATUS_RED && ui_cable_adaptive_idle() && !(sweep_mode&SWEEP_ONCE));
  cable_touch(60,298);assert(ui_mode==UI_MENU);
  assert(breeze_header_cal==BREEZE_CAL_CA_BAD || (breeze_header_status(false),breeze_header_cal==BREEZE_CAL_CA_BAD));
  settings_session=true;breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_HIDDEN);settings_session=false;
  mode_active=H4_MODE_SWR;breeze_header_status(false);assert(breeze_header_cal==breeze_cal_state());
  *p=saved;cal_status=flags;velocity_factor=oldvf;real_cable_len=oldlen;
  host_sd_length=20;host_sd_term=BR_CABLE_TERM_OPEN;
  puts("Cable Analysis: independent CAL / CAL CA, no fallback, live result, termination, VF, details, Save / Back: PASS");
}
static void test_loss_screen(void) {
  const int oldflags=cal_status,oldpower=cal_power,oldpoints=sweep_points,oldvf=velocity_factor;
  const uint32_t olda=cal_frequency0,oldb=cal_frequency1;
  const int oldcalpoints=cal_sweep_points;const float oldlen=real_cable_len;
  h4_mode_range *p=h4_mode_range_for(H4_MODE_CABLE_LOSS),saved=*p;
  h4_mode_defaults(p);p->swr_scale=H4_LENGTH_NONE;p->swr_limit=0;
  host_open_mode(H4_MODE_CABLE_LOSS);set_sweep_range(100000,100000000);sweep_points=401;
  cal_frequency0=sweep_start;cal_frequency1=sweep_stop;cal_sweep_points=sweep_points;cal_power=current_props._power;cal_status=SIM_FULL_CAL;
  const h4_mode_id ids[]={H4_MODE_SWR,H4_MODE_MULTI,H4_MODE_ANTENNA_ANALYSIS,H4_MODE_RESPONSE,H4_MODE_CABLE_LOSS,H4_MODE_CABLE_LOSS};
  for(unsigned i=0;i<6;i++){
    mode_active=ids[i];p->swr_limit=i==5;
    menu_stack[0]=menu_cal;
    for(cable_sd_header=0;cable_sd_header<=2;cable_sd_header++){
      cal_status=SIM_FULL_CAL&~(CALSTAT_ET|CALSTAT_EX);
      breeze_cal_sync(true);breeze_header_status(false);
      assert(breeze_header_cal==((i==3||i==5)?BREEZE_CAL_S21:BREEZE_CAL_OK));
      cal_status=SIM_FULL_CAL;cal_frequency0++;
      breeze_cal_sync(true);breeze_header_status(false);
      assert(!(cal_status&CALSTAT_APPLY)&&breeze_header_cal==BREEZE_CAL_OFF);
      cal_frequency0--;cal_power++;
      breeze_cal_sync(true);breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_PWR);
      cal_power--;cal_sweep_points--;
      breeze_cal_sync(true);breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_INT);
      cal_sweep_points++;breeze_cal_sync(true);breeze_header_status(false);
      assert((cal_status&CALSTAT_APPLY)&&breeze_header_cal==BREEZE_CAL_OK);
    }
  }
  puts("Calibration menu: OSL/SOLT, power, range, grid and advanced SD isolation: PASS");
  p->swr_limit=0;host_open_mode(H4_MODE_CABLE_LOSS);
  velocity_factor=66;real_cable_len=12.48f;
  menu_draw(-1);assert(save_ppm("build/cable-loss-setup.ppm"));
  click(350,140);assert(menu_stack[menu_current_level]==menu_loss_length);
  assert(loss_menu_disabled(&menu_loss_length[1])&&loss_menu_disabled(&menu_loss_length[2]));
  click(240,70);assert(p->swr_scale==H4_LENGTH_MANUAL && !loss_menu_disabled(&menu_loss_length[1]) && loss_menu_disabled(&menu_loss_length[2]));
  click(240,70);assert(p->swr_scale==H4_LENGTH_AUTO && loss_menu_disabled(&menu_loss_length[1]) && !loss_menu_disabled(&menu_loss_length[2]));
  assert(save_ppm("build/cable-loss-length.ppm"));
  click(120,280);assert(menu_stack[menu_current_level]==menu_mode_loss_actions);
  host_sd_status=BR_SD_USED;host_sd_length=12.48f;
  cable_test_samples(false,12.48f,.66f);
  response_open();response_frame(true);response_frame(true);
  breeze_response_workspace_t *w=&breeze_plot_memory.response;
  assert(w->ready && w->loss_length_attempted && fabsf(w->loss_length-12.48f)<.1f);
  assert(breeze_header_cal==BREEZE_CAL_OK);
  cal_sweep_points=201;breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_INT);cal_sweep_points=sweep_points;
  cal_power++;breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_PWR);cal_power--;
  cal_status=0;breeze_header_status(false);assert(breeze_header_cal==BREEZE_CAL_OFF);cal_status=SIM_FULL_CAL;
  unsigned shots=host_screen_captures,exports=host_s2p_exports;
  response_touch(300,298);
  assert(!graph_save && host_screen_captures==shots+1);
  response_back();host_sd_status=BR_SD_ABSENT;p->swr_limit=1;
  for(int i=0;i<sweep_points;++i){
    double phase=-6.283185307179586*12.48*getFrequency(i)/(299792458.0*.66);
    double a=pow(10.0,-(0.5+4.0*i/(sweep_points-1))/20.0);
    measured[1][i][0]=a*cos(phase);measured[1][i][1]=a*sin(phase);
  }
  response_open();response_frame(true);response_frame(true);
  assert(w->ready && w->loss_length_attempted && fabsf(w->loss_length-12.48f)<.05f);
  assert(breeze_header_cal==BREEZE_CAL_OK);
  assert(fabsf(w->value[0][0]-.5f)<.01f && fabsf(w->value[0][400]-4.5f)<.01f);
  assert(save_ppm("build/cable-loss-s21.ppm"));
  char header[GRAPH_S2P_HEADER_SIZE];
  unsigned header_len=graph_s2p_header(header);assert(header_len==strlen(header));
  assert(strstr(header,"! B1 3 1 0\r\n! L=12.480\r\n! V=0.660\r\n"));
  response_touch(300,298);assert(graph_save==SAVE_BMP);
  response_touch(390,298);ui_tune_frame(false);assert(host_s2p_exports==exports);
  ui_tune_frame(true);assert(!graph_save && host_s2p_exports==exports+1);
  response_touch(300,298);response_touch(240,298);
  assert(!graph_save && host_screen_captures==shots+2);
  check_response_s2p();
  response_touch(420,298);assert(w->memory_menu);response_memory_action(0);assert(w->memory_valid);response_memory_action(3);
  response_zoom();assert(w->zoom==2);response_frame(true);assert(w->loss_length_attempted);
  response_back();assert(sweep_start==100000&&sweep_stop==100000000);
  p->swr_scale=H4_LENGTH_NONE;response_open();response_frame(true);response_frame(true);assert(w->ready && w->loss_length==0);
  velocity_factor=100;graph_s2p_header(header);
  assert(strstr(header,"! V=1.000\r\n"));
  velocity_factor=66;p->expansion=7;graph_s2p_header(header);p->expansion=0;
  assert(!strstr(header,"! L=") && strstr(header,"! V=0.667\r\n"));
  cal_status&=~CALSTAT_ET;response_frame(true);assert(!w->ready && !w->loss_length);
  response_back();
  p->swr_scale=H4_LENGTH_MANUAL;cal_status=SIM_FULL_CAL;response_open();response_frame(true);response_frame(true);assert(w->ready && fabsf(w->loss_length-12.48f)<.01f);
  graph_s2p_header(header);assert(strstr(header,"! L=12.480\r\n"));response_back();
  char text[28];response_loss_length_text(text,"Est. length: ",.1012f);
  assert(!strcmp(text,"Est. length: 101.2 mm"));
  response_loss_length_text(text,"Length: ",12.48f);assert(!strcmp(text,"Length: 12.480 m"));
  p->swr_scale=H4_LENGTH_AUTO;p->swr_limit=1;
  for(int i=0;i<sweep_points;++i){
    double phase=-6.283185307179586*.1012*getFrequency(i)/(299792458.0*.66);
    double a=pow(10.0,-(.0284+.004*sin(i*.2))/20.0);
    measured[1][i][0]=a*cos(phase);measured[1][i][1]=a*sin(phase);
  }
  response_open();response_frame(true);response_frame(true);
  assert(w->ready && fabsf(w->loss_length-.1012f)<.0005f);
  w->axis[0].lo=-.75f;w->axis[0].hi=.75f;
  response_background();response_graph_draw();
  for(unsigned c=0;c<2;++c)for(int i=0;i<=6;++i){
    float factor=c?100.0f/w->loss_length:1.0f;
    response_loss_tick(text,(-.75f+.25f*i)*factor,.25f*factor,c?60:46);
    assert(aa_width(&aa_font_13,text)<=(c?60:46)-4);
    int y=FR_Y+(FR_H-1)*i/6;bool ink=false;
    for(int row=y-6;row<=y+6;++row)for(int x=c?FR_X+FR_W:0;x<(c?LCD_WIDTH:FR_X);++x)
      if(frame[row][x]!=breeze_theme.background)ink=true;
    assert(ink);
  }
  assert(save_ppm("build/cable-loss-short.ppm"));response_back();
  host_sd_length=20;*p=saved;cal_status=oldflags;cal_power=oldpower;sweep_points=oldpoints;velocity_factor=oldvf;real_cable_len=oldlen;cal_frequency0=olda;cal_frequency1=oldb;cal_sweep_points=oldcalpoints;
  puts("Cable Loss UI: length menu / disabled states / S11 and S21 / manual and none / zoom / memory / full calibration: PASS");
}
static void test_adaptive_sd_ui(void) {
  h4_mode_range *p=h4_mode_range_for(H4_MODE_CABLE),saved=*p;
  unsigned oldflags=cal_status;int oldvf=velocity_factor;
  p->swr_scale=0;velocity_factor=66;cal_status=0;
  host_sd_status=BR_SD_USED;unsigned searches=host_sd_searches;
  mode_active=H4_MODE_CABLE;cable_open();ui_tune_frame(false);
  breeze_cable_workspace_t *w=&breeze_plot_memory.cable;
  assert(w->ready&&w->sd_search==BR_SD_USED&&w->points==76&&w->result.length_m==20);
  assert(breeze_header_cal==BREEZE_CAL_CA_OK&&ui_cable_adaptive_idle());
  assert(host_sd_searches==searches+1);
  assert(save_ppm("build/cable-adaptive-sd.ppm"));
  // Repeated acquisition updates the live report without resetting focus.
  w->focus=1;cable_buttons();host_sd_length=1.052f;host_sd_points=126;host_sd_ms=288;
  ui_tune_frame(false);assert(host_sd_searches==searches+2);
  assert(w->ready&&w->result.length_m==1.052f&&w->points==126&&w->elapsed_ms==288&&w->focus==1);
  assert(!(sweep_mode&SWEEP_ONCE));
  // Incremental live footer and report equal a clean full redraw.
  memcpy(reference,frame,sizeof(frame));cable_background();assert(!memcmp(reference,frame,sizeof(frame)));
  cable_touch(240,298);assert(w->details&&ui_cable_adaptive_idle());
  host_sd_length=16.063f;host_sd_points=84;host_sd_ms=206;
  ui_tune_frame(false);assert(w->details&&w->result.length_m==16.063f&&host_sd_searches==searches+3);
  host_sd_status=BR_SD_ABORTED;ui_tune_frame(false);
  assert(w->details&&w->result.length_m==16.063f&&w->sd_search==BR_SD_USED);
  host_sd_status=BR_SD_USED;cable_touch(60,298);cable_touch(60,298);
  assert(ui_mode==UI_MENU&&!ui_cable_adaptive_idle());
  host_sd_status=BR_SD_ERROR;cable_open();ui_tune_frame(false);
  assert(w->sd_search==BR_SD_ERROR&&!w->result.valid&&breeze_header_cal==BREEZE_CAL_CA_BAD);
  assert(!strcmp(cable_status(),""));
  searches=host_sd_searches;ui_tune_frame(false);assert(host_sd_searches==searches);
  host_ticks+=250;host_sd_status=BR_SD_USED;ui_tune_frame(false);
  assert(host_sd_searches==searches+1&&w->result.valid&&w->sd_search==BR_SD_USED);
  host_sd_status=BR_SD_ABSENT;ui_tune_frame(false);
  assert(ui_cable_adaptive_idle()&&!w->ready&&!(sweep_mode&SWEEP_ONCE)&&breeze_header_cal==BREEZE_CAL_CA_BAD);
  cable_touch(60,298);
  host_sd_length=20;host_sd_points=76;host_sd_ms=350;
  *p=saved;p=h4_mode_range_for(H4_MODE_CABLE_LOSS);saved=*p;
  p->swr_scale=H4_LENGTH_AUTO;p->swr_limit=0;mode_active=H4_MODE_CABLE_LOSS;
  set_sweep_range(100000,100000000);sweep_points=401;
  cal_frequency0=sweep_start;cal_frequency1=sweep_stop;cal_sweep_points=sweep_points;cal_power=current_props._power;cal_status=SIM_FULL_CAL;
  host_sd_status=BR_SD_USED;searches=host_sd_searches;
  response_open();response_frame(false);breeze_response_workspace_t *v=&breeze_plot_memory.response;
  assert(v->loss_length_attempted&&v->loss_sd==BR_SD_USED&&v->loss_length==20&&!v->ready);
  assert(host_sd_searches==searches+1);cable_test_samples(false,20,.66f);response_frame(true);
  assert(v->ready&&v->loss_length==20&&host_sd_searches==searches+1);
  response_back();host_sd_status=BR_SD_ERROR;response_open();response_frame(false);
  assert(v->loss_length_attempted&&v->loss_sd==BR_SD_ERROR&&v->loss_length==0);
  response_frame(true);assert(v->ready&&v->loss_length==0&&breeze_header_cal==BREEZE_CAL_CA_BAD);response_back();
  host_sd_status=BR_SD_ABSENT;response_open();response_frame(false);
  assert(v->loss_length_attempted&&v->loss_length==0);
  cable_test_samples(false,20,.66f);response_frame(true);assert(v->ready&&v->loss_length==0);response_back();
  *p=saved;host_sd_status=BR_SD_ABSENT;cal_status=oldflags;velocity_factor=oldvf;
  puts("Adaptive SD UI: cyclic Analysis / footer / Details / cancellation / Back / retry / no fallback / one-shot Loss: PASS");
}
/* Independent double-precision Lanczos reference for lookup accuracy. */
static double tdr_sinc_reference(const float *v,unsigned n,double t) {
  double sum=0,norm=0;
  for(int i=(int)n-3;i<=(int)n+4;++i) {
    if(i<0 || i>=(int)BR_TDR_SAMPLES)continue;
    double z=3.14159265358979323846*((int)n-i+t);
    double weight=z==0?1:sin(z)/z*sin(z*.25)/(z*.25);
    sum+=weight*v[i];norm+=weight;
  }
  return sum/norm;
}
static void test_tdr_sinc(void) {
  float v[BR_TDR_SAMPLES],neg[BR_TDR_SAMPLES];
  for(unsigned i=0;i<BR_TDR_SAMPLES;++i)v[i]=.32f;
  for(unsigned i=0;i<BR_TDR_SAMPLES-1;++i)
    for(unsigned j=0;j<20;++j)assert(fabsf(tdr_sinc(v,i,j*.05f)-.32f)<1e-6f);
  for(unsigned i=0;i<BR_TDR_SAMPLES;++i){v[i]=sinf(i*.83f);neg[i]=-v[i];}
  double sinc_error=0,linear_error=0;
  for(unsigned i=0;i<BR_TDR_SAMPLES;++i) {
    assert(tdr_sinc(v,i,0)==v[i]);
    if(i==BR_TDR_SAMPLES-1)break;
    for(unsigned j=1;j<20;++j) {
      float t=j*.05f,y=tdr_sinc(v,i,t);
      assert(isfinite(y));
      assert(fabs(y-tdr_sinc_reference(v,i,t))<.003);
      assert(fabsf(y+tdr_sinc(neg,i,t))<1e-6f);
      if(i>=4 && i<BR_TDR_SAMPLES-5) {
        double truth=sin((i+(double)t)*.83);
        sinc_error+=fabs(y-truth);
        linear_error+=fabs(v[i]+t*(v[i+1]-v[i])-truth);
      }
    }
  }
  assert(sinc_error<linear_error*.2);
  // A peak outside the displayed range must still influence interpolation
  // near that range edge; signed samples are never modified.
  memset(v,0,sizeof v);v[103]=1;
  assert(fabsf(tdr_sinc(v,100,.5f))>.01f);
  puts("TDR Sinc: exact FFT nodes, DC preservation, signs, bounded edges, Lanczos reference and sine accuracy: PASS");
}
static void test_tdr_ui(void){
  h4_mode_range *p=h4_mode_range_for(H4_MODE_TDR),saved=*p;
  unsigned old_vf=velocity_factor;mode_active=H4_MODE_TDR;velocity_factor=69;
  p->cable_len=5;p->expansion=5;p->swr_scale=BR_TDR_NORMAL;
  host_tdr_status=BR_SD_USED;host_tdr_uhf=true;host_tdr_short=false;
  unsigned n=host_tdr_scans;tdr_open(0);assert(ui_mode==UI_TDR && plot_cache_tdr_owned() && ui_cable_adaptive_idle());
  breeze_tdr_ui_workspace_t *w=&breeze_plot_memory.tdr;
  assert(!w->ready);tdr_frame(false);assert(w->ready && w->live[w->marker]>.5f && host_tdr_scans==n+1);
  assert(tdr_peak()==w->marker && w->marker_labels[1][0][0]=='M' && w->marker_labels[1][0][1]=='2');
  // Check auto selection on a signed response, ignore zero distance, no overshoot or alias outside display.
  float fixture[BR_TDR_SAMPLES];memcpy(fixture,w->live,sizeof fixture);memset(w->live,0,sizeof w->live);
  assert(tdr_peak()==0);w->live[0]=1;w->live[1]=.4f;w->live[2]=-.8f;
  w->live[tdr_last_marker()+1]=2;
  assert(tdr_peak()==2);
  memcpy(w->live,fixture,sizeof fixture);
  bulk_calls=pixels_written=0;tdr_frame(false);assert(host_tdr_scans==n+2 && !pixels_written);
  unsigned saves=host_screen_captures;tdr_touch(300,298);assert(host_screen_captures==saves+1 && host_tdr_scans==n+2);
  float spacing=w->plan.spacing_m;unsigned m=w->marker;
  tdr_touch(180,298);assert(w->zoom==2 && w->plan.spacing_m==spacing && w->marker==m && host_tdr_scans==n+2);
  tdr_touch(180,298);assert(w->zoom==4 && tdr_peak()==m && !memcmp(fixture,w->live,sizeof fixture));
  // Flat trace: exact zoomed FFT sample center has a 3x3 dot; adjacent
  // height outside the one-pixel interpolated line remains background.
  float flat[BR_TDR_SAMPLES]={0};
  int sx=tdr_visible_x(w->marker),tile=sx-4;
  assert(sx>=46+4 && sx<46+422-4);
  memset(spi_buffer,0,sizeof spi_buffer);
  tdr_trace(flat,tile,9,breeze_theme.trace_1);
  assert(spi_buffer[(tdr_y(0)-1)*9+4]==breeze_theme.trace_1);
  tdr_touch(180,298);assert(w->zoom==1);
  sx=tdr_visible_x(w->marker);tile=sx-4;
  memset(spi_buffer,0,sizeof spi_buffer);
  tdr_trace(flat,tile,9,breeze_theme.trace_1);
  assert(spi_buffer[(tdr_y(0)-1)*9+4]==0);
  tdr_touch(46,156);assert(w->marker==0);tdr_touch(467,156);assert(w->marker==tdr_last_marker() && tdr_distance()<=5);
  tdr_lever(EVT_DOWN);assert(w->marker==tdr_last_marker()-1);
  host_long_push=true;tdr_lever(EVT_BUTTON_SINGLE_CLICK);assert(w->controls && w->focus==0);
  tdr_lever(EVT_UP);assert(w->focus==1);tdr_lever(EVT_BUTTON_SINGLE_CLICK);assert(w->zoom==2);
  host_long_push=true;tdr_lever(EVT_BUTTON_SINGLE_CLICK);assert(!w->controls);
  tdr_touch(410,298);assert(w->memory_menu);tdr_touch(240,81);assert(w->memory_valid && w->memory_visible);
  tdr_frame(false);assert(host_tdr_scans==n+2);tdr_touch(120,270);assert(!w->memory_menu && tdr_memory_matches());
  float old[BR_TDR_SAMPLES];memcpy(old,w->live,sizeof old);
  host_tdr_status=BR_SD_ABORTED;tdr_frame(false);assert(!memcmp(old,w->live,sizeof old) && !w->stale);
  host_tdr_status=BR_SD_ERROR;tdr_frame(false);assert(w->stale && w->ready && cable_sd_header==0 && !memcmp(old,w->live,sizeof old));
  n=host_tdr_scans;tdr_frame(false);assert(host_tdr_scans==n);
  host_ticks+=250;host_tdr_status=BR_SD_USED;host_tdr_short=true;tdr_frame(false);
  assert(!w->stale && cable_sd_header==1 && tdr_memory_matches() && !memcmp(old,w->memory,sizeof old));
  unsigned peak=(unsigned)(2.5f/w->plan.spacing_m+.5f);assert(w->live[peak]<-.5f && tdr_peak()==peak);
  host_tdr_uhf=false;tdr_frame(false);assert(w->plan.reduced && !tdr_memory_matches() && w->memory_valid);
  tdr_touch(410,298);tdr_touch(360,270);assert(!w->memory_valid);tdr_touch(120,270);
  tdr_touch(60,298);assert(ui_mode==UI_MENU && plot_cache_breeze_owned() && !ui_cable_adaptive_idle());
  p->cable_len=120;velocity_factor=1;p->expansion=0;tdr_open(0);assert(ui_mode==UI_MENU && plot_cache_breeze_owned());
  p->cable_len=5;velocity_factor=69;p->expansion=5;host_tdr_status=BR_SD_ERROR;tdr_open(0);tdr_frame(false);assert(!w->ready && w->failed && !w->stale);tdr_touch(60,298);
  *p=saved;velocity_factor=old_vf;host_tdr_uhf=true;host_tdr_short=false;host_tdr_status=BR_SD_USED;
  puts("Cable TDR UI: continuous frames, signed curve, marker/zoom, joystick, memory, stale/retry, reduced bandwidth, cache release: PASS");
}
static bool launcher_available(int i){return i>=0 && i<9;}
#include "launcher_shared.inc"
#include "breeze_about.inc"
static void check_art(const uint8_t *src,const uint8_t *end,const uint16_t *pairs,
                      unsigned shift,unsigned pixels,unsigned expected){
  unsigned pending=AA_NO_RUN,hash=2166136261u;
  while(src<end || pending!=AA_NO_RUN){
    unsigned code=pair_next_run(&src,&pending,pairs);
    hash=(hash^code)*16777619u;
    unsigned n=(code>>shift)+1;
    assert(n<=pixels);
    pixels-=n;
  }
  assert(!pixels && hash==expected);
}
static void test_digit_pairs(void){
  // FNV-1a of each original 0061a RLE stream, including dot and minus.
  static const unsigned original[]={
    0xa78a4efdu,0x8a3e2427u,0xec9480f4u,0xbd5c3986u,
    0x710e5e17u,0x06dfc31eu,0xb224ee7eu,0x4e2b0ab3u,
    0xdd5f45f5u,0x92aef6c0u,0xc5252416u,0x7fef94cau,
  };
  for(unsigned i=0;i<12;i++){
    unsigned end=i==11?sizeof swr_runs:swr_glyphs[i+1].offset;
    assert(swr_glyphs[i].offset<end && end<=sizeof swr_runs);
    check_art(swr_runs+swr_glyphs[i].offset,swr_runs+end,swr_pairs,4,
              swr_glyphs[i].width*SWR_GLYPH_HEIGHT,original[i]);
  }
}
static void test_about(void){
  check_art(about_logo,about_logo+sizeof about_logo,about_logo_pairs,4,312*58,0x8083df7fu);
  simulated_mv=3980;sim_stack_free=464;lc_active=false;sweep_points=401;
  grid_fill(0,0,480,36,BREEZE_HEADER_BG);
  grid_fill(0,35,480,1,BREEZE_HEADER_RULE);
  breeze_header_title("About",15,224);
  about_static();
  int previous=-2;
  about_live("2026/12/19  12:34:56  (LSI)",breeze_header_update(true,true),&previous);
  assert(breeze_header_cal==BREEZE_CAL_HIDDEN && save_ppm("build/about.ppm"));
  unsigned ink=0;
  for(int y=7;y<23;y++)for(int x=238;x<334;x++)ink+=frame[y][x]!=BREEZE_HEADER_BG;
#ifdef BREEZE_SHOW_STACK
  assert(ink);
#else
  assert(!ink);
#endif
  bulk_calls=pixels_written=0;
  about_live(NULL,breeze_header_update(false,true),&previous);
  assert(!pixels_written && !bulk_calls);
  about_live(NULL,3981,&previous);assert(pixels_written && pixels_written<4000);
  assert(aa_width(&aa_font_17,"LC OSL Adv.")<=160);
  assert(frame[271][288]==GRID_BORDER && frame[272][289]==GRID_TILE);
  assert(frame[287][299]==GRID_TEXT);
  assert(about_coffee_hit(369,293) && !about_coffee_hit(287,293));
  memcpy(reference,frame,sizeof frame);
  assert(aa_width(&aa_font_13,"Write failed")<=76);
  h4_write_warning();
  assert(!memcmp(reference,frame,sizeof frame));
  about_support();
  assert(save_ppm("build/support.ppm"));
  grid_fill(0,0,480,36,BREEZE_HEADER_BG);
  grid_fill(0,35,480,1,BREEZE_HEADER_RULE);
  breeze_header_title("About",15,224);
  about_static();
  previous=-2;
  breeze_header_update(true,true);
  about_live("2026/12/19  12:34:56  (LSI)",3981,&previous);
  assert(!memcmp(reference,frame,sizeof frame));
  breeze_theme_t saved=breeze_theme;
  GRID_TILE=RGB565(230,235,240);
  GRID_TEXT=RGB565(24,32,40);
  GRID_BORDER=RGB565(90,100,110);
  about_coffee();
  assert(frame[271][288]==GRID_BORDER && frame[272][289]==GRID_TILE);
  assert(frame[287][299]==GRID_TEXT);
  breeze_theme=saved;
  about_coffee();
}
static void test_lc_screen(void){
  host_launcher=false;simulated_mv=3980;operation_requested=0;lc_enter(0);
  lc_workspace *w=&breeze_plot_memory.lc;
  assert(ui_mode==UI_LC && lc_active && !w->cal);
  assert(breeze_header_cal==BREEZE_CAL_HIDDEN);
  lc_touch(300,299);assert(!w->zero);
  w->nominal=47;w->filtered=47.32f;w->srf=0;w->hz=91995902;w->mask=3;
  ui_tune_frame(false);assert(w->ready);
  char buf[16];const char *unit;
  lc_format(buf,sizeof buf,&unit);assert(!strcmp(buf,"47.32")&&!strcmp(unit,"nH"));
  assert(breeze_header_cal==BREEZE_CAL_OK);
  sim_stack_free=464;lc_update();
  assert(save_ppm("build/lc-nh.ppm"));
  bulk_calls=pixels_written=0;lc_update();assert(!bulk_calls&&!pixels_written);
  w->nominal=-1;w->filtered=102.4f;w->srf=0;w->hz=31250000;
  lc_update();lc_format(buf,sizeof buf,&unit);assert(!strcmp(buf,"102.4")&&!strcmp(unit,"pF"));
  assert(q_available());
  assert(save_ppm("build/lc-pf.ppm"));
  w->filtered=10000;w->srf=25000000;lc_update();
  lc_touch(414,298);ui_tune_frame(false);assert(w->plot && w->z_plot && w->ready);
  assert(w->peak==100 && qhz(100)==25000000 && w->q[200]);
  q_move(53);assert(save_ppm("build/plot-z.ppm"));
  memcpy(reference,frame,sizeof frame);q_plot(-1);assert(!memcmp(reference,frame,sizeof frame));
  lc_touch(165,298);ui_tune_frame(false);assert(w->q_full && qhz(200)==100000000);
  q_move(135);unsigned zheld=qhz(w->cursor);
  lc_touch(310,298);ui_tune_frame(false);assert(w->z_plot && qhz(w->cursor)==zheld);
  assert(save_ppm("build/plot-z-full.ppm"));
  lc_touch(35,298);ui_tune_frame(false);assert(!w->plot);
  w->ready=true;w->cal=true;
  w->nominal=1;w->filtered=4700;w->hz=1650000;w->srf=32600000;w->mask=1;w->focus=2;
  lc_update();lc_format(buf,sizeof buf,&unit);assert(!strcmp(buf,"4.70")&&!strcmp(unit,S_MICRO "H"));
  assert(save_ppm("build/lc-uh.ppm"));
  memcpy(reference,frame,sizeof frame);lc_background();assert(!memcmp(reference,frame,sizeof frame));
  w->mask=3;w->srf=32631580;w->hz=22000000;
  lc_touch(414,298);assert(w->plot && w->q_pending);
  ui_tune_frame(false);assert(w->ready && w->q[w->peak]==986 && abs((int)w->peak-100)<=6);
  assert(save_ppm("build/plot-q.ppm"));
  lc_touch(251,170);assert(w->cursor==100);
  lc_lever(EVT_UP);assert(w->cursor==101);
  sim_q_repeats=9;lc_lever(EVT_UP);assert(w->cursor==113 && !sim_q_repeats);
  unsigned held=qhz(w->cursor);
  w->q[113]=0;w->peak=0;
  lc_touch(310,298);ui_tune_frame(false);
  assert(w->cursor==113 && qhz(w->cursor)==held && w->q[113] && w->q[w->peak]==986);
  pixel_t saved_manual=breeze_theme.marker_manual,saved_auto=breeze_theme.marker_auto;
  breeze_theme.marker_manual=RGB565(255,0,255);breeze_theme.marker_auto=RGB565(0,255,255);
  q_plot(-1);
  int positions[]={0,200,w->peak,w->peak+1,0,200};
  for(unsigned j=0;j<sizeof positions/sizeof positions[0];j++){
    q_move(positions[j]);memcpy(reference,frame,sizeof frame);q_plot(-1);
    assert(!memcmp(reference,frame,sizeof frame));
    int manual=0,automatic=0;
    for(int y=90;y<=250;y++)for(int x=35;x<=467;x++){
      manual+=frame[y][x]==breeze_theme.marker_manual;
      automatic+=frame[y][x]==breeze_theme.marker_auto;
    }
    assert(manual && automatic);
  }
  lc_lever(EVT_UP);assert(w->cursor==200);
  lc_touch(35,128);lc_lever(EVT_DOWN);assert(!w->cursor);
  breeze_theme.marker_manual=saved_manual;breeze_theme.marker_auto=saved_auto;
  q_move(w->peak);q_plot(-1);assert(save_ppm("build/plot-q-peak.ppm"));
  lc_touch(165,298);assert(w->q_pending && w->q_full);
  ui_tune_frame(false);assert(w->ready && w->q[w->peak] && !w->q[200]);
  assert(save_ppm("build/plot-q-full.ppm"));
  lc_touch(467,160);assert(w->cursor<200 && w->q[w->cursor] && qhz(200)==100000000u);
  unsigned end=w->cursor;
  lc_lever(EVT_UP);assert(w->cursor==end);
  held=qhz(end);
  lc_touch(310,298);ui_tune_frame(false);
  assert(w->cursor==end && qhz(end)==held);
  w->cursor=200; // simulate a previous trace extending past the new cutoff
  lc_touch(310,298);ui_tune_frame(false);assert(w->cursor==end);
  assert(save_ppm("build/q-last.ppm"));
  lc_touch(35,160);assert(!w->cursor && qhz(0)==50000u);
  memset(w->q,0,sizeof w->q);
  w->q[60]=w->q[90]=w->q[94]=300;w->peak=60;
  lc_touch(35,160);assert(w->cursor==60);
  lc_lever(EVT_DOWN);assert(w->cursor==60);
  lc_lever(EVT_UP);assert(w->cursor==90);
  lc_lever(EVT_DOWN);assert(w->cursor==60);
  assert(q_valid(93,0)==94 && q_valid(91,0)==90);
  lc_touch(310,298);assert(w->q_pending && w->q_full);
  ui_tune_frame(false);assert(w->q_full);
  lc_touch(165,298);ui_tune_frame(false);assert(!w->q_full && w->q[w->peak]==986);
  q_move(75);held=qhz(w->cursor);
  lc_touch(310,298);assert(w->q_pending && w->q_rescan && w->q_target==held);
  // Model an Auto window change before the new sweep.
  w->srf=24000000;ui_tune_frame(false);
  assert(w->ready && w->cursor!=75);
  for(unsigned j=0;j<=200;j++)if(w->q[j])
    assert(abs((int)qhz(w->cursor)-(int)held)<=abs((int)qhz(j)-(int)held));
  w->ready=false;lc_touch(310,298);assert(w->q_rescan && w->q_target==held);
  ui_tune_frame(false);unsigned count=host_screen_captures;
  lc_touch(400,295);assert(host_screen_captures==count+1);
  lc_lever(EVT_BUTTON_SINGLE_CLICK);assert(!w->plot && !w->ready);
  puts("Q: M1/M2, theme, partial redraw, overlap, touch, hold acceleration, press Back: PASS");
  w->focus=2;w->mask=1;w->cal=true;lc_update();
  lc_lever(EVT_UP);assert(!w->focus);lc_lever(EVT_DOWN);assert(w->focus==2);
  for(unsigned j=0;j<90;j++){lc_lever(EVT_UP);assert(w->focus==j%3);}
  w->ready=true;w->hz=1650000;w->mask=3;w->srf=21234000;w->nominal=-1;w->filtered=47123;lc_update();
  assert(save_ppm("build/lc-0060d.ppm"));
  memcpy(reference,frame,sizeof frame);
  lc_touch(300,298);assert(w->choice && w->focus==2 && !w->zero);
  assert(save_ppm("build/lc-reset.ppm"));
  lc_touch(20,290);assert(lc_active && !w->choice && !memcmp(reference,frame,sizeof frame));
  lc_lever(EVT_BUTTON_SINGLE_CLICK);lc_lever(EVT_UP);assert(w->focus==4);
  lc_lever(EVT_BUTTON_SINGLE_CLICK);assert(!w->mask && !w->choice && w->focus==2);
  w->mask=3;lc_touch(300,298);lc_touch(300,298);assert(w->zero && !w->ready && !w->choice);
  static const struct {int value;const char *label;} cases[]={
    {-9999,"9999.0"},{-100,"100.0"},{99,"99.00"},{-10000,"10.000"},{-47123,"47.123"},{-50000,"50.000"},{-50001,"50.00"},
    {-68120,"68.12"},{-100000,"100.00"},{-100001,"100.0"},{-150100,"150.1"},
    {999,"999.0"},{1000,"1.00"},{47120,"47.12"},{50000,"50.00"},{50001,"50.0"},
    {68100,"68.1"},{100000,"100.0"},{100001,"100"},{150000,"150"}};
  for(unsigned k=0;k<sizeof cases/sizeof cases[0];k++){
    w->nominal=cases[k].value;w->filtered=fabsf(w->nominal);lc_format(buf,sizeof buf,&unit);
    assert(!strcmp(buf,cases[k].label));
  }
  w->ready=false;w->residual=true;w->nominal=-1;w->filtered=-.08f;
  w->srf=0;w->hz=10000000;w->mask=3;w->zero=false;w->errors=0;
  strcpy(w->notice,"OPEN residual");lc_background();
  lc_format(buf,sizeof buf,&unit);assert(!strcmp(buf,"-0.08") && !q_available());
  assert(save_ppm("build/lc-open.ppm"));
  w->nominal=1;w->filtered=.35f;strcpy(w->notice,"SHORT residual");lc_update();
  assert(save_ppm("build/lc-short.ppm"));
  w->ready=true;w->residual=false;w->notice[0]=0;w->filtered=10;w->srf=612345678;lc_update();
  lc_format(buf,sizeof buf,&unit);assert(!strcmp(buf,"10.00"));
  assert(save_ppm("build/lc-srf.ppm"));
  lc_touch(20,290);assert(!lc_active);
  puts("LC display: formatting, partial redraw, OPEN/SHORT, Plot Z and joystick: PASS");
}
static void test_launcher_icons(void){
  for(unsigned i=0;i<9;i++) {
    assert(!strstr(launcher_titles[i],S_RARROW));
    static const unsigned original[]={0xf3267fd9u,0x9bdf3c9au,0xb438b1c5u,0xed6af27du,0xd912bbb8u,0x8a4a9cb9u,0x248dac36u,0x43115fd5u,0x56dd1bu};
    unsigned end=i==8?sizeof breeze_icon_runs:breeze_icon_offsets[i+1];
    check_art(breeze_icon_runs+breeze_icon_offsets[i],breeze_icon_runs+end,
              breeze_icon_pairs,5,i<6?56*40:28*28,original[i]);
  }
  host_launcher=true;ui_mode=UI_MENU;selection=1;mode_active=H4_MODE_NONE;
  simulated_mv=3980;menu_invalidate_display();grid_fill(0,0,480,320,GRID_BG);
  breeze_header_begin("Measurements",36);grid_draw(~0u);
  for(int i=0;i<3;i++)assert(frame[270][9+157*i]==GRID_TILE);
  assert(save_ppm("build/measurements.ppm"));
  bulk_calls=pixels_written=0;grid_draw(~0u);assert(!bulk_calls && !pixels_written);
  mode_active=H4_MODE_RESPONSE;grid_draw(~0u);assert(!bulk_calls);
  selection=5;grid_draw(~0u);assert(bulk_calls);
  selection=1;grid_draw(~0u);
  puts("Launcher: six 56x40 and three 28x28 icons, split DMA, cached redraw and focus only: PASS");
}
#include "breeze_cal_progress.inc"
static void test_cal_progress(void) {
  sub_rect_t r={7,41,231,64};
  assert(!ui_cal_progress(0,0));
  for(unsigned passes=1;passes<=4;passes++) {
    cal_bar_start(r,"SHORT",passes);
    assert(ui_cal_progress(0,0)&&frame[44][10]==breeze_theme.cal_next_bg);
    for(unsigned b=0;b<passes;b++) {
      for(unsigned j=1;j<=401;j++) {
        unsigned old=cal_bar.filled;
        assert(ui_cal_progress(j,401)&&cal_bar.filled>=old&&cal_bar.filled<=cal_bar.w);
      }
      assert(cal_bar.pass==b+1&&cal_bar.filled>=(b+1)*cal_bar.w/passes);
    }
    assert(cal_bar.filled==cal_bar.w&&frame[44][235]==GRID_BAND_SELECTED_BG);
    cal_bar_error();assert(frame[44][10]==BREEZE_STATUS_RED);
    cal_bar.total=0;
  }
  puts("Calibration progress: 1-4 sweeps, repeat and error: PASS");
}
static int selftest(void){
  test_graph_primitives();
  test_theme_marker_ink();
  test_shared_workspace();
  test_header();test_cal_progress();
  test_digit_pairs();
  test_swr_digits();
  bool ok=true;assert(markers[0].index==200 && at.zoom==1);uint32_t base0=at.base_start,base1=at.base_stop;
  for(int z=0;z<3;++z){
    for(int i=0;i<401;i+=20){bulk_calls=pixels_written=0;tune_move(i);tick();ok=compare_full()&&ok;}
    tune_move(200);tick();click(300,302);assert(at.zoom==(z==2?1:2<<z));ok=compare_full()&&ok;
  }
  assert(sweep_start==base0&&sweep_stop==base1);click(300,302);click(185,302);assert(ui_mode==UI_MENU&&sweep_start==base0&&sweep_stop==base1);select_band(band_count>6?6:0);tick();assert(at.zoom==1&&markers[0].index==200);ok=compare_full()&&ok;
  unsigned band_writes=host_flash_requests;
  uint32_t band_lo=sweep_start,band_hi=sweep_stop;
  click(185,302);assert(menu_stack[menu_current_level]==menu_band_range);
  click(240,80);assert(menu_stack[menu_current_level]==band_picker);
  menu_back_cb(0);menu_draw(-1);assert(menu_stack[menu_current_level]==menu_band_range);
  click(350,155);assert(!band_visibility.draft);
  click(90,280);assert(ui_mode==UI_TUNE && band_visibility.applied);
  assert(host_flash_requests==band_writes && sweep_start==band_lo && sweep_stop==band_hi);
  tick();
  /* Exercise real band draft/apply callbacks, and host numeric input. */
  click(185,302);assert(menu_stack[menu_current_level]==menu_band_range);
  assert(band_visibility.applied && band_visibility.draft);
  assert(frame[140][250]==GRID_TILE);
  click(350,155);assert(!band_visibility.draft && band_visibility.applied);
  assert(frame[140][250]==GRID_TILE);
  click(220,280);assert(!band_visibility.draft && band_visibility.applied); // Cancel
  assert(ui_mode==UI_TUNE);tick();
  tune_menu(false);
  menu_band_open_cb(0,NULL);menu_draw(-1);click(90,280);
  assert(ui_mode==UI_MENU && menu_stack[menu_current_level]==menu_swr);
  puts("Antenna SWR Band: plot Back/Cancel, nested Back and setup Back: PASS");
  menu_band_open_cb(0,NULL);menu_draw(-1);assert(band_visibility.draft);
  click(240,80);assert(menu_stack[menu_current_level]==band_picker);
  menu_band_page_cb(3);
  // Inspect the actual RGB565 tile fill before/after a touch and after Clean.
  int count=menu_count(band_picker);
  sub_rect_t tile=sub_rect(0,count);
  // Every standard band name must retain its spelling and fit the 22 font
  // even in the three-column layout. Exercise both smaller-font fallbacks.
  for(unsigned i=0;i<band_count;++i){
    button_t b={.icon=BUTTON_ICON_NONE};
    menu_band_item_acb(i,&b);
    assert(!strcmp(b.label,band_table[i].name));
    assert(band_tile_font(b.label,136,tile.h-4)==&aa_font_22);
  }
  const char *long_name="WWWWWWWWWWWWWWW";
  assert(band_tile_font(long_name,aa_width(&aa_font_17,long_name),tile.h-4)==&aa_font_17);
  assert(band_tile_font(long_name,aa_width(&aa_font_13,long_name),tile.h-4)==&aa_font_13);
  assert(band_tile_font("AM",136,aa_font_17.height)==&aa_font_17);
  puts("Select bands: original names / AA22 / font fallback: PASS");
  int x=tile.x+12,y=tile.y+12;
  menu_draw(-1);assert(frame[y][x]==GRID_BAND_UNSELECTED_BG);
  click(tile.x+tile.w/2,tile.y+tile.h/2);
  assert(band_tile_state(&band_picker[0])==2 && frame[y][x]==GRID_BAND_SELECTED_BG);
  click(tile.x+tile.w/2,tile.y+tile.h/2);
  assert(band_tile_state(&band_picker[0])==1 && frame[y][x]==GRID_BAND_UNSELECTED_BG);
  click(tile.x+tile.w/2,tile.y+tile.h/2);
  menu_band_page_cb(3);menu_draw(-1);
  assert(!band_mask && frame[y][x]==GRID_BAND_UNSELECTED_BG);
  pixel_t old_selected=breeze_theme.band_selected_bg,old_unselected=breeze_theme.band_unselected_bg;
  breeze_theme.band_selected_bg=RGB565(10,130,70);
  breeze_theme.band_unselected_bg=RGB565(70,80,90);
  menu_invalidate_display();menu_draw(-1);
  assert(frame[y][x]==RGB565(70,80,90));
  click(tile.x+tile.w/2,tile.y+tile.h/2);
  assert(frame[y][x]==RGB565(10,130,70));
  menu_band_page_cb(3);
  breeze_theme.band_selected_bg=old_selected;breeze_theme.band_unselected_bg=old_unselected;
  menu_invalidate_display();menu_draw(-1);
  assert(frame[y][x]==old_unselected);
  puts("Live palette roles / band colors / header: PASS");
  puts("Select bands: RGB565 fills / touch toggle / Clean: PASS");
  menu_band_item_acb(0,NULL);if(band_count>1)menu_band_item_acb(1,NULL);
  menu_move_back(false);assert(menu_stack[menu_current_level]==menu_band_range);
  menu_keyboard_acb(KM_BAND_EXPANSION,NULL);strcpy(kp_buf,"10");edit_key(11);assert(band_expansion==10);
  click(350,155);assert(!band_visibility.draft && band_visibility.applied);
  h4_range_t expected=band_draft;unsigned saves_before=host_flash_requests;
  band_input_error=true;click(400,280);assert(host_flash_requests==saves_before&&ui_mode==UI_MENU);
  band_input_error=false;click(400,280);
  assert(host_flash_requests==saves_before+1&&host_flash_start==expected.start&&host_flash_stop==expected.stop);
  assert(ui_mode==UI_TUNE && !mb.active && !band_visibility.applied);
  assert(sweep_start==expected.start && sweep_stop==expected.stop);
  tune_menu(true);assert(!band_visibility.draft);
  click(350,155);click(400,280);assert(ui_mode==UI_TUNE && band_visibility.applied);
  unsigned before=host_s2p_exports;
  // Verify both scale policies, using the same displayed SWR data.
  unsigned saved_scale=tune_scale,saved_limit=tune_limit;
  tune_limit=3;
  char tune_header[GRAPH_S2P_HEADER_SIZE];
  for(unsigned scale=0;scale<sizeof tune_scales;++scale){
    tune_scale=scale;
    unsigned n=graph_s2p_header(tune_header);
    assert(n && n==strlen(tune_header));
    check_compact_header(tune_header);
    assert(strstr(tune_header,"! S=1.5\r\n"));
  }
  tune_scale=saved_scale;tune_limit=saved_limit;
  tune_touch(415,302);assert(graph_save==SAVE_BMP);
  tune_lever(EVT_UP);tune_lever(EVT_BUTTON_SINGLE_CLICK);
  assert(!graph_save && ui_mode==UI_TUNE && host_s2p_exports==before);
  tune_touch(415,302);tune_touch(390,302);
  ui_tune_frame(false);assert(graph_save==SAVE_WAIT && host_s2p_exports==before);
  tick();assert(!graph_save && host_s2p_exports==before+1);
  check_compact_header(host_last_s2p);
  puts("Show bands: themed toggle / Cancel / Apply / reopen: PASS");
  tune_menu(false);assert(ui_mode==UI_MENU && sweep_start==expected.start && sweep_stop==expected.stop);
  select_band(band_count>6?6:0);tick();ok=compare_full()&&ok;
  for(int m=RF_ANTENNA;m<RF_FILE;++m){rf_model=m;at.fresh=true;tick();ok=compare_full()&&ok;}
  ok=test_band_overlays()&&ok;
  test_multi();
  host_open_mode(H4_MODE_RESPONSE);
  rf_model=RF_FILTER;
  set_sweep_range(10000000,30000000);
  for(unsigned g=0;g<BR_GRAPH_COUNT;++g){
    assert(response_graph()==g);
    response_plot_cb(0);assert(ui_mode==UI_RESPONSE && plot_cache_response_owned());
    breeze_response_workspace_t *w=&breeze_plot_memory.response;
    assert(!w->ready);ui_tune_frame(true);assert(!w->ready); // reject previous sweep
    simulate_measurements();ui_tune_frame(true);
    assert(w->ready && w->marker==sweep_points/2 && w->live.graph==g);
    check_response_s2p();
    if(g==BR_GRAPH_S21_PHASE){
      h4_mode_range *r=h4_mode_range_for(H4_MODE_RESPONSE);
      unsigned left=r->swr_scale,right=r->swr_limit;
      for(unsigned a=0;a<BR_SCALE_COUNT;++a)for(unsigned b=0;b<BR_SCALE_COUNT;++b){
        r->swr_scale=a;r->swr_limit=b;
        check_response_s2p();
      }
      r->swr_scale=left;r->swr_limit=right;
    }
    if(g==BR_GRAPH_S21_ONLY){
      assert(!trace[1].enabled && response_curves()==1 && !w->axis[1].valid);
      assert(save_ppm("build/s21-only.ppm"));
      response_touch(300,298);assert(graph_save==SAVE_BMP);
      response_touch(70,298);assert(!graph_save && ui_mode==UI_RESPONSE);
      response_touch(300,298);response_touch(400,298);
      assert(graph_save==SAVE_WAIT);
      ui_tune_frame(true);assert(!graph_save && host_s2p_exports==before+2);
    }
    // The full 20m band projects into the current span. Find a background
    // pixel in that stripe, away from grid/markers/labels.
    int bx=h4_band_plot_x(w->live.range,14200000,FR_X,FR_W);
    unsigned shaded=0;for(int y=FR_Y+20;y<FR_Y+130;++y)shaded+=frame[y][bx]==breeze_theme.band_fill;
    assert(shaded>50);
    band_visibility.applied=false;response_graph_draw();
    for(int y=FR_Y+20;y<FR_Y+130;++y)assert(frame[y][bx]!=breeze_theme.band_fill);
    band_visibility.applied=true;response_graph_draw();
    assert(frame[FR_Y][FR_X]==breeze_theme.graph_grid || frame[FR_Y][FR_X]==breeze_theme.trace_1 || frame[FR_Y][FR_X]==breeze_theme.trace_2);
    click(400,244);assert(!w->detail_menu && w->marker>sweep_points/2);
    click(FR_X+100,FR_Y+100);assert(w->marker<sweep_points/2);
    click(180,298);assert(w->zoom==2 && w->ready && sweep_stop-sweep_start==10000000);
    click(180,298);assert(w->zoom==4 && w->ready && sweep_stop-sweep_start==5000000);
    assert(w->live.range.start<14200000 && w->live.range.stop>14200000);
    bx=h4_band_plot_x(w->live.range,14200000,FR_X,FR_W);
    shaded=0;for(int y=FR_Y+20;y<FR_Y+130;++y)shaded+=frame[y][bx]==breeze_theme.band_fill;
    assert(shaded>50);
    click(180,298);assert(w->zoom==1 && w->ready && sweep_start==10000000 && sweep_stop==30000000);
    click(180,298);assert(w->zoom==2);
    unsigned writes=host_flash_requests, old_marker=w->marker;
    uint32_t zoom_start=sweep_start,zoom_stop=sweep_stop;
    if(g==0) {
      click(10,110);assert(w->scale_menu==1 && w->scale_draft==BR_SCALE_DEFAULT);
      click(358,140);assert(w->scale_draft==BR_SCALE_AUTO_BOTH);
      click(122,270);assert(!w->scale_menu && response_policy(0)==BR_SCALE_DEFAULT && host_flash_requests==writes);
      click(10,110);click(358,140);click(358,270);
      assert(!w->scale_menu && response_policy(0)==BR_SCALE_AUTO_BOTH && host_flash_requests==++writes);
      click(470,110);assert(w->scale_menu==2 && w->scale_draft==BR_SCALE_DEFAULT);
      click(122,140);click(358,270);
      assert(response_policy(1)==BR_SCALE_AUTO_MIN && host_flash_requests==++writes);
    } else assert(response_policy(0)==BR_SCALE_AUTO_BOTH && response_policy(1)==BR_SCALE_AUTO_MIN);
    click(g==BR_GRAPH_S21_ONLY?10:470,110);assert(w->scale_menu==(g==BR_GRAPH_S21_ONLY?1:2));click(358,270);
    assert(!w->scale_menu && host_flash_requests==writes);
    assert(host_flash_start==10000000 && host_flash_stop==30000000);
    assert(sweep_start==zoom_start && sweep_stop==zoom_stop && w->marker==old_marker && w->ready);
    if(g==0){
      click(10,110);click(122,209);strcpy(kp_buf,"-70.5");edit_key(11);click(358,278);
      click(470,110);click(358,209);strcpy(kp_buf,"8.5");edit_key(11);click(358,278);
      assert(w->manual_scale==3 && host_flash_requests==writes+2);
      click(180,298);tick();assert(w->zoom==4 && w->axis[0].lo==-70.5f && w->axis[1].hi==8.5f);
      click(10,110);click(358,140);click(358,278);
      assert(w->manual_scale==2 && w->axis[1].hi==8.5f && host_flash_requests==writes+3);
      assert(!h4_manual[1][1].hi && h4_manual[0][1].hi==8.5f);
      response_back();response_open();tick();assert(w->manual_scale==2 && w->axis[1].hi==8.5f);
      response_scale_open(1);response_scale_action(BR_SCALE_AUTO_MIN);response_scale_action(SCALE_APPLY);
      assert(!h4_manual[0][1].hi && !w->manual_scale);
    }
    click(60,298);assert(ui_mode==UI_MENU && plot_cache_breeze_owned());
    assert(sweep_start==10000000 && sweep_stop==30000000);
    click(100,135);
  }
  puts("Response band overlays: ON / OFF / Zoom / all four graphs: PASS");
  button_t analysis_label={0};
  static const char *const analyses[]={"OFF","BPF","LPF","HPF","BSF"};
  for(unsigned a=0;a<BR_ANALYSIS_COUNT;++a){
    response_analysis_acb(0,&analysis_label);assert(strstr(analysis_label.label,analyses[a]));
    response_analysis_acb(0,NULL);
  }
  assert(h4_mode_view_for(H4_MODE_RESPONSE)->measure==BR_ANALYSIS_OFF);
  // Feed deterministic complex S21 measurements through the real UI
  // dispatch, then compare the left overlay and marker pixels with OFF.
  int previous_points=sweep_points;
  sweep_points=5;set_sweep_range(10000000,30000000);
  pixel_t old_auto=breeze_theme.marker_auto;
  breeze_theme.marker_auto=RGB565(255,0,255);
  h4_mode_view_for(H4_MODE_RESPONSE)->measure=BR_ANALYSIS_BPF;
  response_plot_cb(0);ui_tune_frame(true);
  const float test_db[]={-12,-4,-1,-5,-12};
  for(int i=0;i<sweep_points;++i){
    measured[1][i][0]=powf(10.0f,test_db[i]/20.0f);measured[1][i][1]=0;
    measured[0][i][0]=0.1f;measured[0][i][1]=0;
  }
  ui_tune_frame(true);
  breeze_response_workspace_t *rw=&breeze_plot_memory.response;
  assert(rw->filter.valid==3 && abs((int)rw->filter.low_hz-15000000)<=2 && abs((int)rw->filter.high_hz-23750000)<=2);
  assert(rw->marker==2);
  unsigned auto_pixels=0;
  for(int y=FR_Y;y<FR_Y+FR_H;++y)for(int x=FR_X;x<FR_X+FR_W;++x)
    if(frame[y][x]==breeze_theme.marker_auto)++auto_pixels;
  assert(auto_pixels>0);
  memcpy(reference,frame,sizeof(frame));
  h4_mode_view_for(H4_MODE_RESPONSE)->measure=BR_ANALYSIS_OFF;
  ui_tune_frame(true);assert(!rw->filter.valid && rw->marker==2);
  unsigned diff_left=0;
  for(int y=FR_Y+FR_H-53;y<FR_Y+FR_H-2;++y)for(int x=FR_X+2;x<FR_X+170;++x)
    if(frame[y][x]!=reference[y][x])++diff_left;
  assert(diff_left>0);
  for(int y=FR_Y;y<FR_Y+FR_H;++y)for(int x=FR_X;x<FR_X+FR_W;++x)
    assert(frame[y][x]!=breeze_theme.marker_auto);
  response_back();sweep_points=previous_points;breeze_theme.marker_auto=old_auto;
  puts("Frequency Response filter UI: live S21 / interpolated markers / overlay / OFF / independent M1: PASS");
  test_file_view();
  test_response_memory();
  puts("Frequency Response: 3 graphs / center M1 / touch / zoom / owner / scale menu / shared policies / Apply and Back: PASS");
  test_antenna_setup();
  test_cable_screen();
  test_loss_screen();
  test_adaptive_sd_ui();
  test_profile_points_setup();
  test_settings_layout();
  test_cable_calibration_menu();
  printf("UI redraw / Band Manager / RF models: %s\n",ok?"PASS":"FAIL");
  test_tdr_sinc();
  test_tdr_ui();
  test_lc_screen();
  test_launcher_icons();
  test_about();
  return ok?0:1;
}
#ifndef HEADLESS
static void title(SDL_Window *w){char t[160];snprintf(t,sizeof(t),"Breeze simulator | %s | offset %+0.1f%% | R %.0f ohm",rf_name(rf_model),detune*100,resistance);SDL_SetWindowTitle(w,t);}
static int interactive(void){
  if(SDL_Init(SDL_INIT_VIDEO)){fprintf(stderr,"SDL: %s\n",SDL_GetError());return 1;}
  SDL_Window *w=SDL_CreateWindow("Breeze simulator",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,960,640,SDL_WINDOW_RESIZABLE);
  SDL_Renderer *r=w?SDL_CreateRenderer(w,-1,SDL_RENDERER_SOFTWARE):NULL;
  SDL_Texture *t=r?SDL_CreateTexture(r,SDL_PIXELFORMAT_RGB565,SDL_TEXTUREACCESS_STREAMING,LCD_WIDTH,LCD_HEIGHT):NULL;
  if(!t){fprintf(stderr,"SDL: %s\n",SDL_GetError());if(r)SDL_DestroyRenderer(r);if(w)SDL_DestroyWindow(w);SDL_Quit();return 1;}
  SDL_RenderSetLogicalSize(r,LCD_WIDTH,LCD_HEIGHT);title(w);bool run=true;static uint16_t native[LCD_HEIGHT][LCD_WIDTH];
  uint32_t next_band_tick=0;
  while(run){SDL_Event e;while(SDL_PollEvent(&e)){
    if(e.type==SDL_QUIT)run=false;
    else if(e.type==SDL_MOUSEBUTTONDOWN&&e.button.button==SDL_BUTTON_LEFT&&!host_trace)click(e.button.x,e.button.y);
    else if(e.type==SDL_DROPFILE){if(rf_load(&rf_file,e.drop.file)){rf_model=RF_FILE;if(!file_range())rf_model=RF_ANTENNA;host_trace=false;at.fresh=true;}SDL_free(e.drop.file);title(w);}
    else if(e.type==SDL_KEYDOWN){SDL_Keycode key=e.key.keysym.sym;
      if(editing>=0){if(key>=SDLK_0 && key<=SDLK_9)edit_key(key-SDLK_0);else if(key==SDLK_RETURN)edit_key(11);else if(key==SDLK_ESCAPE)edit_key(10);else if(key==SDLK_BACKSPACE)edit_key(-1);else if(key==SDLK_PERIOD)edit_key(12);else if(key==SDLK_MINUS)edit_key(13);continue;}
      if(host_trace && key!=SDLK_t && key!=SDLK_ESCAPE && key!=SDLK_F12)continue;
      switch(key){
      case SDLK_LEFT:case SDLK_DOWN:if(ui_mode==UI_TUNE)tune_lever(EVT_DOWN);else if(ui_mode==UI_MULTI)multi_lever(EVT_UP);else if(ui_mode==UI_RESPONSE)response_lever(EVT_DOWN);else if(ui_mode==UI_TDR)tdr_lever(EVT_DOWN);break;
      case SDLK_RIGHT:case SDLK_UP:if(ui_mode==UI_TUNE)tune_lever(EVT_UP);else if(ui_mode==UI_MULTI)multi_lever(EVT_DOWN);else if(ui_mode==UI_RESPONSE)response_lever(EVT_UP);else if(ui_mode==UI_TDR)tdr_lever(EVT_UP);break;
      case SDLK_RETURN:case SDLK_KP_ENTER:if(ui_mode==UI_TUNE && graph_save)tune_lever(EVT_BUTTON_SINGLE_CLICK);else if(ui_mode==UI_MULTI)multi_lever(EVT_BUTTON_SINGLE_CLICK);else if(ui_mode==UI_RESPONSE)response_lever(EVT_BUTTON_SINGLE_CLICK);else if(ui_mode==UI_TDR)tdr_lever(EVT_BUTTON_SINGLE_CLICK);break;
      case SDLK_z:if(ui_mode==UI_TUNE)tune_zoom();else if(ui_mode==UI_RESPONSE)response_analysis_or_zoom();else if(ui_mode==UI_TDR && !breeze_plot_memory.tdr.memory_menu)tdr_action(1);break;
      case SDLK_b:if(ui_mode==UI_TUNE)tune_menu(true);break;
      case SDLK_ESCAPE:if(host_trace){host_trace=false;at.fresh=true;break;}if(ui_mode==UI_TUNE)tune_menu(false);else if(ui_mode==UI_MULTI)multi_back();else if(ui_mode==UI_RESPONSE){if(breeze_plot_memory.response.detail_menu)response_detail_back();else if(breeze_plot_memory.response.memory_menu)response_memory_action(3);else if(breeze_plot_memory.response.scale_menu)response_scale_action(SCALE_BACK);else response_back();}else if(host_cal){host_cal=false;menu_draw(-1);}else if(menu_current_level){menu_move_back(false);menu_draw(-1);}else if(host_launcher){host_open_mode(H4_MODE_SWR);menu_draw(-1);}else {host_show_launcher();menu_draw(-1);}break;
      case SDLK_t:if(ui_mode==UI_TUNE){host_trace=!host_trace;if(!host_trace)at.fresh=true;}break;
      case SDLK_f:if(rf_file.count){rf_model=RF_FILE;if(!file_range())rf_model=RF_ANTENNA;host_trace=false;}break;
      case SDLK_m:rf_model=(rf_model+1)%RF_FILE;if(ui_mode==UI_TUNE)at.fresh=true;break;
      case SDLK_s:change_setting(false);break;case SDLK_l:change_setting(true);break;
      case SDLK_LEFTBRACKET:detune=fmax(-0.2,detune-0.002);break;
      case SDLK_RIGHTBRACKET:detune=fmin(0.2,detune+0.002);break;
      case SDLK_MINUS:resistance=fmax(10,resistance-5);break;
      case SDLK_EQUALS:resistance=fmin(200,resistance+5);break;
      case SDLK_F12:h4_capture_screen();break;
      case SDLK_F5:if(ui_mode==UI_TUNE&&!host_trace)printf("Redraw: %s\n",compare_full()?"PASS":"FAIL");else if(ui_mode==UI_MULTI)printf("Redraw: %s\n",compare_multi_full()?"PASS":"FAIL");break;
      default:break;}title(w);}
  }if(host_trace)trace_preview();else if(ui_mode!=UI_MULTI || (int32_t)(SDL_GetTicks()-next_band_tick)>=0){tick();next_band_tick=SDL_GetTicks()+400;}for(int y=0;y<LCD_HEIGHT;++y)for(int x=0;x<LCD_WIDTH;++x){unsigned v=frame[y][x];native[y][x]=(uint16_t)((v<<8)|(v>>8));}
  SDL_UpdateTexture(t,NULL,native,LCD_WIDTH*2);SDL_RenderClear(r);SDL_RenderCopy(r,t,NULL,NULL);SDL_RenderPresent(r);SDL_Delay(33);}
  SDL_DestroyTexture(t);SDL_DestroyRenderer(r);SDL_DestroyWindow(w);SDL_Quit();return 0;
}
#endif
int main(int argc,char **argv){
  bool test=false,details=false,controls=false,tdr_preview=false;const char *shot=NULL;int antenna_plot=-1,tdr_zoom=1;
  for(int i=1;i<argc;++i){
    if(!strcmp(argv[i],"--selftest"))test=true;
    else if(!strcmp(argv[i],"--no-sd"))sim_no_sd=true;
    else if(!strcmp(argv[i],"--antenna-details"))details=true;
    else if(!strcmp(argv[i],"--tdr-preview"))tdr_preview=true;
    else if(!strcmp(argv[i],"--tdr-zoom") && i+1<argc){
      tdr_zoom=atoi(argv[++i]);if(tdr_zoom!=1 && tdr_zoom!=2 && tdr_zoom!=4)return 2;
    }
    else if(!strcmp(argv[i],"--s11-controls"))controls=true;
    else if(!strcmp(argv[i],"--s11-view") && i+1<argc){
      if(strcmp(argv[++i],"smith")){fprintf(stderr,"Only Smith is available in this view\n");return 2;}
      antenna_plot=3;
    }
    else if(!strcmp(argv[i],"--antenna-analysis") && i+1<argc){
      const char *g=argv[++i];antenna_plot=!strcmp(g,"rx")?0:!strcmp(g,"swr-x")?1:!strcmp(g,"z-phase")?2:!strcmp(g,"smith")?3:-1;
      if(antenna_plot<0){fprintf(stderr,"Use rx, swr-x, z-phase or smith\n");return 2;}
    }
    else if(!strcmp(argv[i],"--screenshot") && i+1<argc)shot=argv[++i];
    else if(!strcmp(argv[i],"--bands") && i+1<argc)bands_path=argv[++i];
    else if(!strcmp(argv[i],"--touchstone") && i+1<argc){if(!rf_load(&rf_file,argv[++i]))return 2;rf_model=RF_FILE;}
    else {fprintf(stderr,"Unknown or incomplete option: %s\n",argv[i]);return 2;}
  }
  if(!init())return 2;
  if(test)return selftest();
  if(tdr_preview){mode_active=H4_MODE_TDR;velocity_factor=69;h4_mode_range *p=h4_mode_range_for(H4_MODE_TDR);p->cable_len=20;p->expansion=5;p->swr_scale=BR_TDR_NORMAL;tdr_open(0);tick();while(breeze_plot_memory.tdr.zoom<tdr_zoom)tdr_action(1);}
  if(antenna_plot>=0){host_open_mode(H4_MODE_ANTENNA_ANALYSIS);antenna_set_graph(antenna_plot);response_plot_cb(0);tick();if(controls && antenna_plot==3)response_touch(6,250);}
  if(details){if(antenna_plot<0)return 2;response_detail_open();tick();}
  if(shot)return save_ppm(shot)?0:1;
#ifdef HEADLESS
  fprintf(stderr,"Use --selftest or --screenshot FILE.ppm\n");return 2;
#else
  return interactive();
#endif
}
