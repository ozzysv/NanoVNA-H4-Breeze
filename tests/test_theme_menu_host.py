#!/usr/bin/env python3
"""Exercise the actual Theme menu and SD transaction with fake FatFs.
Host tests do not model MCU stack, LCD timing or physical SD failures.
"""
from pathlib import Path
import os, shlex, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
ui=(root/'ui.c').read_text()
a=ui.index('#include "breeze_theme_io.h"'); b=ui.index('\n#endif\n\nvoid ui_init()',a)
head=r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "breeze_theme_io.h"
#define RGB565(r,g,b) ((((g)&0x1c)<<11)|(((b)&0xf8)<<5)|((r)&0xf8)|(((g)&0xe0)>>5))
#define H4_UI_CCM_ZERO
static breeze_theme_t breeze_theme=BREEZE_THEME_DEFAULT;
typedef unsigned UINT;
typedef int FRESULT;
enum {FR_OK,FR_NO_FILE,FR_NOT_READY,FR_DISK_ERR,FR_EXIST};
enum {FA_OPEN_EXISTING=0,FA_READ=1,FA_WRITE=2,FA_CREATE_NEW=4};
typedef struct {int slot;unsigned pos;bool open,write;char sector[512];} FIL;
typedef struct {char sector[512];} FATFS;
static union {uint64_t align;unsigned char bytes[4096];} scratch;
#define spi_buffer scratch.bytes
#define fs_volume ((FATFS *)(spi_buffer+sizeof(spi_buffer)-sizeof(FATFS)))
#define fs_file ((FIL *)((unsigned char *)fs_volume-sizeof(FIL)))
static struct {bool exists;unsigned len;char data[70000];} files[3];
static const char *paths[]={"/Settings/themes.ini","/Settings/themes.tmp","/Settings/themes.bak"};
static bool mounted,available=true,usb,fail_write,fail_read,fail_close;
static unsigned writes,renames,fail_rename_mask,errors,redraws,read_cap=128;
static bool breeze_usb_storage_active(void){return usb;}
static void lcd_bulk_finish(void){assert(!mounted);}
static int slot(const char *p){for(int i=0;i<3;i++)if(!strcmp(p,paths[i]))return i;assert(0);return -1;}
static FRESULT f_mount(void *v,const char *p,int n){(void)p;(void)n;assert(!usb);mounted=v&&available;return v&&!available?FR_NOT_READY:FR_OK;}
static FRESULT f_open(FIL *f,const char *p,int flags){assert(mounted);int i=slot(p);if(flags&FA_CREATE_NEW){if(files[i].exists)return FR_EXIST;files[i].exists=true;files[i].len=0;}else if(!files[i].exists)return FR_NO_FILE;*f=(FIL){.slot=i,.open=true,.write=(flags&FA_WRITE)!=0};return FR_OK;}
static FRESULT f_read(FIL *f,void *buf,unsigned n,UINT *got){assert(mounted&&f->open&&!f->write);if(fail_read)return FR_DISK_ERR;if(n>read_cap)n=read_cap;if(n>files[f->slot].len-f->pos)n=files[f->slot].len-f->pos;memcpy(buf,files[f->slot].data+f->pos,n);f->pos+=n;*got=n;return FR_OK;}
static FRESULT f_lseek(FIL *f,unsigned off){assert(mounted&&f->open);f->pos=off;return FR_OK;}
static FRESULT f_write(FIL *f,const void *buf,unsigned n,UINT *got){assert(mounted&&f->open&&f->write);++writes;if(fail_write){*got=0;return FR_DISK_ERR;}assert(f->pos+n<sizeof(files[0].data));memcpy(files[f->slot].data+f->pos,buf,n);f->pos+=n;files[f->slot].len=f->pos;*got=n;return FR_OK;}
static FRESULT f_close(FIL *f){assert(f->open);f->open=false;return fail_close?FR_DISK_ERR:FR_OK;}
static FRESULT f_stat(const char *p,void *info){(void)info;assert(mounted);return files[slot(p)].exists?FR_OK:FR_NO_FILE;}
static FRESULT f_rename(const char *a,const char *b){assert(mounted);++renames;if(fail_rename_mask&(1u<<(renames-1)))return FR_DISK_ERR;int i=slot(a),j=slot(b);if(!files[i].exists)return FR_NO_FILE;if(files[j].exists)return FR_EXIST;files[j]=files[i];files[i].exists=false;return FR_OK;}
static FRESULT f_unlink(const char *p){assert(mounted);files[slot(p)].exists=false;return FR_OK;}
#define UI_FUNCTION_CALLBACK(n) void n(uint16_t data)
#define UI_FUNCTION_ADV_CALLBACK(n) void n(uint16_t data,button_t *b)
#define BUTTON_ICON_NONE -1
#define MT_ADV_CALLBACK 1
#define MT_CALLBACK 2
#define MT_NEXT 3
typedef struct {char label[32];int icon;} button_t;
typedef struct {uint8_t type,data;const char *label;const void *reference;} menuitem_t;
static bool profi_active;
static unsigned level;
static void menu_push_submenu(const menuitem_t *m){assert(m);++level;}
static void menu_move_back(bool leave){assert(!leave&&level);--level;}
static void menu_invalidate_display(void){assert(!mounted);++redraws;}
static void ui_message_box(const char *a,const char *b,unsigned n){assert(!mounted&&a&&b&&n);++errors;}
'''
geometry=ui[ui.index('#define SUB_X 7'):ui.index('static const char *sub_title(void)')]
geometry_head=r'''
#define LCD_WIDTH 480
static const menuitem_t menu_band_range[1],menu_reset_settings[1],menu_reset_cal[1],menu_reset_adv[1],menu_reset_profiles[1],menu_reset_factory[1],menu_swr[1],menu_response[1],menu_config[1];
static const menuitem_t menu_mode_cable_actions[1],menu_mode_tdr_actions[1],menu_mode_cable[1],menu_mode_loss_actions[1],menu_loss_length[1];
static const menuitem_t *menu_stack[1]={menu_theme};
static const menuitem_t menu_grid_sweep[1],menu_cal[1],menu_load_calibration[1];
static unsigned menu_current_level;
'''
main=r'''
static const char original[]="# Breeze themes v1\r\n; keep this comment\r\n[settings]\r\nactive=Breeze\r\ncustom_key=keep\r\n[Breeze]\r\ntrace_1=#F8D348\r\n[Night]\ntrace_1=#FF6347\n[Day]\nbackground=#FFFFFF\n[Phosphor]\n[Amber]\n[Custom A]\ntrace_1=#123456";
static void set_file(const char *text){files[0].exists=true;files[0].len=strlen(text);memcpy(files[0].data,text,files[0].len);}
static bool file_equals(int i,const char *s){return files[i].exists&&files[i].len==strlen(s)&&!memcmp(files[i].data,s,strlen(s));}
static void reset(const char *text){assert(!mounted);memset(files,0,sizeof(files));if(text)set_file(text);available=true;usb=false;fail_write=fail_read=fail_close=false;writes=renames=errors=redraws=fail_rename_mask=level=0;theme_editing=false;theme_disk_load();}
static void select_night(void){menu_theme_open_cb(0);assert(level==1&&theme_editing&&theme_page.total==6);menu_theme_item_acb(1,NULL);assert(!strcmp(theme_preview_name,"Night")&&breeze_theme.trace_1==RGB565(255,99,71));}
int main(void){
 // Geometry is extracted from ui.c, not a separately drawn mock.
 for(int i=0;i<8;++i){sub_rect_t r=sub_rect(i,8);assert(r.x>=0&&r.y>=36&&r.x+r.w<=480&&r.y+r.h<=320);assert(sub_hit_test(r.x+r.w/2,r.y+r.h/2,8)==i);for(int j=0;j<i;++j){sub_rect_t a=sub_rect(j,8);assert(r.x>=a.x+a.w||a.x>=r.x+r.w||r.y>=a.y+a.h||a.y>=r.y+r.h);}}
 assert(sub_hit_test(110,236,8)==4 && sub_hit_test(360,236,8)==5);
 assert(sub_hit_test(110,280,8)==6 && sub_hit_test(360,280,8)==7);
 assert(sub_hit_test(240,236,8)<0 && sub_hit_test(110,212,8)<0);
 menu_stack[0]=menu_config;assert(sub_hit_test(100,280,12)==11&&sub_hit_test(240,280,12)==9&&sub_hit_test(400,280,12)==10);menu_stack[0]=menu_theme;
 reset(original);assert(!strcmp(theme_active_name,"Breeze"));
 select_night();assert(theme_tile_state(&menu_theme[1])==2&&theme_tile_state(&menu_theme[0])==1&&!writes&&file_equals(0,original));
 button_t b={0};menu_theme_item_acb(1,&b);assert(!strcmp(b.label,"Night")&&b.icon==BUTTON_ICON_NONE);
 menu_theme_action_cb(THEME_NEXT);assert(theme_page_index==1&&!strcmp(theme_page.names[0],"Amber")&&!strcmp(theme_page.names[1],"Custom A")&&!theme_page.names[2][0]);
 menu_theme_action_cb(THEME_PREV);assert(theme_page_index==0);menu_theme_action_cb(THEME_NEXT);
 menu_theme_item_acb(1,NULL);assert(breeze_theme.trace_1==RGB565(18,52,86));
 menu_theme_action_cb(THEME_BACK);assert(!theme_editing&&!level&&!writes&&file_equals(0,original)&&breeze_theme.trace_1==RGB565(248,211,72));
 char expected[sizeof(original)+10];const char *a=strstr(original,"active=Breeze");unsigned prefix=(unsigned)(a-original);memcpy(expected,original,prefix);strcpy(expected+prefix,"active=Night");strcat(expected,a+strlen("active=Breeze"));
 for(unsigned cap=1;cap<=128;++cap){read_cap=cap;reset(original);select_night();menu_theme_action_cb(THEME_APPLY);assert(!level&&!theme_editing&&!strcmp(theme_active_name,"Night")&&file_equals(0,expected)&&!files[1].exists&&!files[2].exists);theme_disk_load();assert(!strcmp(theme_active_name,"Night"));}
 read_cap=128;
 // A failed preview, write, close, rename or rollback must not discard the original.
 reset(original);menu_theme_open_cb(0);fail_read=true;menu_theme_item_acb(1,NULL);assert(errors==1&&!strcmp(theme_preview_name,"Breeze"));fail_read=false;menu_theme_action_cb(THEME_BACK);
 reset(original);select_night();fail_write=true;menu_theme_action_cb(THEME_APPLY);assert(errors&&theme_editing&&file_equals(0,original)&&!files[1].exists);fail_write=false;menu_theme_action_cb(THEME_BACK);
 reset(original);select_night();fail_close=true;menu_theme_action_cb(THEME_APPLY);assert(theme_editing&&file_equals(0,original));fail_close=false;menu_theme_action_cb(THEME_BACK);
 const unsigned masks[]={1,2,6};
 for(unsigned k=0;k<3;++k){unsigned mask=masks[k]; // first rename, second rename, rollback
   reset(original);select_night();fail_rename_mask=mask;menu_theme_action_cb(THEME_APPLY);assert(theme_editing&&errors);
   if(mask==6){assert(!files[0].exists&&file_equals(2,original));fail_rename_mask=0;theme_disk_load();assert(file_equals(0,original)&&!files[2].exists);}
   else assert(file_equals(0,original));
   menu_theme_action_cb(THEME_BACK);
 }
 reset(original);select_night();files[2]=files[0];menu_theme_action_cb(THEME_APPLY);assert(theme_editing&&file_equals(2,original)&&file_equals(0,original));menu_theme_action_cb(THEME_BACK);
 reset(original);select_night();available=false;menu_theme_action_cb(THEME_APPLY);assert(theme_editing&&file_equals(0,original));menu_theme_action_cb(THEME_BACK);available=true;
 reset(original);select_night();usb=true;menu_theme_action_cb(THEME_APPLY);assert(theme_editing&&!writes);theme_menu_cancel();assert(!theme_editing&&breeze_theme.trace_1==RGB565(248,211,72));usb=false;level=0;
 reset(original);menu_theme_open_cb(0);menu_theme_action_cb(THEME_APPLY);assert(!writes&&!renames&&!level);
 reset(original);menu_theme_open_cb(0);set_file(expected);menu_theme_action_cb(THEME_BACK);menu_theme_open_cb(0);menu_theme_item_acb(1,NULL);assert(!strcmp(theme_preview_name,"Night"));menu_theme_action_cb(THEME_APPLY);assert(!writes&&!renames&&!level&&!strcmp(theme_active_name,"Night"));
 reset(original);select_night();set_file("# Breeze themes v1\n[settings]\nactive=Breeze\n[Breeze]\n[Night]\ntrace_1=#987654\n");menu_theme_action_cb(THEME_APPLY);assert(theme_editing&&!writes&&!renames);menu_theme_action_cb(THEME_BACK);
 // INI with no active line or no settings section is accepted by the loader;
 // saving adds active= without discarding any sections/comments.
 const char *variants[]={"# Breeze themes v1\n[settings]\n; comment\n[Breeze]\n[Night]\ntrace_1=#FF6347", "# Breeze themes v1\n[Breeze]\n[Night]\ntrace_1=#FF6347"};
 for(unsigned i=0;i<2;++i){reset(variants[i]);menu_theme_open_cb(0);menu_theme_item_acb(1,NULL);menu_theme_action_cb(THEME_APPLY);assert(!level&&!errors);theme_disk_load();assert(!strcmp(theme_active_name,"Night"));}
 puts("Theme menu: pagination / preview / cancel / apply / reopen / exact non-active bytes / chunk boundaries / stale file / write-close-rename failures / backup recovery / MSC: PASS");
 return 0;
}
'''
# menu code uses the real production adapter and menu definitions.
with tempfile.TemporaryDirectory() as d:
    d=Path(d); src=d/'test.c'; exe=d/'test'
    src.write_text(head+ui[a:b]+'\n#include "breeze_theme_menu.inc"\n'+geometry_head+geometry+main)
    subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-no-pie','-g','-I',str(root),str(src),str(root/'breeze_theme_io.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
