"""Run the actual band storage functions with an in-memory FatFs adapter."""
from pathlib import Path
import os, shlex, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
ui=(root/'ui.c').read_text()
code=ui[ui.index('static bool band_create_defaults(void)'):ui.index('static bool band_auto_range(void)')]
head=r'''
#include <assert.h>
static unsigned warnings;
#define ui_message_box(...) (++warnings)
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "bands.h"
#define FREQUENCY_MIN 600u
#define FREQUENCY_MAX 2000000000u
static h4_band_t band_sd[H4_BAND_MAX];
static const h4_band_t *band_table;
static unsigned band_count;
static enum {BAND_DEFAULT,BAND_SD,BAND_INVALID} band_source;
typedef unsigned UINT;
typedef enum {FR_OK,FR_NO_FILE,FR_DISK_ERR,FR_EXIST,FR_DENIED} FRESULT;
enum {FA_OPEN_EXISTING=0,FA_READ=1,FA_WRITE=2,FA_CREATE_NEW=4};
static char file[4096],spi_buffer[128];
static size_t size,pos;
static bool exists,mounted,opened,writing;
static bool fail_mount,fail_read,fail_close,fail_write,fail_delete;
static unsigned deletes,creates;
static int fs_obj,vol_obj;
#define fs_file (&fs_obj)
#define fs_volume (&vol_obj)
static void lcd_bulk_finish(void){}
static FRESULT f_mount(void *v,const char *path,int opt){
 assert(!strcmp(path,"")); assert(!opened); (void)opt;
 mounted=v!=NULL&&!fail_mount;return v&&fail_mount?FR_DISK_ERR:FR_OK;
}
static FRESULT f_open(void *f,const char *path,unsigned flags){
 assert(mounted&&!opened&&f==fs_file&&!strcmp(path,"/Settings/bands.ini"));
 if(flags&FA_CREATE_NEW){if(exists)return FR_EXIST;exists=true;size=0;creates++;writing=true;}
 else {if(!exists)return FR_NO_FILE;writing=false;}
 opened=true;pos=0;return FR_OK;
}
static FRESULT f_read(void *f,void *buf,UINT len,UINT *n){
 assert(f==fs_file&&opened&&!writing);if(fail_read)return FR_DISK_ERR;
 *n=size-pos<len?size-pos:len;memcpy(buf,file+pos,*n);pos+=*n;return FR_OK;
}
static FRESULT f_write(void *f,const void *buf,UINT len,UINT *n){
 assert(f==fs_file&&opened&&writing&&pos+len<sizeof(file));
 if(fail_write){*n=0;return FR_OK;} /* disk full / short write */
 memcpy(file+pos,buf,len);pos+=len;size=pos;*n=len;file[size]=0;return FR_OK;
}
static FRESULT f_close(void *f){assert(f==fs_file&&opened);opened=false;return fail_close?FR_DISK_ERR:FR_OK;}
static FRESULT f_unlink(const char *path){assert(!opened&&mounted&&!strcmp(path,"/Settings/bands.ini"));if(fail_delete)return FR_DENIED;assert(exists);exists=false;size=0;deletes++;return FR_OK;}
static int plot_printf(char *s,int n,const char *fmt,...){va_list a;va_start(a,fmt);int rc=vsnprintf(s,n,fmt,a);va_end(a);assert(rc>=0&&rc<n);return rc;}
'''
main=r'''
static void put(const char *s){strcpy(file,s);size=strlen(s);exists=true;}
static void builtin(void){assert(band_table==h4_default_bands&&band_count==22);}
int main(void){
 fail_mount=true;band_reload();builtin();assert(!exists&&!creates&&!deletes&&!mounted);fail_mount=false;
 band_reload();builtin();assert(exists&&creates==1&&!deletes&&!mounted);
 char generated[4096];strcpy(generated,file);
 assert(!strncmp(file,H4_BAND_HEADER "\r\n",sizeof(H4_BAND_HEADER)+1));
 band_reload();assert(band_source==BAND_SD&&band_count==22&&creates==1);
 for(unsigned i=0;i<band_count;i++){
  const h4_band_t *a=&band_table[i],*b=&h4_default_bands[i];
  assert(!strcmp(a->name,b->name)&&a->start==b->start&&a->stop==b->stop&&a->quick==b->quick);
 }
 const char custom[]=H4_BAND_HEADER "\n\"Custom\",123000,456000,true\n";
 put(custom);band_reload();assert(band_source==BAND_SD&&band_count==1&&!strcmp(file,custom)&&!deletes);
 put("# Breeze bands v2\n\"Custom\",123000,456000,true\n");band_reload();builtin();assert(deletes==1&&creates==2&&!strcmp(generated,file));
 put("\"Old\",123000,456000,true\n");band_reload();builtin();assert(deletes==2&&creates==3&&!strcmp(generated,file));
 put(H4_BAND_HEADER "\n\"Bad\",456000,123000,true\n");band_reload();builtin();assert(deletes==3&&creates==4&&!strcmp(generated,file));
 put(H4_BAND_HEADER "\n");band_reload();builtin();assert(deletes==4&&creates==5&&!strcmp(generated,file));
 put(custom);fail_read=true;band_reload();builtin();assert(band_source==BAND_INVALID&&deletes==4&&!strcmp(file,custom));fail_read=false;
 fail_close=true;band_reload();builtin();assert(deletes==4&&!strcmp(file,custom));fail_close=false;
 put("bad");fail_delete=true;band_reload();builtin();assert(deletes==4&&!strcmp(file,"bad"));fail_delete=false;
 warnings=0;fail_write=true;band_reload();assert(warnings==1);builtin();assert(!exists&&band_source==BAND_INVALID&&deletes==6&&creates==6);fail_write=false;
 band_reload();builtin();assert(exists&&creates==7&&!strcmp(generated,file));
 puts("Band SD storage: missing, valid custom, version mismatch, malformed, no card, I/O errors, short write: PASS");
}
'''
with tempfile.TemporaryDirectory(prefix='breeze-band-storage-') as tmp:
    c=Path(tmp)/'test.c'; exe=Path(tmp)/'test'
    c.write_text(head+code+main)
    subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-pie','-no-pie','-g','-I',str(root),str(c),str(root/'bands.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
