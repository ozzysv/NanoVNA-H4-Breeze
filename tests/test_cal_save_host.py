"""Run firmware Save callbacks with simulated Flash, FatFs and display."""
from pathlib import Path
import subprocess
import tempfile
import re

ui = (Path(__file__).resolve().parents[1] / 'ui.c').read_text()
labels = re.search(r'labels\[\]=\{("CAL OFF".*?)\};', ui)[1].split(',')
assert labels[1] == labels[6] == '"CAL OK"'

def function(name):
    start = re.search(r'^.*\b' + name + r'(?:\([^;\n]*\)|\)) \{$', ui, re.M).start()
    return ui[start:ui.index('\n}', start)+2] + '\n'

src = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#define H4_GRID_MENU
#define STA_NOINIT 1
static int missing;
#define disk_status(d) missing
#define UI_FUNCTION_CALLBACK(n) void n(int data)
#define UI_FUNCTION_ADV_CALLBACK(n) void n(int data, button_t *b)
#define UI_KEYBOARD_CALLBACK(n) void n(int data, button_t *b)
#define FILE_SAVE_CALLBACK(n) int n(int f,int format)
#define S_Hz ""
#define plot_printf snprintf
#define get_properties(x) NULL
#define request_to_redraw(x) ((void)0)
#define menu_invalidate_display() ((void)0)
#define menu_draw(x) ((void)0)
static unsigned warnings;
#define ui_message_box(...) (++warnings)
#define draw_all() ((void)0)
#define breeze_apply_global_enhanced() ((void)0)
#define mode_disk_save(x) ((void)0)
#define VNA_MODE(x) automatic
#define rtc_get_FAT() 1u
#define f_mount(...) FR_OK
#define f_open(f,name,flags) mock_open(name)
#define f_close(x) (fault==3)
#define caldata_checksum_update(...) 123
#define ui_keyboard_cb(mode,b) input_filename(mode,b)
#define FF_LFN_BUF 64
#define MENU_STACK_DEPTH_MAX 5
#define current_menu_get_count() 5
#define MENU_BUTTON_HEIGHT(i) (i)
typedef int menuitem_t, FRESULT;
typedef unsigned UINT;
typedef struct {int magic,active,_frequency0,_frequency1,_cal_frequency0,_cal_frequency1,checksum;} properties_t;
typedef struct {int icon;char label[64]; union {unsigned u;} p1;} button_t;
typedef int (*file_save_cb_t)(int,int);
enum {UI_NORMAL,UI_MENU,UI_KEYPAD,K_DONE,K_CANCEL,TXT_KEYBOARD,FILE_OPT_REDRAW,
      MENU_BUTTON_MIN=1,MENU_BUTTON_MAX=8,SWEEP_ENABLE=1,KM_S1P_NAME=0,
      FR_OK=0,FR_DISK_ERR=1,FMT_CAL_FILE=1,NO_SAVE_SLOT=-1,PROPERTIES_MAGIC=42};
static int launcher_focus=1;
typedef unsigned freq_t;
static freq_t slot_bounds[7][2];
static int recalls;
#define BUTTON_ICON_CHECK 1
#define load_calibration_only(id) (++recalls)
#define load_properties(id) (++recalls)
#define cal_slot_scan(a,b,c) ((void)0)
static const int menu_recall[1],menu_top[1],menu_save[1],menu_calop[1],menu_cal[1],*menu_stack[5];
static int ui_mode,menu_current_level,selection,menu_button_height,keyboard_temp,
 keypad_menu_focus,keypad_mode,sweep_mode,fs_file,lastsaveid,automatic,fault,writes;
enum {KM_SET_MIN=250,KM_SET_MAX};
static void response_scale_keypad_done(unsigned upper,bool commit){assert(0);}
static bool profi_active,settings_session,keypad_from_menu;
static struct {int type;} kb={TXT_KEYBOARD},*keypads=&kb;
static char kp_buf[16]="manual",cal_source_name[64];
static properties_t current_props;
static void cal_done(void){current_props.active=1;}
static void breeze_cal_restore(void){}
static void ui_mode_normal(void){ui_mode=UI_NORMAL;current_props.active=0;}
static void toggle_sweep(void){sweep_mode^=1;}
static int caldata_save_only(int id){assert(!profi_active);lastsaveid=id;return fault;}
static int caldata_save(int id){assert(profi_active);return fault;}
static int f_write(int f,const char *p,UINT n,UINT *size){
 assert(current_props.active);writes++;*size=n-(fault==4);return fault==2;
}
static void ui_mode_keypad(int mode){
 keypad_from_menu=!profi_active && ui_mode==UI_MENU;
 keypad_menu_focus=selection;selection=-1;ui_mode=UI_KEYPAD;keypad_mode=mode;
}
'''
src += (Path(__file__).resolve().parents[1]/'breeze_cal_path.h').read_text()
src += """
enum {FR_INVALID_NAME=5,FR_EXIST};
static int f_mkdir(const char *dir){assert(!strcmp(dir,"/Calibration"));return FR_EXIST;}
static int mock_open(const char *name){
 if(strstr(name,".cal")) assert(!strcmp(name,automatic?"/Calibration/00000001.cal":"/Calibration/manual.cal"));
 else assert(!strcmp(name,"00000001.s1p"));
 return fault==1;
}
"""
src += function('ui_create_file')+function('save_cal')
src += 'static struct {file_save_cb_t save;int opt;char *ext;} file_opt[]={{save_cal,0,"s1p"},{save_cal,0,"cal"}};\n'
for name in ('ensure_selection','menu_move_back','menu_set_submenu','menu_push_submenu',
             'menu_caldone_cb','slot_label','menu_recall_acb','menu_save_acb','ui_save_file','fixScreenshotFormat',
             'menu_sdcard_cb','input_filename','keypad_finish'):
    src += function(name)
src += r'''
static void start(void){
 menu_current_level=3;menu_stack[2]=menu_cal;menu_stack[3]=menu_calop;
 ui_mode=UI_MENU;selection=2;lastsaveid=NO_SAVE_SLOT;writes=0;cal_source_name[0]=0;
 menu_caldone_cb(0);assert(menu_current_level==3 && menu_stack[3]==menu_save);
}
static void check(int retry){
 assert(ui_mode==UI_MENU && current_props.active && selection==2);
 assert(menu_current_level==(retry?3:2));
 assert(menu_stack[menu_current_level]==(retry?menu_save:menu_cal));
}
int main(void){
 start();missing=1;
 menu_stack[3]=menu_calop;menu_caldone_cb(0);check(0);
 sweep_mode=SWEEP_ENABLE;menu_sdcard_cb(FMT_CAL_FILE);
 assert(!writes&&sweep_mode==SWEEP_ENABLE&&ui_mode==UI_MENU);
 missing=0;
 profi_active=true;start();lastsaveid=5;
 for(unsigned i=0;i<7;i++){
   button_t b={0};menu_recall_acb(i,&b);
   char expected[]="C0 Empty";expected[1]+=i;assert(!strcmp(b.label,expected));
   menu_save_acb(i,&b);assert(!strcmp(b.label,expected));
   menu_recall_acb(i,NULL);assert(!recalls&&lastsaveid==5&&menu_current_level==3);
 }
 slot_bounds[2][0]=50000;menu_recall_acb(2,NULL);assert(recalls==1);
 profi_active=false;
 for(int id=0;id<7;id++)for(fault=0;fault<2;fault++){
  start();warnings=0;menu_save_acb(id,NULL);assert(warnings==(unsigned)fault);check(fault);assert(lastsaveid==id);
 }
 for(automatic=0;automatic<2;automatic++)for(int running=0;running<2;running++)
 for(fault=0;fault<(automatic?5:6);fault++){
  start();sweep_mode=running;menu_sdcard_cb(FMT_CAL_FILE);
  if(!automatic){assert(ui_mode==UI_KEYPAD && !sweep_mode);keypad_finish(fault==5?K_CANCEL:K_DONE);}
  check(fault!=0);assert(sweep_mode==running);
  assert(writes==(fault!=1 && fault!=5));
  assert(!strcmp(cal_source_name,fault?"":automatic?"00000001.cal":"manual.cal"));
 }
 automatic=1;fault=0;start();menu_sdcard_cb(0);assert(ui_mode==UI_NORMAL);
 profi_active=true;start();menu_save_acb(0,NULL);assert(ui_mode==UI_NORMAL);
 start();menu_sdcard_cb(FMT_CAL_FILE);assert(ui_mode==UI_NORMAL);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = str(Path(tmp) / 'save')
    subprocess.run(['cc','-std=c11','-x','c','-','-o',exe],input=src,text=True,check=True)
    subprocess.run([exe],check=True)
print('Calibration Save navigation and green labels passed')
