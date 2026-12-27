#!/usr/bin/env python3
"""Compile the real parser and the UI FatFs adapter against a fake card.
No physical SD driver or ARM timing is emulated.
"""
from pathlib import Path
import configparser
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
ini_text = (root / 'doc/themes.ini').read_text()
ini = configparser.ConfigParser(interpolation=None)
ini.read_string(ini_text)
ui = (root / 'ui.c').read_text()
a = ui.index('#include "breeze_theme_io.h"')
b = ui.index('\n#endif\n\nvoid ui_init()', a)
adapter = ui[a:b]
assert ui.index('theme_disk_load();', b) < ui.index('breeze_show_launcher();', b)

head = r'''
#include <assert.h>
static unsigned warnings;
#define ui_message_box(...) (++warnings)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "breeze_theme_io.h"
#define RGB565(r,g,b) ((((g)&0x1c)<<11)|(((b)&0xf8)<<5)|((r)&0xf8)|(((g)&0xe0)>>5))
#define H4_UI_CCM_ZERO
static breeze_theme_t breeze_theme=BREEZE_THEME_DEFAULT;
typedef unsigned UINT;
typedef int FRESULT;
enum {FR_OK,FR_NO_FILE,FR_NOT_READY,FR_DISK_ERR,FR_EXIST};
enum {FA_OPEN_EXISTING=0,FA_READ=1,FA_WRITE=2,FA_CREATE_NEW=4};
static int volume,file;
#define fs_volume (&volume)
#define fs_file (&file)
static uint16_t spi_buffer[2048];
static char card[70000];
static unsigned len,pos,mounts,unmounts,opens,reads,writes,deletes,closes,rewinds;
static bool exists,available,usb,mounted,opened,writing,read_error,close_error,seek_error,write_error,open_error;
static unsigned fail_at,read_cap;
static bool breeze_usb_storage_active(void){return usb;}
static void lcd_bulk_finish(void){assert(!mounted);}
static FRESULT f_mount(void *v,const char *path,int now){(void)path;(void)now;assert(!usb);if(v){++mounts;mounted=available;return available?FR_OK:FR_NOT_READY;}assert(!opened);mounted=false;++unmounts;return FR_OK;}
static FRESULT f_open(void *f,const char *path,int flags){(void)f;assert(mounted&&!opened&&!strcmp(path,"/Settings/themes.ini"));++opens;if(open_error)return FR_DISK_ERR;if(flags&FA_CREATE_NEW){if(exists)return FR_EXIST;exists=true;len=0;writing=true;}else{if(!exists)return FR_NO_FILE;writing=false;}pos=0;opened=true;return FR_OK;}
static FRESULT f_read(void *f,void *buf,unsigned n,UINT *got){(void)f;assert(opened&&!writing);++reads;if(read_error&&pos>=fail_at)return FR_DISK_ERR;if(n>read_cap)n=read_cap;if(n>len-pos)n=len-pos;memcpy(buf,card+pos,n);pos+=n;*got=n;return FR_OK;}
static FRESULT f_lseek(void *f,unsigned off){(void)f;assert(opened&&!writing&&off==0);++rewinds;if(seek_error)return FR_DISK_ERR;pos=off;return FR_OK;}
static FRESULT f_write(void *f,const void *buf,unsigned n,UINT *got){(void)f;assert(opened&&writing&&pos+n<sizeof(card));++writes;if(write_error){*got=n? n-1:0;return FR_OK;}memcpy(card+pos,buf,n);pos+=n;len=pos;*got=n;return FR_OK;}
static FRESULT f_close(void *f){(void)f;assert(opened);++closes;opened=false;return close_error?FR_DISK_ERR:FR_OK;}
static FRESULT f_stat(const char *p,void *info){(void)info;assert(!strcmp(p,"/Settings/themes.bak"));return FR_NO_FILE;}
static FRESULT f_rename(const char *a,const char *b){(void)a;(void)b;assert(0);return FR_DISK_ERR;}
static FRESULT f_unlink(const char *p){assert(mounted&&!opened&&!strcmp(p,"/Settings/themes.ini"));++deletes;exists=false;len=0;return FR_OK;}
static void reset_card(const char *s){assert(!mounted&&!opened);available=true;usb=false;exists=s!=NULL;len=s?strlen(s):0;if(s)memcpy(card,s,len);pos=mounts=unmounts=opens=reads=writes=deletes=closes=rewinds=0;read_error=close_error=seek_error=write_error=open_error=false;fail_at=0;read_cap=128;}
static void check_default(void){const breeze_theme_t p=BREEZE_THEME_DEFAULT;
#define CHECK(n,r,g,b) assert(breeze_theme.n==p.n);
 BREEZE_THEME_COLORS(CHECK)
#undef CHECK
 assert(breeze_theme.overlay_opacity==70&&!strcmp(theme_active_name,"Breeze"));
}
'''
# check_default needs theme_active_name declared by the real adapter.
head, default_check = head.split('static void check_default',1)
source = head + adapter + '\nstatic void check_default' + default_check
source += r'''
static void check_preserved(const char *s){assert(exists&&len==strlen(s)&&!memcmp(card,s,len)&&!deletes&&!writes);assert(!mounted&&!opened&&mounts==unmounts);}
static void check_palette(const char *path,const char *name){FILE *f=fopen(path,"rb");assert(f);reset_card(NULL);exists=true;len=fread(card,1,sizeof(card),f);assert(feof(f));fclose(f);theme_disk_load();assert(!strcmp(theme_active_name,name)&&!deletes&&!writes&&rewinds==1);}
int main(int argc,char **argv){assert(argc==6);
'''
for i, section in enumerate((s for s in ini.sections() if s != 'settings'), 1):
    source += f' check_palette(argv[{i}],"{section}");\n'
    for key, value in ini[section].items():
        expected = value if key == 'overlay_opacity' else 'RGB565(%d,%d,%d)' % tuple(bytes.fromhex(value[1:]))
        source += f' assert(breeze_theme.{key}=={expected});\n'
source += r'''
 const char *partial="\xef\xbb\xbf# Breeze themes v1\r\n; comment\r\n[Custom 1]\r\n trace_1 = #aBcDeF\r\nunknown = future value\r\noverlay_opacity=0\r\n[settings]\r\nACTIVE=Custom 1";
 for(unsigned cap=1;cap<=128;++cap){reset_card(partial);read_cap=cap;theme_disk_load();assert(!strcmp(theme_active_name,"Custom 1")&&breeze_theme.trace_1==RGB565(171,205,239)&&breeze_theme.overlay_opacity==0&&breeze_theme.background==RGB565(12,19,29));check_preserved(partial);}
 const char *bad[]={"", "not a header\n", "# Breeze themes v1\n[settings]\nactive=Night\n[Night]\ntrace_1=#123456\nbackground=#GG0000", "# Breeze themes v1\n[settings]\nactive=Night\n[Night]\noverlay_opacity=101", "# Breeze themes v1\n[settings]\nactive=Missing\n[Breeze]\ntrace_1=#111111", "# Breeze themes v1\n[settings]\nactive=Night\n[Night]\ntrace_1=#12345", "# Breeze themes v1\n[settings]\nactive=Night\n[Night]\ntrace_1=#123456\n[Night]\ntrace_2=#123456", "# Breeze themes v1\n[settings]\nactive=Name too long for the twenty three byte limit\n[Breeze]\n"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);++i){reset_card(bad[i]);theme_disk_load();check_default();check_preserved(bad[i]);}
 const char *old="# Breeze themes v2\r\n[Old]\ncolor=#123456\n";
 reset_card(old);theme_disk_load();check_default();assert(deletes==1&&writes>0&&exists&&!mounted&&!opened);assert(!memcmp(card,BREEZE_THEME_HEADER,strlen(BREEZE_THEME_HEADER)));writes=deletes=0;theme_disk_load();check_default();assert(!writes&&!deletes);
 reset_card(NULL);theme_disk_load();check_default();assert(exists&&writes>0&&!deletes);writes=0;theme_disk_load();check_default();assert(!writes&&!deletes);
 reset_card(NULL);available=false;theme_disk_load();check_default();assert(!opens&&!writes&&!deletes&&mounts==unmounts);
 reset_card(partial);usb=true;breeze_theme.trace_1=123;theme_disk_load();assert(breeze_theme.trace_1==123&&!mounts&&!opens&&!reads&&!writes&&!deletes);
 reset_card(old);read_error=true;read_cap=4;fail_at=24;theme_disk_load();check_default();check_preserved(old);
 reset_card(old);close_error=true;theme_disk_load();check_default();check_preserved(old);
 reset_card(partial);seek_error=true;theme_disk_load();check_default();check_preserved(partial);
 reset_card(partial);close_error=true;theme_disk_load();check_default();check_preserved(partial);
 reset_card(partial);open_error=true;theme_disk_load();check_default();check_preserved(partial);
 reset_card(NULL);write_error=true;warnings=0;theme_disk_load();assert(warnings==1);check_default();assert(!exists&&deletes==1&&!opened&&!mounted);
 reset_card(partial);memset(card+len,'x',500);len+=500;theme_disk_load();check_default();assert(!deletes&&!writes);
 reset_card(partial);card[30]=0;theme_disk_load();check_default();assert(!deletes&&!writes);
 reset_card(partial);memset(card+len,'x',66000-len);len=66000;theme_disk_load();check_default();assert(!deletes&&!writes);
 puts("Theme SD: five exact palettes / partial defaults / BOM-CRLF / chunks 1-128 / missing-version recovery / malformed-file preservation / I/O failures / USB guard: PASS");
 return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    files = []
    for section in ini.sections():
        if section == 'settings':
            continue
        p = tmp / f'{section}.ini'
        p.write_text(ini_text.replace('active=Breeze', f'active={section}',1), encoding='utf-8')
        files.append(str(p))
    src = tmp/'test.c'
    src.write_text(source)
    exe = tmp/'test'
    subprocess.run(shlex.split(os.environ.get('CC','cc')) + ['-std=c11','-Wall','-Wextra','-Werror','-I',str(root),str(src),str(root/'breeze_theme_io.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe),*files],check=True)
