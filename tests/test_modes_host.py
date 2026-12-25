"""Compile the actual new UI adapter with mock native APIs; no LCD or DSP emulation."""
from pathlib import Path
import subprocess, tempfile, os, shlex
root=Path(__file__).resolve().parents[1]
s=(root/'ui.c').read_text()
h=(root/'nanovna.h').read_text()
def part(t,a,b):
 i=t.index(a); return t[i:t.index(b,i)]
head=r'''
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "modes.h"
#include "breeze_response.h"
#define H4_UI_CCM_ZERO
#define H4_UI_CCM_INIT
#define TRACES_MAX 4
#define MARKERS_MAX 8
#define FREQUENCY_MIN 600u
#define FREQUENCY_MAX 2000000000u
#define CALSTAT_APPLY (1<<8)
#define CALSTAT_INTERPOLATED (1<<9)
#define CALSTAT_ENHANCED_RESPONSE (1<<10)
#define CALSTAT_ED 1
#define CALSTAT_EX 16
#define CALSTAT_ES 32
#define CALSTAT_ER 64
#define CALSTAT_ET 128
#define SAVEAREA_MAX 1
#define __USE_BACKUP__ 1
#define NO_SAVE_SLOT 65535
#define SWEEP_POINTS_MAX 401
#define SWEEP_POINTS_MIN 21
#define POINTS_COUNT_DEFAULT 401
#define BANDWIDTH_1000 7
#include "breeze_sweep_settings.h"
#define TRACE_INVALID -1
#define TD_CENTER_SPAN 64
#define SWEEP_ENABLE 1
#define ST_CW 2
#define __USE_SMOOTH__ 1
#define __S11_CABLE_MEASURE__ 1
#define VNA_MODE(i) (config._vna_mode&(1u<<(i)))
enum {VNA_MODE_AUTO_NAME,VNA_MODE_SMOOTH,VNA_MODE_SEARCH,VNA_MODE_SHOW_GRID,VNA_MODE_DOT_GRID};
#define MARKER_INVALID -1
#define LM_MARKER 0
#define SWEEP_ONCE 2
#define ST_START 0
#define ST_STOP 1
#define REDRAW_ALL 1
#define REDRAW_PLOT 2
#define REDRAW_MARKER 4
#define REDRAW_BACKUP 8
#define DOMAIN_MODE 1
#define DOMAIN_TIME 1
#define TD_FUNC 6
#define TD_WINDOW 24
#define TD_MARKER_TRACK 128
#define TD_MARKER_DELTA 256
#define TD_FUNC_BANDPASS 0
#define TD_WINDOW_NORMAL 0
#define MS_LOG 1
#define MS_RX 3
#define MEASURE_NONE 0
#define MEASURE_FILTER 4
#define MEASURE_S11_CABLE 5
#define MEASURE_S11_RESONANCE 6
#define UI_FUNCTION_CALLBACK(n) void n(uint16_t data)
typedef uint32_t freq_t;
typedef int menuitem_t;
static const menuitem_t menu_swr[]={7},menu_response[]={8},menu_mode_actions[]={1},menu_mode_cable_actions[]={2},menu_mode_loss_actions[]={9},menu_mode_tdr_actions[]={3},menu_profi[]={4},menu_config[]={5};
const menuitem_t menu_top[]={6};
static int menu_current_level;
static const menuitem_t *menu_now=menu_top;
static void menu_set_submenu(const menuitem_t *m){menu_now=m;}
static void menu_push_submenu(const menuitem_t *m){menu_now=m;++menu_current_level;}
typedef struct {unsigned _bandwidth;uint16_t _vna_mode;float _measure_r;uint8_t _lever_mode,_brightness,_reserved[3];} config_t;
static config_t config={._bandwidth=79,._measure_r=50};
typedef struct {
 uint32_t _cal_frequency0,_cal_frequency1,_var_freq;
 uint16_t _cal_sweep_points,_cal_status;
 uint8_t _cal_power,_power,_measure;
 float _electrical_delay[2],_s21_offset,_var_delay,_portz,_cal_load_r;
 float _cal_data[5][401][2];
} properties_t;
static properties_t current_props={._portz=50,._cal_load_r=50};
static properties_t slots[SAVEAREA_MAX];static bool slot_present[SAVEAREA_MAX];
static const properties_t *get_properties(uint32_t id){return id<SAVEAREA_MAX&&slot_present[id]?&slots[id]:NULL;}
#define cal_frequency0 current_props._cal_frequency0
#define cal_frequency1 current_props._cal_frequency1
#define cal_sweep_points current_props._cal_sweep_points
#define cal_status current_props._cal_status
#define cal_power current_props._cal_power
#define cal_data current_props._cal_data
#define var_freq current_props._var_freq
#define electrical_delayS11 current_props._electrical_delay[0]
#define electrical_delayS21 current_props._electrical_delay[1]
#define s21_offset current_props._s21_offset
static uint16_t lastsaveid=NO_SAVE_SLOT;
static char cal_source_name[33];
static void ui_calibration_source_clear(void){cal_source_name[0]=0;}
static freq_t start=100000,stop=900000000;
static uint16_t sweep_points=401,props_mode;
static uint8_t velocity_factor=66,sweep_mode=SWEEP_ENABLE,smooth_factor;
float real_cable_len;
static bool profi_active,settings_session;
static unsigned rtc_writes;
static uint32_t rtc[5];
static uint32_t get_backup_data32(unsigned i){return rtc[i];}
static void set_backup_data32(unsigned i,uint32_t v){rtc[i]=v;}
static void update_backup_data(void){assert(profi_active);++rtc_writes;}
static void ui_mode_normal(void){}
static void breeze_show_launcher(void){menu_now=menu_top;menu_current_level=0;}
static void menu_invalidate_display(void){}
static void plot_cache_set_native(bool native){(void)native;}
static uint8_t file_view;
static void mode_disk_save(bool force);
static void mode_disk_write(bool force);
static void set_power(uint8_t p){current_props._power=p;}
static uint8_t get_smooth_factor(void){return smooth_factor;}
static void set_smooth_factor(uint8_t n){smooth_factor=n;}
static void set_electrical_delay(int ch,float v){current_props._electrical_delay[ch]=v;}
static void set_s21_offset(float v){s21_offset=v;}

static int8_t current_trace=0,active_marker=0,previous_marker=-1;
static struct {uint8_t enabled,type,channel,smith_format;float scale,refpos;} trace[4];
static struct {uint32_t frequency;uint16_t index;uint8_t enabled;} markers[8];
static bool band_applied,band_last_manual=true;
static struct { bool draft, applied; } band_visibility={true,true};
static h4_range_t band_last;
static unsigned band_last_expansion=30,band_count;
static uint32_t band_last_mask;
static const h4_band_t *band_table;
static bool band_matches_plot(void){return band_applied&&band_last.start==start&&band_last.stop==stop;}
static freq_t get_sweep_frequency(int t){return t==ST_START?start:stop;}
static void set_sweep_range(freq_t a,freq_t b){assert(a<b);start=a;stop=b;props_mode&=~TD_CENTER_SPAN;}
static void set_sweep_frequency(int mode,freq_t f){assert(mode==ST_CW);start=stop=f;props_mode|=TD_CENTER_SPAN;}
static void set_sweep_points(uint16_t n){assert(n>=21&&n<=401);sweep_points=n;}
static void set_bandwidth(uint16_t b){config._bandwidth=b;}
static void set_trace_type(int i,int t,int c){if(trace[i].type!=t){trace[i].scale=1;trace[i].refpos=0;}trace[i].type=t;trace[i].channel=c;}
static void set_trace_scale(int i,float v){trace[i].scale=v;}
static void set_trace_refpos(int i,float v){trace[i].refpos=v;}
static void set_trace_enable(int i,bool v){trace[i].enabled=v;current_trace=v?i:-1;}
static void set_active_trace(int i){current_trace=i;}
static void set_marker_index(int i,unsigned v){assert(v<sweep_points);markers[i].index=v;markers[i].frequency=start+(uint64_t)(stop-start)*v/(sweep_points-1);}
static void plot_set_measure_mode(uint8_t m){current_props._measure=m;}
static void select_lever_mode(int m){config._lever_mode=m;}
static void request_to_redraw(unsigned f){(void)f;}
'''
enums=part(h,'enum trace_type {','// Mask for define rectangular plot')
head+=enums+'\nstatic const struct {float scale_unit,refpos;} trace_info_list[30]={[TRC_LOGMAG]={10,7},[TRC_SWR]={0.25,0},[TRC_PHASE]={90,4},[TRC_LINEAR]={0.125,0},[TRC_SMITH]={1,0},[TRC_R]={100,0},[TRC_X]={100,4},[TRC_Z]={100,0},[TRC_ZPHASE]={90,4},[TRC_Ls]={1e-8,4},[TRC_Cs]={1e-8,4},[TRC_Q]={10,0}};\n'
# Real RTC global-only update; native update is mocked to verify its call order.
native=(root/'main.c').read_text()
head+=part(s,'static H4_UI_CCM_ZERO uint16_t breeze_cal_saved_points;', 'bool ui_native_calibration_mode(void)')
head+=part(s,'static bool breeze_cal_complete(void) {','static unsigned breeze_cal_state(void)')
head+=part(native,'// backup_0 bitfield','void update_backup_data(void)')
head+=part(native,'void update_backup_global_data(uint16_t measurement_mask)', '\n#endif')
# Exclude menu definitions (the test provides stand-ins), but compile the actual callbacks.
adapter=part(s,'static H4_UI_CCM_INIT h4_mode_id mode_active','// UI-only limits')
adapter=adapter.replace('static const menuitem_t menu_swr[], menu_response[], menu_mode_actions[], menu_mode_cable_actions[], menu_mode_loss_actions[], menu_mode_tdr_actions[], menu_profi[];','')
# Fake two Flash pages; run the production adapter and codec.
head+=r'''
#include "mode_store.h"
#define SWEEP_POINTS_MIN 21
#define SWEEP_POINTS_MAX 401
#define MAX_TRACE_TYPE 30
#define MS_END 13
#define MEASURE_END 8
#define FLASH_PAGESIZE 2048u
#define BREEZE_PROFILE_FLASH_SIZE 4096u
static union {h4_store_record record; uint8_t bytes[FLASH_PAGESIZE];} pages[2];
#define BREEZE_PROFILE_FLASH_ADDR ((uintptr_t)&pages[0])
static unsigned write_count;
static bool fail_write;
static unsigned save_errors;
static unsigned sd_errors;
static void ui_message_box(const char *header,const char *text,uint32_t delay){
 assert(text&&delay);if(!strcmp(header,"SD profile error"))++sd_errors;else{assert(!strcmp(header,"Profile save failed"));++save_errors;}
}
// Fake FatFs objects share the end of the actual-sized SPI workspace.
typedef unsigned UINT;
typedef enum {FR_OK,FR_NO_FILE,FR_NOT_READY,FR_DISK_ERR,FR_DENIED,FR_NO_PATH} FRESULT;
enum {FA_OPEN_EXISTING=0,FA_READ=1,FA_WRITE=2,FA_CREATE_ALWAYS=8};
typedef struct {uint8_t bytes[600];} FATFS;
typedef struct {uint8_t bytes[600];} FIL;
static uint32_t spi_buffer[1024];
#define fs_volume ((FATFS*)((uint8_t*)spi_buffer+sizeof(spi_buffer)-sizeof(FATFS)))
#define fs_file ((FIL*)((uint8_t*)fs_volume-sizeof(FIL)))
static union {h4_store_record record;uint8_t bytes[2048];} sd_file;
static bool sd_present,sd_exists,sd_mounted,sd_open,sd_read_error,sd_write_error,sd_close_error,sd_mount_error,sd_usb;
static unsigned sd_length,sd_writes,sd_deletes;
static bool breeze_usb_storage_active(void){return sd_usb;}
static FRESULT f_mount(FATFS *fs,const char *path,int opt){
 (void)path;(void)opt;assert(!sd_open);sd_mounted=fs&&sd_present&&!sd_mount_error;
 return !fs?FR_OK:sd_mount_error?FR_DISK_ERR:sd_present?FR_OK:FR_NOT_READY;
}
static FRESULT f_open(FIL *f,const char *name,int flags){
 assert(f==fs_file&&sd_mounted&&!sd_open&&!strcmp(name,"/Settings/profiles.bin"));
 if(flags&FA_CREATE_ALWAYS){if(sd_write_error)return FR_DENIED;sd_exists=true;sd_length=0;}
 else if(!sd_exists)return FR_NO_FILE;
 sd_open=true;return FR_OK;
}
static unsigned f_size(FIL *f){assert(f==fs_file&&sd_open);return sd_length;}
static FRESULT f_read(FIL *f,void *buf,UINT size,UINT *n){
 assert(f==fs_file&&sd_open&&(uintptr_t)buf>=(uintptr_t)spi_buffer&&(uintptr_t)buf+size<=(uintptr_t)fs_file);
 if(sd_read_error){*n=0;return FR_DISK_ERR;}
 *n=size<sd_length?size:sd_length;memcpy(buf,sd_file.bytes,*n);return FR_OK;
}
static FRESULT f_write(FIL *f,const void *buf,UINT size,UINT *n){
 assert(f==fs_file&&sd_open&&size<=sizeof(sd_file)&&(uintptr_t)buf>=(uintptr_t)spi_buffer&&(uintptr_t)buf+size<=(uintptr_t)fs_file);
 ++sd_writes;*n=size;sd_length=size;memcpy(sd_file.bytes,buf,size);return FR_OK;
}
static FRESULT f_close(FIL *f){assert(f==fs_file&&sd_open);sd_open=false;return sd_close_error?FR_DISK_ERR:FR_OK;}
static FRESULT f_mkdir(const char *p){assert(sd_mounted&&!strcmp(p,"/Settings"));return FR_OK;}
static FRESULT f_unlink(const char *name){assert(sd_mounted&&!sd_open&&!strcmp(name,"/Settings/profiles.bin"));if(!sd_exists)return FR_NO_FILE;if(sd_write_error)return FR_DENIED;++sd_deletes;sd_exists=false;sd_length=0;return FR_OK;}
static void lcd_bulk_finish(void){}
static void flash_program_half_word_buffer(uint16_t *dst,uint16_t *src,uint16_t n){
 assert((void*)dst==(void*)&pages[0]||(void*)dst==(void*)&pages[1]);
 assert(n<=FLASH_PAGESIZE);++write_count;memset(dst,0xff,FLASH_PAGESIZE);
 memcpy(dst,src,fail_write?n/2:n);
}
'''
storage=part(s,'// Flash profiles are written only by explicit Apply or Plot','// The native root')
# Test actual graph-button and Apply callbacks; the LCD is not emulated.
setup_callbacks=r'''
typedef struct {char label[32];union {float f;} p1;int icon,bg;} button_t;
#define UI_FUNCTION_ADV_CALLBACK(n) void n(uint16_t data,button_t *b)
#include <stdarg.h>
static int host_plot_printf(char *dst,size_t size,const char *fmt,...){va_list ap;va_start(ap,fmt);int n=vsnprintf(dst,size,fmt,ap);va_end(ap);return n;}
#define plot_printf host_plot_printf
// Compile the actual shared menu callbacks; only drawing/native launch are stubbed.
#undef UI_FUNCTION_CALLBACK
#define UI_FUNCTION_CALLBACK(n) void n(uint16_t data)
static unsigned response_open_calls;
static void response_open(void){++response_open_calls;}
'''+part(s,'static unsigned response_graph(void)', 'static const menuitem_t menu_response[]={')
setup_callbacks+=r'''
#define H4_GRID_MENU 1
#define REDRAW_CAL_STATUS 16
#define BUTTON_ICON_CHECK 1
#define BUTTON_ICON_NOCHECK 0
#define LCD_INTERP_CAL_COLOR 17
#define LCD_MENU_COLOR 18
#define CALSTAT_OPEN (1<<1)
#define CALSTAT_SHORT (1<<2)
#define CALSTAT_THRU (1<<3)
#define S_Hz "Hz"
static unsigned reset_sweeps;
static void reset_sweep_frequency(void){++reset_sweeps;}
const menuitem_t menu_recall[]={19};
static const menuitem_t menu_load_calibration[]={20};
static void cal_pick_open(void){menu_push_submenu(menu_load_calibration);}
'''+part(s,'static UI_FUNCTION_ADV_CALLBACK(menu_cal_enh_acb)', 'extern const menuitem_t menu_save[];')+part(s,'extern const menuitem_t menu_recall[];', 'static UI_FUNCTION_ADV_CALLBACK(menu_cal_apply_acb)')
setup_callbacks+=r'''
enum {KM_CABLE_LEN,KM_CABLE_VF};
#define S_METRE "m"
#include "cable_presets.h"
static char kp_buf[16];
static unsigned keypad_last, pending_calls;
static void menu_keyboard_acb(uint16_t data,button_t *b){assert(!b);keypad_last=data;}
static void cable_open(void){++pending_calls;}
'''+part(s,'static void input_cable_vf(', '\n#endif')+part(s,'static UI_FUNCTION_ADV_CALLBACK(cable_selector_acb)', 'static UI_FUNCTION_ADV_CALLBACK(cable_range_acb)')+part(s,'static UI_FUNCTION_ADV_CALLBACK(cable_measure_acb)', 'static const menuitem_t menu_mode_cable_actions[]=')
setup_callbacks+=r'''
#define POINTS_SET_COUNT 5
static const uint16_t point_counts_set[]={51,101,201,301,401};
'''+part(s,'static UI_FUNCTION_ADV_CALLBACK(profile_points_acb)', 'static UI_FUNCTION_ADV_CALLBACK(tune_setting)')
setup_callbacks+=part(s,'// TDR display range and window are independent','static const menuitem_t menu_mode_tdr_actions[]=')
setup_menu=part(s,'static const menuitem_t menu_response[]={','\n};')
assert setup_menu.count('{MT_')==8
items=('menu_band_open_cb','response_graph_acb','response_analysis_acb','profile_points_acb','menu_cal','menu_back_cb','response_plot_cb')
assert [setup_menu.index(x) for x in items]==sorted(setup_menu.index(x) for x in items)
assert 'menu_mode_analysis' not in s
assert 'menu_antenna_analysis' not in s
assert 'antenna_analysis_select_cb' not in s
main=r'''
static void save_cal(unsigned id,uint32_t lo,uint32_t hi,uint8_t power,float sentinel){
 properties_t *p=&slots[id];memset(p,0,sizeof(*p));
 p->_cal_frequency0=lo;p->_cal_frequency1=hi;p->_cal_power=power;p->_cal_sweep_points=401;
 p->_cal_status=CALSTAT_APPLY|CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_ED|CALSTAT_EX;
 p->_cal_load_r=50;p->_cal_data[0][0][0]=sentinel;slot_present[id]=true;
}
static void attach_cal(unsigned id){
 const properties_t *p=get_properties(id);assert(p);
 cal_frequency0=p->_cal_frequency0;cal_frequency1=p->_cal_frequency1;cal_sweep_points=p->_cal_sweep_points;
 cal_power=p->_cal_power;cal_status=p->_cal_status;lastsaveid=id;
 current_props._cal_load_r=p->_cal_load_r;memcpy(cal_data,p->_cal_data,sizeof(cal_data));
}
static void profiles_check(void){
 h4_mode_view response;
 mode_default_view(H4_MODE_RESPONSE,&response);
 assert(response.valid && response.tr[0].enabled && response.tr[0].type==TRC_LOGMAG && response.tr[0].channel==1);
 assert(response.tr[1].enabled && response.tr[1].type==TRC_SWR && response.tr[1].channel==0);
 assert(!response.tr[2].enabled && !response.tr[3].enabled && response.measure==MEASURE_NONE);
 // The existing native boot setup is captured independently of Breeze.
 start=100000;stop=900000000;current_props._power=3;config._bandwidth=255;
 sweep_points=201;trace[0].enabled=1;trace[0].type=TRC_LOGMAG;trace[0].scale=10;current_trace=0;
 trace[1].enabled=1;trace[1].type=TRC_LOGMAG;trace[1].channel=1;trace[1].scale=10;
 trace[2].enabled=1;trace[2].type=TRC_SMITH;trace[2].scale=1;
 trace[3].enabled=1;trace[3].type=TRC_PHASE;trace[3].channel=1;trace[3].scale=90;
 mode_active=H4_MODE_PROFI;mode_save();mode_active=H4_MODE_NONE;
 menu_mode_open_cb(H4_MODE_SWR);assert(mode_active==H4_MODE_SWR&&sweep_points==401&&config._bandwidth==7&&current_props._power==255);
 assert(trace[0].type==TRC_SWR&&trace[0].enabled&&!trace[1].enabled);
 backup_0 bk={.points=201,.bw=255,.id=1,.leveler=2,.brightness=70};
 rtc[0]=bk.v;rtc[1]=100000;rtc[2]=900000000;rtc[3]=50;rtc[4]=1u<<VNA_MODE_SEARCH;
 config._brightness=85;config._vna_mode=1u<<VNA_MODE_AUTO_NAME;
 config_t saved=config;ui_native_config_for_save(&saved);
 assert(saved._bandwidth==255&&config._bandwidth==7);
 bk.brightness=85;assert(rtc[0]==bk.v&&rtc[1]==100000&&rtc[2]==900000000&&rtc[3]==50);
 assert(rtc[4]==((1u<<VNA_MODE_SEARCH)|(1u<<VNA_MODE_AUTO_NAME)));
 set_sweep_range(7000000,7200000);band_applied=false;set_sweep_points(101);breeze_sweep_write(config._reserved,(breeze_sweep_settings){401,19,1,1});breeze_apply_global_sweep();
 trace[0].scale=0.5;set_marker_index(0,23);h4_swr_settings[0]=4;h4_swr_settings[1]=3;
 electrical_delayS11=1e-9f;s21_offset=2.0f;current_props._portz=75;
 config._vna_mode=(1u<<VNA_MODE_AUTO_NAME)|(1u<<VNA_MODE_SMOOTH);set_smooth_factor(3);
 save_cal(0,7000000,7200000,1,1.25f);attach_cal(0);
 sweep_mode=SWEEP_ONCE; // SWR paused, multi defaults to running
 menu_mode_open_cb(H4_MODE_MULTI);
 assert(mode_active==H4_MODE_MULTI&&start==14000000&&stop==14350000&&sweep_points==401);
 assert(config._bandwidth==19&&current_props._power==1&&!(cal_status&CALSTAT_APPLY)&&lastsaveid==NO_SAVE_SLOT);
 assert(cal_data[0][0][0]==0&&h4_swr_settings[0]==0&&h4_swr_settings[1]==0&&electrical_delayS11==0&&s21_offset==0);
 assert(current_props._portz==50&&smooth_factor==0&&(sweep_mode&SWEEP_ENABLE)&&VNA_MODE(VNA_MODE_AUTO_NAME));
 set_sweep_range(14000000,14350000);breeze_sweep_write(config._reserved,(breeze_sweep_settings){401,79,2,1});breeze_apply_global_sweep();set_sweep_points(201);h4_swr_settings[1]=1;
 attach_cal(0);
 menu_mode_open_cb(H4_MODE_SWR);
 assert(start==7000000&&stop==7200000&&sweep_points==101&&config._bandwidth==79&&current_props._power==2);
 assert(lastsaveid==0&&!(cal_status&CALSTAT_APPLY)&&cal_data[0][0][0]==1.25f);
 // Calibration uses global 401 points and restores the profile's 101.
 breeze_cal_prepare();assert(sweep_points==401&&config._bandwidth==79&&current_props._power==2);
 breeze_cal_prepare();breeze_cal_restore();assert(sweep_points==101);
 breeze_cal_restore();assert(sweep_points==101);
 assert(trace[0].scale==0.5&&markers[0].index==23&&h4_swr_settings[0]==4&&h4_swr_settings[1]==3);
 assert(electrical_delayS11==1e-9f&&s21_offset==2.0f&&current_props._portz==75&&smooth_factor==3&&!(sweep_mode&SWEEP_ENABLE));
 menu_profi_open_cb(0);assert(profi_active&&mode_active==H4_MODE_PROFI&&start==100000&&stop==900000000&&sweep_points==201&&current_props._power==3);
 assert(config._bandwidth==255&&electrical_delayS11==0&&!band_applied);
 assert(trace[0].enabled&&trace[0].type==TRC_LOGMAG&&trace[0].channel==0);
 assert(trace[1].enabled&&trace[1].type==TRC_LOGMAG&&trace[1].channel==1);
 assert(trace[2].enabled&&trace[2].type==TRC_SMITH&&trace[2].channel==0);
 assert(trace[3].enabled&&trace[3].type==TRC_PHASE&&trace[3].channel==1);
 set_sweep_frequency(ST_CW,433000000);set_power(0);set_bandwidth(7);electrical_delayS11=2e-9f;
 trace[2].type=TRC_SMITH;trace[2].scale=2;trace[2].enabled=1;
 menu_profi_back_cb(0);assert(rtc_writes==1);assert(!profi_active&&mode_active==H4_MODE_SWR&&start==7000000&&current_props._power==2&&cal_data[0][0][0]==1.25f);
 menu_profi_open_cb(0);assert(start==433000000&&stop==433000000&&(props_mode&TD_CENTER_SPAN)&&current_props._power==0&&trace[2].enabled&&trace[2].scale==2&&electrical_delayS11==2e-9f);
 menu_profi_back_cb(0);menu_mode_open_cb(H4_MODE_MULTI);
 assert(start==14000000&&sweep_points==201&&config._bandwidth==79&&current_props._power==2&&lastsaveid==0&&cal_data[0][0][0]==1.25f&&h4_swr_settings[1]==1);
 // Enhanced Response is global, not restored from the mode's old option.
 assert(cal_status&CALSTAT_ENHANCED_RESPONSE);
 breeze_sweep_settings g=breeze_sweep_read(config._reserved);g.enhanced=0;
 breeze_sweep_write(config._reserved,g);breeze_apply_global_sweep();
 assert(!(cal_status&CALSTAT_ENHANCED_RESPONSE));
 h4_mode_range_for(H4_MODE_SWR)->cal_options|=H4_PROFILE_CAL_ENH;
 menu_mode_open_cb(H4_MODE_SWR);assert(!(cal_status&CALSTAT_ENHANCED_RESPONSE));
 menu_mode_open_cb(H4_MODE_MULTI);assert(!(cal_status&CALSTAT_ENHANCED_RESPONSE));
 g.enhanced=1;breeze_sweep_write(config._reserved,g);breeze_apply_global_sweep();
 assert(cal_status&CALSTAT_ENHANCED_RESPONSE);
 // Unsaved RAM changes are not mistaken for slot data and cannot leak.
 cal_data[0][0][0]=9.0f;strcpy(cal_source_name,"HF.CAL");
 menu_mode_open_cb(H4_MODE_SWR);menu_mode_open_cb(H4_MODE_MULTI);
 assert(lastsaveid==NO_SAVE_SLOT&&!(cal_status&CALSTAT_APPLY)&&cal_data[0][0][0]==0&&!cal_source_name[0]);
 // A shared slot can be updated externally: incompatible new calibration is not applied.
 menu_mode_open_cb(H4_MODE_SWR);menu_mode_open_cb(H4_MODE_MULTI);
 save_cal(0,3500000,3800000,1,5.0f);menu_mode_open_cb(H4_MODE_SWR);
 assert(start==7000000&&lastsaveid==0&&!(cal_status&CALSTAT_APPLY));
 menu_mode_open_cb(H4_MODE_MULTI);slot_present[0]=false;menu_mode_open_cb(H4_MODE_SWR);
 assert(lastsaveid==NO_SAVE_SLOT&&!(cal_status&CALSTAT_APPLY));
 puts("Independent SWR/Multi/Profi setup, pause, CW, corrections, shared C0, unsaved/incompatible/missing calibration: PASS");
}
static void load_then_select(h4_mode_id id){
 mode_disk_load();
 assert(mode_active==H4_MODE_NONE);
 menu_mode_open_cb(id);
}
static void storage_check(void){
 memset(pages,0xff,sizeof(pages));
 uint32_t previous=start;mode_disk_load();assert(start==previous&&save_errors==0);
 mode_disk_save(true);assert(h4_store_valid(&pages[0].record,&mode_disk_limits)&&write_count==1);
 unsigned w=write_count;mode_disk_save(false);assert(write_count==w);
 mode_disk_save(true);assert(write_count==w);
 set_marker_index(0,5);mode_disk_save(true);assert(write_count==w);
 menu_mode_open_cb(H4_MODE_MULTI);mode_disk_save(true);assert(write_count==w);
 menu_mode_open_cb(H4_MODE_SWR);mode_disk_save(true);assert(write_count==w);
 set_sweep_range(7000000,7100000);mode_disk_save(false);assert(write_count==w);
 mode_disk_save(true);assert(write_count==w+1&&h4_store_valid(&pages[1].record,&mode_disk_limits));
 assert(pages[1].record.active==H4_MODE_NONE);
 // A previously saved mode must not replace the live boot range.
 h4_store_pack(&pages[1].record,pages[1].record.sequence,mode_band_hash(),H4_MODE_SWR);
 assert(pages[1].record.active==H4_MODE_SWR);
 set_sweep_range(3500000,3800000);mode_disk_load();
 assert(mode_active==H4_MODE_NONE && start==3500000 && stop==3800000);
 menu_mode_open_cb(H4_MODE_SWR);assert(mode_active==H4_MODE_SWR&&start==7000000&&stop==7100000);
 assert(h4_mode_range_for(H4_MODE_MULTI)->range.start==14000000&&h4_mode_range_for(H4_MODE_PROFI)->range.start==433000000);
 h4_mode_range_for(H4_MODE_PROFI)->range.start=12345678;
 load_then_select(H4_MODE_SWR);assert(h4_mode_range_for(H4_MODE_PROFI)->range.start==12345678);
 fail_write=true;set_sweep_range(1800000,2000000);mode_disk_save(true);fail_write=false;
 assert(save_errors==1);
 load_then_select(H4_MODE_SWR);assert(start==7000000&&stop==7100000);
 menu_profi_open_cb(0);w=write_count;mode_disk_save(true);mode_disk_load();assert(write_count==w&&profi_active);
 menu_profi_back_cb(0);mode_active=H4_MODE_NONE;load_then_select(H4_MODE_SWR);assert(!profi_active&&stop==7100000);
 // Independent selected-band masks survive the same boot loader.
 menu_mode_open_cb(H4_MODE_SWR);
 band_last_mask=1u<<3;band_last_manual=false;band_applied=true;
 band_last=(h4_range_t){7000000,7200000};band_last_expansion=0;
 band_visibility.applied=false;
 set_sweep_range(band_last.start,band_last.stop);mode_disk_save(true);
 menu_mode_open_cb(H4_MODE_MULTI);
 band_last_mask=(1u<<1)|(1u<<5);band_last_manual=false;band_applied=true;
 band_last=(h4_range_t){1810000,14350000};band_last_expansion=0;
 assert(band_visibility.applied);
 set_sweep_range(band_last.start,band_last.stop);mode_disk_save(true);
 memset(h4_mode_range_for(H4_MODE_SWR),0,sizeof(h4_mode_range));
 memset(h4_mode_range_for(H4_MODE_MULTI),0,sizeof(h4_mode_range));
 mode_active=H4_MODE_NONE;load_then_select(H4_MODE_MULTI);
 assert(mode_active==H4_MODE_MULTI&&band_last_mask==((1u<<1)|(1u<<5))&&band_visibility.applied);
 menu_mode_open_cb(H4_MODE_SWR);assert(band_last_mask==(1u<<3)&&start==7000000&&stop==7200000&&!band_visibility.applied);
 puts("Profile Flash adapter: changed-only Apply/Plot saves, A/B, independent band masks, interrupted write, independent Profi: PASS");
}
static void hybrid_check(void){
 // Last valid Flash profile is the fallback; a new SD is seeded from it.
 const h4_store_record *flash=h4_store_latest(&pages[0].record,&pages[1].record,&mode_disk_limits);
 assert(flash);h4_store_record fallback=*flash;unsigned w=write_count;
 sd_present=true;mode_disk_load();assert(sd_exists&&sd_writes==1&&write_count==w&&!sd_mounted);
 assert(!memcmp(&fallback,&sd_file.record,sizeof(fallback)));
 // Changed settings write only SD, and unchanged Apply/Plot does not write.
 menu_mode_open_cb(H4_MODE_SWR);band_applied=false;set_sweep_range(10000000,10100000);
 mode_disk_save(true);assert(sd_writes==2&&write_count==w);
 assert(h4_store_valid(&sd_file.record,&mode_disk_limits));
 mode_disk_save(true);assert(sd_writes==2&&write_count==w);
 // SD remains authoritative even when the Flash fallback later gets a newer sequence.
 sd_present=false;set_sweep_range(28000000,29000000);mode_disk_save(true);assert(write_count==w+1);
 sd_present=true;load_then_select(H4_MODE_SWR);assert(start==10000000&&stop==10100000);
 w=write_count;unsigned d=sd_deletes,sw=sd_writes;
 // A version mismatch is replaced by the newest Flash profile, without migration.
 sd_file.record.version++;load_then_select(H4_MODE_SWR);assert(start==28000000&&stop==29000000);
 assert(sd_deletes==d+1&&sd_writes==sw+1&&write_count==w);
 assert(h4_store_valid(&sd_file.record,&mode_disk_limits));
 // CRC damage and truncated file are also replaced, but read errors never delete files.
 sd_file.record.checksum^=1;load_then_select(H4_MODE_SWR);assert(sd_deletes==d+2&&sd_writes==sw+2);
 sd_length=12;load_then_select(H4_MODE_SWR);assert(sd_deletes==d+3&&sd_writes==sw+3);
 d=sd_deletes;sw=sd_writes;sd_read_error=true;load_then_select(H4_MODE_SWR);assert(start==28000000&&sd_deletes==d&&sd_writes==sw);
 set_sweep_range(7000000,7100000);mode_disk_save(true);assert(write_count==w+1&&sd_deletes==d&&sd_writes==sw&&sd_errors==1);
 sd_read_error=false;load_then_select(H4_MODE_SWR);assert(start==28000000); // valid SD wins by policy
 // If SD write fails, Flash fallback is still available without the card.
 sd_write_error=true;set_sweep_range(3500000,3800000);mode_disk_save(true);assert(write_count==w+2&&sd_errors==2);
 sd_write_error=false;sd_present=false;load_then_select(H4_MODE_SWR);assert(start==3500000&&stop==3800000);
 // USB MSC owns the SD workspace; neither load nor save may access it.
 sd_present=true;sd_usb=true;w=write_count;mode_disk_save(true);mode_disk_load();assert(write_count==w&&sd_writes==sw&&!mode_sd_reset());sd_usb=false;
 // Reset removes only the profile file; absent card/file is harmless.
 assert(mode_sd_reset()&&!sd_exists);assert(mode_sd_reset());sd_present=false;assert(mode_sd_reset());
 // Empty Flash and missing SD profile create a valid default record (no migration).
 memset(pages,0xff,sizeof pages);for(unsigned i=0;i<H4_MODE_PROFI;++i){h4_mode_defaults(h4_mode_range_for(i));memset(h4_mode_view_for(i),0,sizeof(h4_mode_view));}
 mode_active=H4_MODE_NONE;sd_present=true;mode_disk_load();assert(sd_exists&&h4_store_valid(&sd_file.record,&mode_disk_limits)&&sd_file.record.active==H4_MODE_NONE);
 assert(write_count==w&&!sd_mounted&&!sd_open);
 puts("Hybrid SD/Flash profiles: SD priority, changed-only writes, Flash seeding, invalid files, I/O fallback, MSC isolation, reset: PASS");
}
static void response_profile_check(void){
 // The previously disabled Response profile uses existing descriptors and
 // its own filter selector; native analysis always remains disabled.
 menu_mode_open_cb(H4_MODE_RESPONSE);
 assert(mode_active==H4_MODE_RESPONSE && menu_now==menu_response && current_props._measure==MEASURE_NONE);
 {uint16_t oldpoints=sweep_points;uint8_t oldglobal[3];memcpy(oldglobal,config._reserved,3);
  uint16_t other=h4_mode_range_for(H4_MODE_SWR)->points;button_t label={0};
  set_sweep_points(401);const unsigned expected[]={51,101,201,301,401};
  for(unsigned i=0;i<5;++i){profile_points_acb(0,NULL);assert(sweep_points==expected[i]&&h4_mode_range_for(H4_MODE_RESPONSE)->points==expected[i]);
   profile_points_acb(0,&label);char text[32];snprintf(text,sizeof(text),"Sweep Points\n%u",expected[i]);assert(!strcmp(label.label,text));}
  assert(!memcmp(oldglobal,config._reserved,3)&&h4_mode_range_for(H4_MODE_SWR)->points==other);
  set_sweep_points(oldpoints);h4_mode_range_for(H4_MODE_RESPONSE)->points=oldpoints;
 }
 assert(trace[0].type==TRC_LOGMAG && trace[0].channel==1 && trace[1].type==TRC_SWR && trace[1].channel==0);
 set_trace_type(1,TRC_PHASE,1);set_trace_enable(1,true);
 h4_mode_view_for(H4_MODE_RESPONSE)->measure=BR_ANALYSIS_BSF;
 band_visibility.applied=false;
 set_sweep_points(301);breeze_sweep_write(config._reserved,(breeze_sweep_settings){401,11,3,1});breeze_apply_global_sweep();
 set_sweep_range(10000000,30000000);mode_disk_save(true);
 assert(sd_exists && h4_store_valid(&sd_file.record,&mode_disk_limits));
 assert(sd_file.record.profile[H4_MODE_RESPONSE].view.measure==BR_ANALYSIS_BSF);
 assert(sd_file.record.profile[H4_MODE_RESPONSE].range.points==301);
 assert(sd_file.record.profile[H4_MODE_RESPONSE].range.bandwidth==0);
 assert(sd_file.record.profile[H4_MODE_RESPONSE].range.power==H4_PROFILE_POWER_AUTO);
 // Apply scale policies while zoomed: write only the captured base profile.
 h4_mode_range *rr=h4_mode_range_for(H4_MODE_RESPONSE);
 rr->swr_scale=BR_SCALE_AUTO_BOTH;rr->swr_limit=BR_SCALE_AUTO_MIN;
 set_sweep_range(15000000,20000000);mode_disk_write(true);
 assert(sd_file.record.profile[H4_MODE_RESPONSE].range.range.start==10000000);
 assert(sd_file.record.profile[H4_MODE_RESPONSE].range.range.stop==30000000);
 assert(sd_file.record.profile[H4_MODE_RESPONSE].range.swr_scale==BR_SCALE_AUTO_BOTH);
 assert(sd_file.record.profile[H4_MODE_RESPONSE].range.swr_limit==BR_SCALE_AUTO_MIN);
 set_sweep_range(10000000,30000000);mode_disk_save(true);
 assert(rr->swr_scale==BR_SCALE_AUTO_BOTH && rr->swr_limit==BR_SCALE_AUTO_MIN);
 menu_mode_open_cb(H4_MODE_SWR);mode_active=H4_MODE_NONE;load_then_select(H4_MODE_RESPONSE);
 assert(mode_active==H4_MODE_RESPONSE && start==10000000 && stop==30000000 && !band_visibility.applied);
 assert(sweep_points==301&&config._bandwidth==11&&current_props._power==3);
 assert(trace[1].type==TRC_PHASE && trace[1].channel==1 && current_props._measure==MEASURE_NONE);
 assert(h4_mode_view_for(H4_MODE_RESPONSE)->measure==BR_ANALYSIS_BSF);
 assert(rr->swr_scale==BR_SCALE_AUTO_BOTH && rr->swr_limit==BR_SCALE_AUTO_MIN);
 response_graph_acb(0,NULL);
 assert(response_graph()==BR_GRAPH_S21_ONLY && !trace[1].enabled);
 mode_disk_save(true);
 menu_mode_open_cb(H4_MODE_SWR);mode_active=H4_MODE_NONE;load_then_select(H4_MODE_RESPONSE);
 assert(mode_active==H4_MODE_RESPONSE && response_graph()==BR_GRAPH_S21_ONLY);
 assert(trace[0].enabled && trace[0].channel==1 && trace[0].type==TRC_LOGMAG);
 response_graph_acb(0,NULL);assert(response_graph()==BR_GRAPH_S21_SWR && trace[1].enabled);
 puts("Response profile: graph, analysis and both scales persist; Zoom excluded; native measure OFF: PASS");
}

static void antenna_profile_check(void){
 // The former R/X slot is reused in place. No record or native-profile growth.
 assert(H4_MODE_ANTENNA_ANALYSIS==4 && sizeof(h4_store_record)==1720);
 menu_mode_open_cb(H4_MODE_ANTENNA_ANALYSIS);
 assert(mode_active==H4_MODE_ANTENNA_ANALYSIS && menu_now==menu_response);
 assert(antenna_graph()==0 && trace[0].type==TRC_R && trace[1].type==TRC_X);
 assert(current_props._measure==MEASURE_NONE && !(props_mode&DOMAIN_MODE));
 static const unsigned first[]={TRC_R,TRC_SWR,TRC_Z,TRC_SMITH};
 static const unsigned second[]={TRC_X,TRC_X,TRC_ZPHASE,TRC_X};
 static const char *names[]={"R + X","SWR + X","|Z| + Phase","Smith chart"};
 button_t b={0};
 assert(antenna_analysis()==H4_ANT_ANALYSIS_BOTH);
 response_analysis_acb(0,&b);assert(!strcmp(b.label,"Analysis\nRES + MIN"));
 int level=menu_current_level;
 static const char *an[]={"OFF","Resonance","Min SWR","RES + MIN"};
 for(unsigned a=0;a<H4_ANT_ANALYSIS_COUNT;++a){
   response_analysis_acb(0,NULL);assert(antenna_analysis()==a);
   assert(menu_now==menu_response && menu_current_level==level);
   response_analysis_acb(0,&b);assert(strstr(b.label,an[a]));
   assert(antenna_analysis()==a); // drawing must not cycle
 }
 response_analysis_acb(0,NULL);response_analysis_acb(0,NULL);
 assert(antenna_analysis()==H4_ANT_ANALYSIS_RES);
 for(unsigned g=0;g<4;++g){
   response_graph_acb(0,&b);assert(strstr(b.label,names[g]));
   assert(antenna_analysis()==H4_ANT_ANALYSIS_RES);
   assert(antenna_graph()==g && trace[0].type==first[g] && trace[1].type==second[g]);
   assert(trace[0].enabled && trace[1].enabled==(g!=3) && !trace[2].enabled && !trace[3].enabled);
   assert(trace[0].channel==0 && trace[1].channel==0);
   response_graph_acb(0,NULL);
 }
 assert(antenna_graph()==0);
 antenna_set_graph(3);
 // The former 0050a preference byte may still exist in a valid profile.
 // It is now ignored; no migration or change to the profile layout.
 trace[3].smith_format=1;
 response_analysis_acb(0,&b);assert(!strcmp(b.label,"Analysis"));
 response_analysis_acb(0,NULL);assert(antenna_graph()==3 && !trace[1].enabled && antenna_analysis()==H4_ANT_ANALYSIS_RES);
 mode_save();mode_restore_view(H4_MODE_ANTENNA_ANALYSIS);
 assert(antenna_graph()==3 && !trace[1].enabled);
 antenna_set_graph(2);antenna_set_graph(3);assert(antenna_graph()==3);
 antenna_set_graph(2);set_sweep_range(7000000,7300000);set_sweep_points(201);breeze_sweep_write(config._reserved,(breeze_sweep_settings){401,19,2,1});breeze_apply_global_sweep();
 band_visibility.applied=false;
 h4_mode_range *r=h4_mode_range_for(H4_MODE_ANTENNA_ANALYSIS);r->swr_scale=3;r->swr_limit=2;
 response_plot_cb(0);assert(response_open_calls==1);assert(h4_store_valid(&sd_file.record,&mode_disk_limits));
 assert(sd_file.record.active==H4_MODE_NONE);
 assert(sd_file.record.profile[H4_MODE_ANTENNA_ANALYSIS].view.measure==H4_ANT_ANALYSIS_RES);
 assert(sd_file.record.profile[H4_MODE_ANTENNA_ANALYSIS].view.tr[1].type==TRC_ZPHASE);
 assert(sd_file.record.profile[H4_MODE_ANTENNA_ANALYSIS].view.tr[3].smith==1);
 assert(sd_file.record.profile[H4_MODE_ANTENNA_ANALYSIS].range.points==201);
 // Switching to Response or Profi cannot overwrite the new mode's profile.
 menu_mode_open_cb(H4_MODE_RESPONSE);assert(h4_mode_view_for(H4_MODE_RESPONSE)->measure==BR_ANALYSIS_BSF);
 response_analysis_acb(0,&b);assert(!strcmp(b.label,"Filter analysis\nBSF"));
 response_analysis_acb(0,NULL);assert(h4_mode_view_for(H4_MODE_RESPONSE)->measure==BR_ANALYSIS_OFF);
 assert(antenna_analysis()==H4_ANT_ANALYSIS_RES);
 assert(sweep_points==301 && config._bandwidth==19 && current_props._power==2);
 menu_profi_open_cb(0);assert(profi_active && mode_active==H4_MODE_PROFI);
 set_sweep_points(101);set_bandwidth(7);set_power(0);menu_profi_back_cb(0);
 mode_active=H4_MODE_NONE;load_then_select(H4_MODE_ANTENNA_ANALYSIS);
 assert(mode_active==H4_MODE_ANTENNA_ANALYSIS && antenna_graph()==2 && current_props._measure==MEASURE_NONE);
 assert(antenna_analysis()==H4_ANT_ANALYSIS_RES);
 assert(sweep_points==201 && config._bandwidth==19 && current_props._power==2 && !band_visibility.applied);
 assert(start==7000000 && stop==7300000 && r->swr_scale==3 && r->swr_limit==2);
 menu_profi_open_cb(0);assert(sweep_points==101 && config._bandwidth==7 && current_props._power==0);menu_profi_back_cb(0);
 puts("Antenna Analysis: shared menu, four graphs and analysis settings, SD reload, Profi isolation: PASS");
}
static void cable_profile_check(void){
 assert(mode_available(H4_MODE_TDR)&&!mode_available(H4_MODE_COMPONENTS));
 menu_mode_open_cb(H4_MODE_CABLE);
 h4_mode_range *r=h4_mode_range_for(H4_MODE_CABLE);
 assert(mode_active==H4_MODE_CABLE&&menu_now==menu_mode_cable_actions&&menu_current_level==1);
 assert(start==100000&&stop==100000000&&velocity_factor==66&&sweep_points==401);
 assert(!band_visibility.applied&&current_props._measure==MEASURE_NONE);
 assert(r->swr_scale==0&&r->swr_limit==0);
 button_t b={0};
 cable_selector_acb(0,&b);assert(!strcmp(b.label,"Measure\nCable length"));
 cable_value_acb(0,&b);assert(!strcmp(b.label,"Velocity factor\n66.0%"));
 cable_value_acb(0,NULL);assert(keypad_last==KM_CABLE_VF);
 cable_selector_acb(0,NULL);cable_selector_acb(0,&b);assert(!strcmp(b.label,"Measure\nVelocity factor"));
 cable_value_acb(0,NULL);assert(keypad_last==KM_CABLE_LEN);
 r->swr_limit=1; // legacy reserved value must not affect auto mode
 cable_measure_acb(0,&b);assert(!strcmp(b.label,"Measure cable\nOPEN / SHORT"));
 cable_measure_acb(0,NULL);assert(pending_calls==1);
 strcpy(kp_buf,"82.5");input_cable_vf(0,NULL);assert(velocity_factor==82&&r->vf==82&&r->expansion==5);
 strcpy(kp_buf,"100.1");input_cable_vf(0,NULL);assert(velocity_factor==82&&r->expansion==5);
 real_cable_len=12.5f;
 mode_disk_save(true);
 menu_mode_open_cb(H4_MODE_RESPONSE);menu_mode_open_cb(H4_MODE_CABLE);
 assert(r->swr_scale==1&&r->swr_limit==1&&velocity_factor==82&&r->expansion==5&&real_cable_len==12.5f);
 mode_active=H4_MODE_NONE;load_then_select(H4_MODE_CABLE);
 assert(mode_active==H4_MODE_CABLE&&r->swr_scale==1&&r->swr_limit==1&&velocity_factor==82&&r->expansion==5&&real_cable_len==12.5f);
 assert(current_props._measure==MEASURE_NONE&&sizeof(h4_store_record)==1720);
 puts("Cable Analysis: defaults, selector persistence, SD reload, native measurement disabled: PASS");
}
static void loss_profile_check(void){
 assert(H4_MODE_CABLE_LOSS==2 && sizeof(h4_store_record)==1720);
 menu_mode_open_cb(H4_MODE_CABLE_LOSS);
 h4_mode_range *r=h4_mode_range_for(H4_MODE_CABLE_LOSS);
 assert(mode_active==H4_MODE_CABLE_LOSS && menu_now==menu_mode_loss_actions && !band_visibility.applied);
 assert(start==100000 && stop==100000000 && velocity_factor==66 && sweep_points==401);
 assert(r->swr_scale==H4_LENGTH_NONE && r->swr_limit==0 && current_props._measure==MEASURE_NONE);
 r->swr_scale=H4_LENGTH_AUTO;r->swr_limit=1;
 strcpy(kp_buf,"69.5");input_cable_vf(0,NULL);
 real_cable_len=15.0f;mode_disk_save(true);
 menu_mode_open_cb(H4_MODE_CABLE);assert(velocity_factor==82);
 menu_mode_open_cb(H4_MODE_CABLE_LOSS);
 assert(r->swr_scale==H4_LENGTH_AUTO && r->swr_limit==1 && velocity_factor==69 && r->expansion==5 && real_cable_len==15.0f);
 mode_disk_save(true);mode_active=H4_MODE_NONE;load_then_select(H4_MODE_CABLE_LOSS);
 assert(mode_active==H4_MODE_CABLE_LOSS && r->swr_scale==H4_LENGTH_AUTO && r->swr_limit==1 && velocity_factor==69 && r->expansion==5);
 puts("Cable Loss profile: independent method / length mode / VF / SD reload, unchanged record: PASS");
}
static void tdr_profile_check(void){
 menu_mode_open_cb(H4_MODE_TDR);
 h4_mode_range *r=h4_mode_range_for(H4_MODE_TDR),*c=h4_mode_range_for(H4_MODE_CABLE);
 assert(mode_active==H4_MODE_TDR && menu_now==menu_mode_tdr_actions && !band_visibility.applied);
 assert(sweep_points==201 && velocity_factor==69 && r->expansion==5 && r->cable_len==20 && r->swr_scale==1);
 assert(current_props._measure==MEASURE_NONE && !(props_mode&DOMAIN_MODE));
 button_t b={0};tdr_range_acb(0,&b);assert(!strcmp(b.label,"Distance range\n20 m"));
 const unsigned next[]={50,100,120,5,10,20};
 for(unsigned i=0;i<6;++i){tdr_range_acb(0,NULL);assert(r->cable_len==next[i]);}
 tdr_window_acb(0,&b);assert(!strcmp(b.label,"Window\nNormal"));
 tdr_window_acb(0,NULL);tdr_window_acb(0,&b);assert(!strcmp(b.label,"Window\nMaximum"));
 tdr_window_acb(0,NULL);assert(r->swr_scale==0);tdr_window_acb(0,NULL);assert(r->swr_scale==1);
 tdr_vf_acb(0,&b);assert(!strcmp(b.label,"Velocity factor\n69.5%"));
 tdr_vf_acb(0,NULL);assert(keypad_last==KM_CABLE_VF);
 strcpy(kp_buf,"82.3");input_cable_vf(0,NULL);assert(velocity_factor==82 && r->expansion==3 && c->expansion==5);
 tdr_range_acb(0,NULL);tdr_window_acb(0,NULL);mode_disk_save(true);
 menu_mode_open_cb(H4_MODE_CABLE);assert(velocity_factor==82 && c->expansion==5);
 menu_mode_open_cb(H4_MODE_TDR);assert(r->cable_len==50 && r->swr_scale==2 && velocity_factor==82 && r->expansion==3);
 mode_disk_save(true);mode_active=H4_MODE_NONE;load_then_select(H4_MODE_TDR);
 assert(mode_active==H4_MODE_TDR && r->cable_len==50 && r->swr_scale==2 && r->expansion==3 && sizeof(h4_store_record)==1720);
 puts("Cable TDR profile: six ranges, three windows, fractional VF, independent mode and SD reload: PASS");
}
static void cable_cal_slot_restore_check(void){
 // A selected full slot must not be permanently disabled by temporary
 // global-power incompatibility. Cable modes must not change its contents.
 const unsigned full=CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_ED|CALSTAT_EX;
 breeze_sweep_settings g=breeze_sweep_read(config._reserved);g.power=2;
 breeze_sweep_write(config._reserved,g);
 menu_mode_open_cb(H4_MODE_SWR);set_sweep_range(7000000,7100000);
 save_cal(0,6000000,8000000,1,7.25f);attach_cal(0);cal_status&=~CALSTAT_APPLY;
 mode_save();h4_mode_range *r=h4_mode_range_for(H4_MODE_SWR);
 assert(r->cal_slot==0 && !(r->cal_options&H4_PROFILE_CAL_APPLY));
 menu_mode_open_cb(H4_MODE_TDR);menu_mode_open_cb(H4_MODE_CABLE);
 menu_mode_open_cb(H4_MODE_SWR);
 assert(lastsaveid==0 && !(cal_status&CALSTAT_APPLY) && (cal_status&full)==full);
 g.power=1;breeze_sweep_write(config._reserved,g);breeze_apply_global_sweep();
 // Reopening the same mode after restoring global power must reapply.
 menu_mode_open_cb(H4_MODE_SWR);assert(cal_status&CALSTAT_APPLY);
 // Repeat through the cable modes, including a stale saved Apply bit.
 mode_save();r->cal_options&=~H4_PROFILE_CAL_APPLY;
 assert(mode_apply(H4_MODE_TDR));assert(mode_apply(H4_MODE_SWR));
 assert(lastsaveid==0 && (cal_status&CALSTAT_APPLY) && cal_data[0][0][0]==7.25f);
 // Same slot, but no extrapolation outside the coverage or partial SOLT.
 r->range.stop=9000000;assert(mode_apply(H4_MODE_SWR));assert(!(cal_status&CALSTAT_APPLY));
 r->range.stop=7100000;slots[0]._cal_status&=~CALSTAT_EX;
 assert(mode_apply(H4_MODE_SWR));assert(!(cal_status&CALSTAT_APPLY));
 // Native Profi Apply preference remains independent.
 save_cal(0,6000000,8000000,1,7.25f);
 h4_mode_range native=*r;native.cal_options=0;native.power=1;
 mode_restore_cal(&native,true);assert(!(cal_status&CALSTAT_APPLY));
 native.cal_options=H4_PROFILE_CAL_APPLY;
 mode_restore_cal(&native,true);assert(cal_status&CALSTAT_APPLY);
 puts("Selected full calibration: temporary mismatch recovery, Cable TDR / Analysis transitions, range bounds, incomplete SOLT and Profi preference: PASS");
}
int main(void){
 band_table=h4_default_bands;band_count=h4_default_band_count;
 assert(h4_mode_range_for(H4_MODE_NONE)==NULL);
 for(unsigned i=0;i<H4_MODE_COUNT;++i) for(unsigned j=i+1;j<H4_MODE_COUNT;++j)
   assert(h4_mode_range_for(i)!=h4_mode_range_for(j)&&h4_mode_view_for(i)!=h4_mode_view_for(j));
 // Test the production menu callbacks, including empty calibration and Profi isolation.
 button_t b={0};
 cal_status=0;profi_active=false;settings_session=true;
 menu_cal_enh_acb(0,&b);assert(!strcmp(b.label,"Enhanced Response\nOFF"));
 menu_cal_enh_acb(0,NULL);assert(breeze_sweep_read(config._reserved).enhanced&&(cal_status&CALSTAT_ENHANCED_RESPONSE));
 menu_cal_enh_acb(0,&b);assert(!strcmp(b.label,"Enhanced Response\nON"));
 menu_cal_enh_acb(0,NULL);assert(!breeze_sweep_read(config._reserved).enhanced&&!(cal_status&CALSTAT_ENHANCED_RESPONSE));
 profi_active=true;menu_cal_enh_acb(0,NULL);assert((cal_status&CALSTAT_ENHANCED_RESPONSE)&&!breeze_sweep_read(config._reserved).enhanced);
 profi_active=false;breeze_apply_global_enhanced();assert(!cal_status);
 menu_cal_range_acb(0,&b);assert(!strcmp(b.label,"Calibration\nNot set"));
 menu_cal_range_acb(0,NULL);assert(menu_now==menu_load_calibration&&!reset_sweeps);
 cal_status=CALSTAT_ES|CALSTAT_INTERPOLATED;cal_sweep_points=401;cal_frequency0=50000;cal_frequency1=900000000;
 menu_cal_range_acb(0,&b);assert(!strncmp(b.label,"CAL:",4)&&b.bg==LCD_INTERP_CAL_COLOR);
 menu_cal_range_acb(0,NULL);assert(menu_now==menu_load_calibration&&!reset_sweeps);
 profi_active=true;menu_cal_range_acb(0,NULL);assert(reset_sweeps==1);
 profi_active=false;settings_session=false;menu_current_level=0;menu_now=menu_top;cal_status=0;
 puts("Global Enhanced toggle / status Recall / native Profi isolation: PASS");
 uint8_t bytes[3]={0};breeze_sweep_settings g=breeze_sweep_read(bytes);
 assert(g.points==401&&g.bandwidth==7&&g.power==255&&!g.enhanced);
 for(unsigned power=0;power<=4;++power){
  breeze_sweep_write(bytes,(breeze_sweep_settings){301,511,power==4?255:power,0});
  g=breeze_sweep_read(bytes);assert(g.points==301&&g.bandwidth==511&&g.power==(power==4?255:power)&&!g.enhanced);
 }
 profiles_check();storage_check();hybrid_check();response_profile_check();antenna_profile_check();cable_profile_check();tdr_profile_check();cable_cal_slot_restore_check();
 printf("Profiles: range=%zu B, view=%zu B, live plus Flash staging=%zu B\n",sizeof(h4_mode_range),sizeof(h4_mode_view),H4_MODE_COUNT*(sizeof(h4_mode_range)+sizeof(h4_mode_view))+sizeof(h4_store_record));
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='h4-modes-') as tmp:
 c=Path(tmp)/'test.c'; exe=Path(tmp)/'test'
 c.write_text(head+adapter+storage+setup_callbacks+main)
 subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-const-variable','-Wno-unused-function','-fsanitize=address,undefined','-fno-pie','-no-pie','-g','-I',str(root),str(c),str(root/'modes.c'),str(root/'bands.c'),str(root/'mode_store.c'),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
