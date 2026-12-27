"""Compile the actual calibration picker against mock FatFs and real file layout."""
from pathlib import Path
import os, re, shlex, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
h=(root/'nanovna.h').read_text(); storage=(root/'data_storage.c').read_text()
def part(s,a,b):
    start=s.index(a); return s[start:s.index(b,start)]
head='''#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
typedef uint32_t freq_t;
'''
for name in ['SWEEP_POINTS_MAX','CAL_TYPE_COUNT','MAX_PALETTE','PROPERTIES_MAGIC']:
    head+=re.search(r'^#define '+name+r'\s+.*$',h,re.M).group()+'\n'
head+='\n'.join(re.findall(r'^#define CALSTAT_.*$',h,re.M))+'\n'
head+=part(h,'#define STORED_TRACES','void set_trace_type(')
head+='static inline uint32_t __ROR(uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));}\n'
head+=part(storage,'uint32_t caldata_checksum_update(', '\nstatic uint32_t checksum(')
test=r'''
#include <strings.h>
#define H4_UI_CCM_ZERO
#define FF_LFN_BUF 32
#define SAVEAREA_MAX 7
#define FREQUENCY_MIN 600u
#define FREQUENCY_MAX 2000000000u
#define FA_READ 1
#define AM_DIR 16
#define NO_SAVE_SLOT 255
#define ST_START 0
#define ST_STOP 1
#define REDRAW_CAL_STATUS 1
#define REDRAW_PLOT 2
#define SWEEP_ONCE 4
typedef unsigned UINT;
typedef enum {FR_OK,FR_DISK_ERR,FR_NO_FILE} FRESULT;
typedef struct {int unused;} FATFS,FIL;
typedef struct {unsigned index;} DIR;
typedef struct {unsigned fsize;unsigned fattrib;char fname[FF_LFN_BUF+1];} FILINFO;
static FATFS volume;static FIL file;
#define fs_volume (&volume)
#define fs_file (&file)
static uint32_t spi_buffer[1024];
properties_t current_props;static properties_t files[16],snapshot;
#define cal_frequency0 current_props._cal_frequency0
#define cal_frequency1 current_props._cal_frequency1
#define cal_sweep_points current_props._cal_sweep_points
#define cal_power current_props._cal_power
#define cal_status current_props._cal_status
static unsigned lastsaveid,sweep_mode,redraws,updates,position,bytes;
static int active=-1;
static bool mounted,usb,no_card,dir_error,short_coeff,enhanced;
static const char *names[]={"notes.txt","A.CAL","B.cal","wrong-size.cal","C.CaL","D.CAL","broken.cal","E.CAL","F.CAL","subdir.cal","G.CAL","H.CAL","I.CAL","J.CAL","K.CAL","L.CAL"};
static unsigned entries=10;
static unsigned sizes[16],attrs[16];
static bool breeze_usb_storage_active(void){return usb;}
static void lcd_bulk_finish(void){assert(!mounted);}
static FRESULT f_mount(FATFS *obj,const char *p,int n){(void)p;(void)n;assert(active<0);mounted=obj!=NULL;return obj&&no_card?FR_DISK_ERR:FR_OK;}
static FRESULT f_opendir(DIR *d,const char *p){assert(!strcmp(p,"/Calibration"));assert(mounted);d->index=0;return FR_OK;}
static FRESULT f_readdir(DIR *d,FILINFO *i){assert(mounted&&active<0);if(dir_error)return FR_DISK_ERR;if(d->index>=entries){i->fname[0]=0;return FR_OK;}unsigned k=d->index++;strcpy(i->fname,names[k]);i->fsize=sizes[k];i->fattrib=attrs[k];return FR_OK;}
static FRESULT f_closedir(DIR *d){(void)d;assert(active<0);return FR_OK;}
static FRESULT f_open(FIL *f,const char *p,int flags){(void)f;assert(mounted&&active<0&&flags==FA_READ);assert(!strncmp(p,"/Calibration/",13));p+=13;for(unsigned i=0;i<entries;++i)if(!strcasecmp(p,names[i])){active=i;position=0;return FR_OK;}return FR_NO_FILE;}
static FRESULT f_close(FIL *f){(void)f;assert(active>=0);active=-1;return FR_OK;}
static unsigned f_size(FIL *f){(void)f;assert(active>=0);return sizes[active];}
static FRESULT f_read(FIL *f,void *dst,unsigned n,unsigned *got){(void)f;assert(active>=0&&position+n<=sizes[active]);if(short_coeff&&dst==current_props._cal_data)--n;memcpy(dst,(char*)&files[active]+position,n);position+=n;*got=n;bytes+=n;return FR_OK;}
static FRESULT f_lseek(FIL *f,unsigned off){(void)f;assert(active>=0&&off<=sizes[active]);position=off;return FR_OK;}
static void request_to_redraw(unsigned mask){redraws|=mask;}
static uint32_t get_sweep_frequency(unsigned t){return t==ST_START?current_props._frequency0:current_props._frequency1;}
static void breeze_apply_global_enhanced(void){cal_status=(cal_status&~CALSTAT_ENHANCED_RESPONSE)|(enhanced?CALSTAT_ENHANCED_RESPONSE:0);}
static char cal_source_name[FF_LFN_BUF+1];
static void ui_calibration_source_clear(void){cal_source_name[0]=0;}
static int load_properties(unsigned id){assert(!mounted&&id==NO_SAVE_SLOT);lastsaveid=id;ui_calibration_source_clear();++updates;return 0;}
#include "breeze_calibration_picker.inc"
#define UI_FUNCTION_CALLBACK(name) void name(uint16_t data)
#define MT_CALLBACK 1
#define MT_NEXT 0
typedef struct {int type;unsigned data;const char *name;void (*reference)(uint16_t);} menuitem_t;
static int selection,backs;
static void menu_back_cb(uint16_t d){(void)d;}
static void cal_slot_bind(unsigned id){lastsaveid=id;ui_calibration_source_clear();}
static bool osl;
static bool breeze_osl(void){return osl;}
/* sync implementation */
static void menu_move_back(bool leave){assert(!leave);++backs;}
#define menu_push_submenu(m) ((void)(m))
#define ui_message_box(...) ((void)0)
#define menu_invalidate_display() ((void)0)
/* picker callbacks */
static void seal(unsigned i){files[i].checksum=caldata_checksum_update(0,&files[i],offsetof(properties_t,checksum));}
static void fixture(void){
    for(unsigned i=0;i<entries;++i){properties_t *p=&files[i];memset(p,0,sizeof *p);p->magic=PROPERTIES_MAGIC;
      p->_cal_frequency0=50000+i*10000;p->_cal_frequency1=900000000-i*1000000;p->_cal_sweep_points=401;p->_cal_power=2;p->_cal_load_r=50;
      p->_cal_status=CALSTAT_APPLY|CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_ED|CALSTAT_EX;
      p->_frequency0=600;p->_frequency1=12345;p->_sweep_points=301;p->_power=3;
      p->_cal_data[4][400][1]=(float)i+1;seal(i);sizes[i]=sizeof *p;
    }
    sizes[3]--;files[6].magic=0;attrs[9]=AM_DIR;
    current_props._frequency0=1000000;current_props._frequency1=30000000;current_props._power=2;current_props._sweep_points=101;
    current_props._mode=0x5a5a;current_props._portz=75;lastsaveid=1;enhanced=true;
}
int main(void){
    assert(!cal_pick_load("../A.CAL")&&!cal_pick_load("x\\A.CAL"));
    fixture();snapshot=current_props;cal_pick_scan();
    assert(!mounted&&active<0&&cal_pick.count==6&&cal_pick.more&&!cal_pick.error);
    for(unsigned i=0;i<6;i++)assert(cal_pick.row[i].name[1]==(char)('0'+i)&&!cal_pick.row[i].start);
    assert(!bytes&&!memcmp(&current_props,&snapshot,sizeof snapshot));
    assert(cal_pick_load("A.CAL")&&updates==1&&lastsaveid==NO_SAVE_SLOT&&sweep_mode==SWEEP_ONCE);
    assert(!strcmp(cal_source_name,"A.CAL"));
    assert(current_props._frequency0==snapshot._frequency0&&current_props._frequency1==snapshot._frequency1&&current_props._sweep_points==101&&current_props._power==2&&current_props._mode==0x5a5a&&current_props._portz==75);
    assert(cal_frequency0==files[1]._cal_frequency0&&cal_frequency1==files[1]._cal_frequency1&&cal_sweep_points==401&&cal_power==2&&current_props._cal_data[4][400][1]==2&&(cal_status&CALSTAT_APPLY)&&(cal_status&CALSTAT_ENHANCED_RESPONSE));
    files[2]._cal_power=3;seal(2);assert(cal_pick_load("B.cal")&&!(cal_status&CALSTAT_APPLY)&&(cal_status&CALSTAT_ENHANCED_RESPONSE)&&current_props._power==2);
    assert(!strcmp(cal_source_name,"B.cal"));
    snapshot=current_props;files[4]._cal_data[4][400][1]+=1;assert(!cal_pick_load("C.CaL")&&!memcmp(&current_props,&snapshot,sizeof snapshot));
    assert(!cal_pick_load("wrong-size.cal")&&!cal_pick_load("broken.cal")&&!cal_pick_load("missing.cal"));
    assert(!memcmp(&current_props,&snapshot,sizeof snapshot));
    assert(!strcmp(cal_source_name,"B.cal"));
    short_coeff=true;assert(!cal_pick_load("D.CAL")&&!(cal_status&CALSTAT_APPLY)&&lastsaveid==NO_SAVE_SLOT&&redraws);short_coeff=false;assert(!cal_source_name[0]);
    no_card=true;cal_pick_open();assert(selection==6&&cal_pick.more&&cal_pick.count==6);
    cal_pick_action_cb(7);assert(cal_pick.count==1&&!cal_pick.more&&!strcmp(cal_pick.row[0].name,"C6.cal"));
    assert(cal_pick_disabled(menu_load_calibration));no_card=false;
    dir_error=true;cal_pick_scan();assert(cal_pick.error&&cal_pick.count==1&&!mounted);dir_error=false;
    usb=true;cal_pick_scan();assert(cal_pick.error&&!mounted&&!cal_pick_load("A.CAL"));usb=false;
    cal_pick_scan();assert(cal_pick.count==6&&cal_pick.more);
    assert(!strcmp(cal_pick.row[1].name,"A.CAL")&&!strcmp(cal_pick.row[3].name,"C.CaL"));
    assert(cal_pick.row[1].start==60000&&cal_pick.row[1].stop==899000000);
    cal_pick_action_cb(7);assert(cal_pick.count==1&&!strcmp(cal_pick.row[0].name,"F.CAL"));
    entries=16;names[0]="c6.CAL";names[8]="C2.cal";fixture();cal_pick_open();
    assert(cal_kind(cal_pick.row[2].terms)==2);
    assert(cal_kind(CALSTAT_ED|CALSTAT_ES|CALSTAT_ER)==1);
    assert(!cal_kind(CALSTAT_ED|CALSTAT_ES|CALSTAT_ER|CALSTAT_ET));
    assert(selection==2&&!cal_pick_disabled(menu_load_calibration+2));
    snapshot=current_props;unsigned n=updates;
    cal_pick_action_cb(1);assert(!backs&&updates==n&&!memcmp(&snapshot,&current_props,sizeof snapshot));
    cal_pick_action_cb(2);assert(backs==1&&lastsaveid==2);
    selection=8;cal_pick_action_cb(7);
    assert(cal_pick.page==1&&cal_pick.count==6&&cal_pick.more);
    assert(!strcmp(cal_pick.row[0].name,"C6.cal")&&!strcmp(cal_pick.row[1].name,"A.CAL"));
    cal_pick_action_cb(0);assert(backs==2&&lastsaveid==6);
    cal_pick_action_cb(1);assert(backs==3&&!strcmp(cal_source_name,"A.CAL"));
    cal_pick_action_cb(7);assert(selection==0&&cal_pick.page==2&&cal_pick.count==6&&!cal_pick.more);
    assert(!strcmp(cal_pick.row[0].name,"G.CAL")&&!strcmp(cal_pick.row[5].name,"L.CAL"));
    cal_pick_action_cb(6);cal_pick_action_cb(6);assert(!cal_pick.page&&cal_pick.count==6);
    entries=0;cal_pick_open();cal_pick_action_cb(7);
    assert(cal_pick.count==1&&!cal_pick.row[0].start&&!cal_pick.more);
    // Check correction immediately on return, without reopening the mode.
    entries=16;fixture();cal_pick_open();int before=backs;
    files[8]._cal_status=CALSTAT_ED|CALSTAT_ES|CALSTAT_ER;seal(8);
    osl=false;cal_pick_action_cb(2);assert(backs==before+1 && !(cal_status&CALSTAT_APPLY));
    osl=true;cal_pick_action_cb(2);assert(backs==before+2 && (cal_status&CALSTAT_APPLY));
    current_props._frequency0=50000;cal_pick_action_cb(2);assert(!(cal_status&CALSTAT_APPLY));
    current_props._frequency0=1000000;current_props._power=3;
    cal_pick_action_cb(2);assert(!(cal_status&CALSTAT_APPLY));
    current_props._power=2;osl=false;
    files[8]._cal_status|=CALSTAT_ET|CALSTAT_EX;seal(8);
    cal_pick_action_cb(2);assert(lastsaveid==2 && (cal_status&CALSTAT_APPLY));
    printf("Load calibration: paged headers / extensions / original checksum / read errors / preserved profile / incompatible power / USB: PASS; page cache %zu bytes on host\n",sizeof cal_pick);
}
'''
ui=(root/'ui.c').read_text()
test=test.replace('/* sync implementation */',part(ui,'static bool reflection_only(void) {','static unsigned breeze_cal_state(void)'))
test=test.replace('/* picker callbacks */',part(ui,'static UI_FUNCTION_CALLBACK(cal_pick_action_cb)', '#endif'))
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'test.c').write_text(head+test)
    subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=c11','-O2','-Wall','-Wextra','-Werror','-I'+str(root),str(d/'test.c'),'-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test')],check=True)
