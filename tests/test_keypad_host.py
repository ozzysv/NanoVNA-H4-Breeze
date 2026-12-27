"""Host checks of H4 keypad functions with real raster fonts and stubbed LCD/firmware.
Run: python3 tests/test_keypad_host.py (requires a C compiler).
Not a substitute for building/testing the complete firmware.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
s=(root/'ui.c').read_text()
def part(a,b):
 return s[s.index(a):s.index(b,s.index(a))]
head=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define H4_GRID_MENU 1
#define SWEEP_POINTS_MAX 401
#define LCD_WIDTH 480
#define LCD_HEIGHT 320
#define SPI_BUFFER_SIZE 2048
#define LCD_LINK_COLOR 25
#define LCD_FG_COLOR 0
#define LCD_BG_COLOR 1
#define NUMINPUT_LEN 12
#define TXTINPUT_LEN 255
#define S_ENTER "\x16"
#define S_LARROW "\x1A"
#define S_MICRO "\x1D"
#define SWEEP_ENABLE 1
#define __USE_RTC__ 1
#define RGB565(r,g,b) ((((g)&0x1c)<<11)|(((b)&0xf8)<<5)|((r)&0xf8)|(((g)&0xe0)>>5))
typedef uint16_t pixel_t;
static pixel_t background_color,spi_buffer[SPI_BUFFER_SIZE];
static int transfers, menu_redraws, normal_calls, callbacks, invalidations, touch_releases, outside_field;
static bool restrict_field, callback_closes, sd_open;
static bool track_picker;
static unsigned picker_rows,picker_footer,picker_header;
static void track_start(void){picker_rows=picker_footer=picker_header=0;track_picker=true;}
static void track_stop(void){track_picker=false;assert(!picker_header);}
static void region(int x,int y,int w,int h) {assert(!sd_open);assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=480&&y+h<=320);transfers++; if(track_picker){
 if(y<36)picker_header++;
 for(unsigned i=0;i<6;i++)if(y<42+(int)i*40+35&&y+h>42+(int)i*40)picker_rows|=1u<<i;
 if(y+h>282){if(x<238)picker_footer|=1;if(x+w>242&&x<356)picker_footer|=2;if(x+w>360)picker_footer|=4;}
 } if(restrict_field && (y<42||y+h>90)) outside_field++;}
static pixel_t raster[480*320];
static void lcd_fill(int x,int y,int w,int h){region(x,y,w,h);for(int j=y;j<y+h;++j)for(int i=x;i<x+w;++i)raster[j*480+i]=background_color;}
static void lcd_bulk(int x,int y,int w,int h){region(x,y,w,h);assert(w*h<=SPI_BUFFER_SIZE);for(int j=0;j<h;++j)memcpy(&raster[(y+j)*480+x],&spi_buffer[j*w],w*sizeof(pixel_t));}
static void lcd_bulk_finish(void){}
static void lcd_set_colors(int f,int b){(void)f;(void)b;}
/* Native branches must compile, but this harness tests only Breeze. */
#define LCD_MENU_TEXT_COLOR 1
#define LCD_MENU_ACTIVE_COLOR 2
#define LCD_MENU_COLOR 3
#define LCD_INPUT_TEXT_COLOR 4
#define LCD_INPUT_BG_COLOR 5
#define KEYBOARD_BUTTON_BORDER 1
#define BUTTON_BORDER_FALLING 2
#define BUTTON_BORDER_RISE 4
#define NUM_FONT_GET_WIDTH 20
#define NUM_FONT_GET_HEIGHT 22
#define FONT_WIDTH 7
#define FONT_GET_HEIGHT 11
#define FONT_STR_HEIGHT 13
#define FONT_STR_WIDTH(n) ((n)*FONT_WIDTH)
typedef struct{int fg,bg,border;}button_t;
static void ui_draw_button(int x,int y,int w,int h,button_t*b){(void)x;(void)y;(void)w;(void)h;(void)b;assert(!"unexpected native keypad");}
static void lcd_drawfont(int c,int x,int y){(void)c;(void)x;(void)y;assert(!"unexpected native keypad");}
static void lcd_drawchar_size(int c,int x,int y,int n){(void)c;(void)x;(void)y;(void)n;assert(!"unexpected native keypad");}
static void lcd_drawstring(int x,int y,const char*s){(void)x;(void)y;(void)s;assert(!"unexpected native keypad");}
static void lcd_drawstring_size(const char*s,int x,int y,int n){(void)s;(void)x;(void)y;(void)n;assert(!"unexpected native keypad");}
static int get_lines_count(const char*s){int n=1;while(*s)if(*s++=='\n')++n;return n;}

static void set_area_size(int w,int h){assert(w==0&&h==0);}
static void touch_wait_release(void){touch_releases++;}
static void menu_invalidate_display(void){invalidations++;}
static void breeze_header_begin(const char *title,int h){assert(title&&(h==36||h==35));}
static void menu_draw(uint32_t mask){assert(mask==UINT32_MAX);menu_redraws++;}
static void ensure_selection(void){}
enum{UI_NORMAL,UI_MENU,UI_KEYPAD,UI_CABLE_PICKER};
static int ui_mode,selection,keypad_mode,keyboard_temp,sweep_mode;
static bool keypad_from_menu, profi_active;
static int8_t keypad_menu_focus;
static char kp_buf[256];
static void ui_mode_normal(void){ui_mode=UI_NORMAL;normal_calls++;}
static void toggle_sweep(void){sweep_mode^=SWEEP_ENABLE;}
static void ui_keyboard_cb(uint16_t mode,void *b){assert(mode==keypad_mode&&b==NULL);callbacks++;if(callback_closes)ui_mode_normal();}
enum{KP_0,KP_1,KP_2,KP_3,KP_4,KP_5,KP_6,KP_7,KP_8,KP_9,KP_PERIOD,KP_MINUS,KP_BS,KP_k,KP_M,KP_G,KP_m,KP_u,KP_n,KP_p,KP_X1,KP_ENTER,KP_PERCENT,KP_EMPTY=255};
typedef struct{uint16_t x_offs,y_offs,width,height;} keypad_pos_t;
typedef struct{uint8_t size,type;struct{uint8_t pos,c;}buttons[];}keypads_t;
static const keypads_t *keypads;
'''
native_header=(root/'nanovna.h').read_text()
start=native_header.index('#define NUM_INPUT_HEIGHT')
geometry=native_header[start:native_header.index('\n#if _USE_FONT_',start)]
font='#define H4_UI_CCM_INIT\n'+part('#include "breeze_theme.h"','\nstatic bool menu_is_grid')+part('static void grid_fill(', '// Shared H4 status header:')
pretty=part('static bool sub_keep_word(', '// One font policy for all Breeze menu buttons:')
keydata=part('enum {NUM_KEYBOARD, TXT_KEYBOARD};','// Get value from keyboard functions')
table=r'''
enum {KM_START, KM_STOP, KM_BAND_EXPANSION, KM_BAND_START, KM_BAND_STOP, KM_RTC_DATE, KM_RTC_TIME, KM_S1P_NAME, KM_FLOAT, KM_NFLOAT, KM_MKUFLOAT, KM_MFLOAT, KM_CABLE_VF, KM_CABLE_LEN, KM_SET_MIN, KM_SET_MAX};
static const struct {int keypad_type; const char *name;} keypads_mode_tbl[]={
 {KEYPAD_FREQ,"START"},{KEYPAD_FREQ,"STOP"},{KEYPAD_PERCENT,"EXPANSION"},{KEYPAD_FREQ,"BAND START"},{KEYPAD_FREQ,"BAND STOP"},
 {KEYPAD_UFLOAT,"SET DATE\nYY MM DD"},{KEYPAD_UFLOAT,"SET TIME\nHH MM SS"},{KEYPAD_TEXT,"S1P"},{KEYPAD_FLOAT,"S21 OFFSET"},
 {KEYPAD_NFLOAT,"E-DELAY"},{KEYPAD_MKUFLOAT,"CABLE LENGTH"},{KEYPAD_MFLOAT,"TOP"},{KEYPAD_CABLE_VF,"Velocity factor"},{KEYPAD_CABLE_LEN,"Cable length"},{KEYPAD_FLOAT,"Set MIN"},{KEYPAD_FLOAT,"Set MAX"}};
static unsigned scale_upper,scale_commit,scale_calls;
static void response_scale_keypad_done(unsigned upper,bool commit){scale_upper=upper;scale_commit=commit;scale_calls++;ui_mode=UI_NORMAL;}
'''
picker_stubs=part('#define SUB_X 7','// Band range has its own layout')
picker_stubs+=part('typedef struct {int x,y,w,h;} grid_rect_t;', 'static void menu_tile_paint(')
picker_stubs+=part('static void menu_tile_paint(', 'static void grid_draw(')
picker_stubs+='static sub_rect_t sub_rect(int i,int n){(void)i;(void)n;abort();}\n'
picker_stubs+=part('static void menu_clear_gaps(', 'static bool sub_keep_word(')+r"""
#include "breeze_plot_memory.h"
breeze_plot_memory_t breeze_plot_memory;
static bool cable_owned, fail_sd;
static void plot_cache_set_cable(void){cable_owned=true;}
static void plot_cache_set_native(bool native){(void)native;cable_owned=false;}
static bool plot_cache_cable_owned(void){return cable_owned;}
#define EVT_UP 1
#define EVT_DOWN 2
#define EVT_BUTTON_SINGLE_CLICK 4
#define FR_OK 0
#define FA_OPEN_EXISTING 0
#define FA_READ 1
#define plot_printf snprintf
typedef unsigned UINT;
static FILE *preset_file;
static void *fs_volume,*fs_file;
static int f_mount(void *p,const char *s,int v){(void)p;(void)s;return v&&fail_sd?1:0;}
static int f_open(void *p,const char *s,int mode){(void)p;assert(!strcmp(s,"/Settings/cables.ini"));(void)mode;preset_file=fopen(CABLE_FIXTURE,"rb");sd_open=preset_file!=NULL;return sd_open?0:1;}
static int f_read(void *p,char *b,unsigned n,UINT *nr){(void)p;assert(sd_open);*nr=fread(b,1,n,preset_file);return ferror(preset_file);}
static int f_close(void *p){(void)p;sd_open=false;return fclose(preset_file);}
"""
funcs=part('#ifdef H4_GRID_MENU\n// Keep the existing key codes','static void ui_keypad_lever(')
tests=r'''
static void click_code(int c){for(int i=0;i<keypads->size;i++){if(keypads->buttons[i].c==c){keypad_click(i);return;}}assert(0);}
static void open(int origin,int mode){ui_mode=origin;selection=3;ui_mode_keypad(mode);assert(ui_mode==UI_KEYPAD&&kp_buf[0]==0);}
int main(void){
 // Every keyboard and focus state uses valid screen rectangles.
 for(unsigned m=0;m<KM_SET_MIN;m++){
  open(UI_MENU,m);for(int i=0;i<keypads->size;i++){selection=i;keypad_draw_button(i);}keypad_finish(K_CANCEL);assert(ui_mode==UI_MENU&&selection==3);
 }
 int n=callbacks; open(UI_MENU,KM_START);click_code(KP_1);click_code(KP_4);click_code(KP_PERIOD);click_code(KP_2);click_code(KP_M);assert(ui_mode==UI_MENU&&selection==3&&callbacks==n+1);assert(strtoul(kp_buf,NULL,10)==14200000);
 open(UI_NORMAL,KM_STOP);click_code(KP_7);click_code(KP_M);assert(ui_mode==UI_NORMAL);
 open(UI_MENU,KM_BAND_START);click_code(KP_7);click_code(KP_M);assert(ui_mode==UI_MENU);
 open(UI_MENU,KM_BAND_EXPANSION);click_code(KP_3);click_code(KP_0);click_code(KP_PERCENT);assert(ui_mode==UI_MENU&&!strcmp(kp_buf,"30"));
 open(UI_MENU,KM_START);n=callbacks;ui_keypad_touch(60,125);assert(!strcmp(kp_buf,"7"));ui_keypad_touch(1,125);assert(!strcmp(kp_buf,"7"));ui_keypad_touch(60,319);assert(!strcmp(kp_buf,"7"));ui_keypad_touch(330,66);assert(!*kp_buf&&ui_mode==UI_KEYPAD);ui_keypad_touch(420,66);assert(ui_mode==UI_MENU&&n==callbacks);
 open(UI_MENU,KM_START);restrict_field=true;draw_numeric_input("123456789012");restrict_field=false;assert(!outside_field);
 open(UI_MENU,KM_START);strcpy(kp_buf,"123456789012");click_code(KP_M);assert(ui_mode==UI_KEYPAD&&!strcmp(kp_buf,"123456789012"));keypad_finish(K_CANCEL); // no truncation or endless loop
 open(UI_MENU,KM_S1P_NAME);keyboard_temp=1;sweep_mode=0;ui_keypad_touch(420,66);assert(ui_mode==UI_MENU&&sweep_mode==SWEEP_ENABLE&&keyboard_temp==0);
 open(UI_MENU,KM_S1P_NAME);callback_closes=true;click_code('A');click_code(S_ENTER[0]);assert(ui_mode==UI_NORMAL);callback_closes=false;
 open(UI_MENU,KM_S1P_NAME);memset(kp_buf,'W',255);kp_buf[255]=0;draw_text_input(kp_buf);keypad_finish(K_CANCEL);
 // Browser buttons use the largest fitting font without losing a filename.
 assert(breeze_browser_label(0,40,160,26,"img01.bmp",GRID_TEXT,GRID_TILE));
 assert(breeze_browser_label(0,300,42,20,"DEL",GRID_TEXT,GRID_TILE));
 int before_browser=transfers;
 assert(!breeze_browser_label(0,40,160,26,"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW.bmp",GRID_TEXT,GRID_TILE));
 assert(!breeze_browser_label(0,40,160,26,"\xc3\xa4.bmp",GRID_TEXT,GRID_TILE)&&transfers==before_browser);
 // Exact hit geometry: all four quarters of the right column; no middle seams.
 assert(cable_vf_input_tenth("69.5")==695&&cable_vf_input_tenth("100.0")==1000);
 assert(cable_vf_input_tenth("1.0")==10&&!cable_vf_input_tenth("100.1")&&!cable_vf_input_tenth("0.9")&&!cable_vf_input_tenth("999999999999")&&!cable_vf_input_tenth("66.55"));
 h4_cable_preset_t row;
 assert(cable_preset_parse("\"RG-316\", 0.695",&row)&&row.tenth==695);
 assert(cable_preset_parse("\"A\", 0.6955",&row)&&row.tenth==696);
 assert(!cable_preset_parse("\"bad\", 1.001",&row)&&!cable_preset_parse("\"bad\", nan",&row));
 open(UI_MENU,KM_CABLE_VF);click_code(KP_6);click_code(KP_9);click_code(KP_PERIOD);click_code(KP_5);click_code(KP_6);assert(!strcmp(kp_buf,"69.5"));keypad_finish(K_CANCEL);
 open(UI_MENU,KM_CABLE_VF);ui_keypad_touch(420,151);assert(ui_mode==UI_CABLE_PICKER&&cable_owned);
 assert(breeze_plot_memory.cable_picker.count==6&&breeze_plot_memory.cable_picker.more);
 assert(breeze_plot_memory.cable_picker.row[0].tenth==660);
 assert(raster[42*480+7]==GRID_HIGHLIGHT&&raster[43*480+8]==GRID_HIGHLIGHT&&raster[44*480+9]==GRID_SELECTED);
 assert(raster[82*480+7]==GRID_BORDER&&raster[83*480+8]==GRID_TILE);
 int before=callbacks;cable_picker_touch(4,55);cable_picker_touch(40,79);assert(callbacks==before&&ui_mode==UI_CABLE_PICKER);
 track_start();cable_picker_lever(EVT_UP);track_stop();assert(picker_rows==3&&!picker_footer);
 assert(raster[43*480+8]==GRID_TILE&&raster[83*480+8]==GRID_HIGHLIGHT);
 track_start();cable_picker_lever(EVT_DOWN);track_stop();assert(picker_rows==3&&!picker_footer);
 track_start();cable_picker_touch(420,298);track_stop();assert(breeze_plot_memory.cable_picker.page==1&&picker_rows==63&&picker_footer==2);
 track_start();cable_picker_touch(420,298);track_stop();assert(breeze_plot_memory.cable_picker.page==2&&picker_rows==63&&!picker_footer);
 n=callbacks;cable_picker_touch(40,42+2*40+15);assert(ui_mode==UI_MENU&&selection==3&&!cable_owned&&!strcmp(kp_buf,"73.5")&&callbacks==n+1);
 open(UI_MENU,KM_CABLE_VF);ui_keypad_touch(420,151);n=callbacks;
 cable_picker_lever(EVT_BUTTON_SINGLE_CLICK);assert(ui_mode==UI_MENU&&selection==3&&!cable_owned&&!strcmp(kp_buf,"66.0")&&callbacks==n+1);
 open(UI_MENU,KM_CABLE_VF);strcpy(kp_buf,"69.5");ui_keypad_touch(420,110);assert(ui_mode==UI_CABLE_PICKER);
 track_start();cable_picker_lever(EVT_DOWN);track_stop();assert(picker_rows==1&&picker_footer==4); // first row -> Next, Prev disabled
 track_start();cable_picker_lever(EVT_DOWN);track_stop();assert(!picker_rows&&picker_footer==5); // Next -> Back
 cable_picker_touch(100,298);assert(ui_mode==UI_KEYPAD&&!strcmp(kp_buf,"69.5"));
 ui_keypad_touch(420,210);assert(ui_mode==UI_MENU);
 open(UI_MENU,KM_CABLE_VF);ui_keypad_touch(420,145);
 unsigned total=0;do {for(unsigned i=0;i<breeze_plot_memory.cable_picker.count;++i){const char *name=breeze_plot_memory.cable_picker.row[i].name;assert(aa_width(band_tile_font(name,360,31),name)<=360);}total+=breeze_plot_memory.cable_picker.count;if(!breeze_plot_memory.cable_picker.more)break;track_start();cable_picker_touch(420,298);track_stop();assert(picker_rows==63);}while(1);
 assert(total==39&&breeze_plot_memory.cable_picker.count==3&&breeze_plot_memory.cable_picker.row[2].tenth==940);
 cable_picker_touch(290,298);assert(breeze_plot_memory.cable_picker.page==5);cable_picker_touch(100,298);keypad_finish(K_CANCEL);
 // Lever pagination keeps focus on its footer control, including boundaries.
 open(UI_MENU,KM_CABLE_VF);ui_keypad_touch(420,145);
 cable_picker_lever(EVT_DOWN); // first row -> Next
 assert(breeze_plot_memory.cable_picker.focus==H4_CABLE_PAGE+2);
 for(unsigned page=1;page<=6;++page){
  track_start();cable_picker_lever(EVT_BUTTON_SINGLE_CLICK);track_stop();
  assert(breeze_plot_memory.cable_picker.page==page&&breeze_plot_memory.cable_picker.focus==H4_CABLE_PAGE+2);
  assert(picker_rows==63&&picker_footer==(page==1?2:page==6?4:0));
 }
 assert(raster[282*480+361]==GRID_HIGHLIGHT); // disabled Next retains focus frame
 n=callbacks;track_start();cable_picker_lever(EVT_BUTTON_SINGLE_CLICK);track_stop();
 assert(!picker_rows&&!picker_footer&&callbacks==n&&ui_mode==UI_CABLE_PICKER);
 cable_picker_lever(EVT_DOWN); // Next -> Prev
 assert(breeze_plot_memory.cable_picker.focus==H4_CABLE_PAGE+1);
 for(int page=5;page>=0;--page){
  track_start();cable_picker_lever(EVT_BUTTON_SINGLE_CLICK);track_stop();
  assert(breeze_plot_memory.cable_picker.page==(unsigned)page&&breeze_plot_memory.cable_picker.focus==H4_CABLE_PAGE+1);
  assert(picker_rows==63&&picker_footer==(page==5?4:page==0?2:0));
 }
 n=callbacks;track_start();cable_picker_lever(EVT_BUTTON_SINGLE_CLICK);track_stop();
 assert(!picker_rows&&!picker_footer&&callbacks==n&&ui_mode==UI_CABLE_PICKER);
 cable_picker_lever(EVT_UP); // disabled Prev -> Next
 assert(breeze_plot_memory.cable_picker.focus==H4_CABLE_PAGE+2);
 cable_picker_touch(100,298);keypad_finish(K_CANCEL);
 open(UI_MENU,KM_CABLE_VF);fail_sd=true;ui_keypad_touch(420,170);assert(ui_mode==UI_CABLE_PICKER&&breeze_plot_memory.cable_picker.error);
 cable_picker_touch(100,298);assert(ui_mode==UI_KEYPAD);fail_sd=false;keypad_finish(K_CANCEL);
 open(UI_NORMAL,KM_SET_MIN);click_code(KP_1);click_code(KP_MINUS);click_code(KP_ENTER);assert(scale_calls==1 && !scale_upper && scale_commit && !strcmp(kp_buf,"-1"));
 open(UI_NORMAL,KM_SET_MAX);keypad_finish(K_CANCEL);assert(scale_calls==2 && scale_upper && !scale_commit);
 open(UI_MENU,KM_CABLE_LEN);for(int i=0;i<keypads->size;++i)assert(keypads->buttons[i].c!=KP_k&&keypads->buttons[i].c!=KP_m);
 ui_keypad_touch(420,175);ui_keypad_touch(420,230);assert(ui_mode==UI_KEYPAD&&!*kp_buf);
 n=callbacks;click_code(KP_1);click_code(KP_2);click_code(KP_PERIOD);click_code(KP_5);click_code(KP_X1);assert(ui_mode==UI_MENU&&callbacks==n+1&&!strcmp(kp_buf,"12.5"));
 printf("Keyboard navigation, geometry, clear/cancel, frequency units and filename tests passed; %d LCD transfers.\n",transfers);
}
'''
with tempfile.TemporaryDirectory(prefix="h4-keypad-") as temp:
    source=Path(temp)/"test.c"
    binary=Path(temp)/"test"
    source.write_text('#include <stdlib.h>\n#define CABLE_FIXTURE "'+str(root/'doc/cables.ini')+'"\n'+head+geometry+font+pretty+keydata+table+picker_stubs+funcs+tests)
    subprocess.run(shlex.split(os.environ.get("CC","cc"))+["-std=gnu11","-Wall","-Wextra","-Werror","-Wno-missing-braces","-Wno-unused-function","-no-pie","-fsanitize=address,undefined","-g","-I",str(root),str(source),"-o",str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
