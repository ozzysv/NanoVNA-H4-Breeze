"""Test real storage functions on a simulated 256 KiB Flash, and linker boundaries.
Requires a Linux host C compiler and GNU ld. No hardware erase is performed.
"""
from pathlib import Path
import os, re, shlex, subprocess, tempfile

root = Path(__file__).resolve().parents[1]
hw = (root/'hardware.h').read_text()
h = (root/'nanovna.h').read_text()
ui = (root/'ui.c').read_text()
ldscript = root/'NANOVNA_STM32_F303/STM32F303xC.ld'
def part(s,a,b):
    start=s.index(a); return s[start:s.index(b,start)]

# Extract the exact production constants and structures; emulate only the hardware.
header = '#include <stdint.h>\n#include <stddef.h>\n#include <stdbool.h>\n'
header += part(hw,'#if defined(NANOVNA_F303)\n// For STM32F303xC CPU setting','/*\n * gpio.c')
for name in ['SWEEP_POINTS_MAX','CAL_TYPE_COUNT','MAX_PALETTE']:
    header += re.search(r'^#define '+name+r'\s+\d+.*$',h,re.M).group()+'\n'
header += 'typedef uint32_t freq_t;\n'
header += part(h,'#define STORED_TRACES','void set_trace_type(')
header += part(h,'#define CONFIG_MAGIC','extern uint16_t lastsaveid;')
header += part(h,'typedef enum {\n  BREEZE_RESET_SETTINGS','\n#endif\n\n/*\n * ui.c')+'\n'
header += '\nvoid set_backup_data32(uint16_t id,uint32_t data);\n'
header += '\nvoid ui_native_config_for_save(config_t *saved);\nvoid ui_calibration_source_clear(void);\nvoid load_default_properties(void);\n'
header += '\n'.join(re.findall(r'^#define CALSTAT_.*$',h,re.M))+'\n'
header += '#define FREQUENCY_MIN 1600u\n#define FREQUENCY_MAX 2000000000u\n'
header += '#define TRUE 1\n#define FALSE 0\n#define NGRIDY 8\n#define POINTS_COUNT_DEFAULT SWEEP_POINTS_MAX\n#define MARKER_INVALID -1\n'
header += part(h,'enum trace_type {','// Mask for define rectangular plot')
header += re.search(r'^enum \{MS_LIN.*$',h,re.M).group()+'\n'
header += re.search(r'^#define SI5351_CLK_DRIVE_STRENGTH_AUTO.*$',(root/'si5351.h').read_text(),re.M).group()+'\n'
defaults=part((root/'main.c').read_text(),'static const trace_t def_trace','//\n// Backup registers support')
header += '\nstatic inline uint32_t __ROR(uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));}\n'
# Preprocess actual menu arrays with the same SAVEAREA_MAX used by storage.
menus = part(ui,'const menuitem_t menu_save[] = {','const menuitem_t menu_power[] = {')
# Test uses actual data_storage.c; all memory writes are confined by simulated flash driver.
guard=part((root/'NANOVNA_STM32_F303/flash.c').read_text(),'static bool h4_flash_writable(', 'void flash_erase_pages(')
test = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
typedef unsigned UINT;
typedef int FATFS,FIL,FRESULT;
enum {FR_OK,FR_EXIST,FR_NO_FILE,FA_READ=4,FA_WRITE=8,FA_CREATE_NEW=16};
static unsigned spi_buffer[1024],ms,offline=1,short_write,short_read,fail_commit;
static FILE *fd;
#define fs_file 0
#define fs_volume 1
static void lcd_bulk_finish(void);
#define breeze_usb_storage_active() ms
#define f_mount(v,p,m) ((m)&&offline)
#define f_mkdir(p) FR_EXIST
#define f_stat(p,b) (access((p)+13,0)?FR_NO_FILE:FR_OK)
#define f_open(f,p,m) (!(fd=fopen((p)+13,(m)==FA_READ?"rb":"wbx")))
#define f_close(f) fclose(fd)
#define f_size(f) (fseek(fd,0,SEEK_END),file_length())
#define f_read(f,d,n,k) (*(k)=fread(d,1,(short_read&&(n)>512)?8:(n),fd),0)
#define f_write(f,d,n,k) (*(k)=fwrite(d,1,short_write?8:(n),fd),0)
#define f_lseek(f,n) fseek(fd,n,SEEK_SET)
#define f_rename(p,q) ((fail_commit&&strstr(p,".tmp"))||rename((p)+13,(q)+13))
#define f_unlink(p) remove((p)+13)
#include <unistd.h>
static long file_length(void){long n=ftell(fd);rewind(fd);return n;}
#include "data_storage.c"
config_t config;
properties_t current_props;
static uint8_t *flash;
static properties_t before, expected;
#define FULL_CAL (CALSTAT_APPLY|CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_ED|CALSTAT_EX)
static void make_cal(uint32_t start,uint32_t stop,uint16_t points,uint8_t power,float v){
    current_props._cal_frequency0=start;current_props._cal_frequency1=stop;
    current_props._cal_sweep_points=points;current_props._cal_power=power;
    current_props._cal_load_r=49.75f;current_props._cal_status=FULL_CAL;
    for(unsigned i=0;i<CAL_TYPE_COUNT;i++)for(unsigned j=0;j<SWEEP_POINTS_MAX;j++){
        current_props._cal_data[i][j][0]=v+i+j;current_props._cal_data[i][j][1]=-v-i-j;
    }
}
static void check_equal_except_cal(const properties_t *a,const properties_t *b){
    // Byte-level comparison of every non-calibration header field, including padding.
    uint8_t x[CAL_HEADER_BYTES],y[CAL_HEADER_BYTES];
    memcpy(x,a,sizeof x);memcpy(y,b,sizeof y);
#define CLEAR(f) memset(x+offsetof(properties_t,f),0,sizeof(a->f));memset(y+offsetof(properties_t,f),0,sizeof(b->f));
    CLEAR(_cal_frequency0);CLEAR(_cal_frequency1);CLEAR(_cal_sweep_points);CLEAR(_cal_power);CLEAR(_cal_status);CLEAR(_cal_load_r);
#undef CLEAR
    assert(!memcmp(x,y,sizeof x));
}

static unsigned erases,writes;
static bool fail_program,fail_erase;
static uint32_t rtc[5];
void set_backup_data32(uint16_t id,uint32_t data){assert(id<5);rtc[id]=data;}
void ui_native_config_for_save(config_t *saved){saved->_bandwidth=79;}
void ui_calibration_source_clear(void){}
void flash_erase_pages(uint32_t addr,uint32_t size){
    assert(addr>=SAVE_CONFIG_ADDR && addr%FLASH_PAGESIZE==0);
    uint32_t n=(size+FLASH_PAGESIZE-1)/FLASH_PAGESIZE*FLASH_PAGESIZE;
    assert((uint64_t)addr+n<=FLASH_START_ADDRESS+FLASH_TOTAL_SIZE);
    memset((void *)(uintptr_t)addr,0xff,n); erases++;
    if(fail_erase) *(uint32_t *)(uintptr_t)addr=0;
}
void flash_program_half_word_buffer(uint16_t *dst,uint16_t *src,uint16_t size){
    flash_erase_pages((uint32_t)(uintptr_t)dst,size); memcpy(dst,src,size); writes++;
    if (fail_program) dst[0]^=1;
}
// Exercise the actual reset menu callbacks with hardware/UI stand-ins.
#define UI_FUNCTION_CALLBACK(n) void n(uint16_t data)
#define S_LARROW ""
enum {MT_CALLBACK,MT_NEXT};
typedef struct {int type; uint16_t data; const char *label; const void *reference;} menuitem_t;
static const menuitem_t menu_back[]={{MT_NEXT,0,NULL,NULL}};
static unsigned resets,errors,backs;
static int selection=4;
static const menuitem_t *opened;
static void lcd_bulk_finish(void){}
static unsigned sd_resets;
static bool mode_sd_reset(void){++sd_resets;return true;}
static void NVIC_SystemReset(void){resets++;}
static void ui_message_box(const char *h,const char *t,unsigned delay){(void)h;(void)t;(void)delay;errors++;}
static void menu_back_cb(uint16_t data){(void)data;backs++;}
static void menu_push_submenu(const menuitem_t *m){opened=m;}
#undef f_unlink
#define FR_NO_PATH 9
#define BREEZE_CAL_DIR "/Calibration"
static const char *names[]={/* EXPECTED_PATHS */};
static bool removed[49],deny;
static int reset_unlink(const char *p){
    for(unsigned i=0;i<49;i++)if(!strcmp(p,names[i])){
        if(deny && i==0)return FR_EXIST;
        if(removed[i])return FR_NO_FILE;
        removed[i]=true;
        return FR_OK;
    }
    assert(0 && "unexpected file deletion");return FR_EXIST;
}
#define f_unlink(p) reset_unlink(p)
/* RESET_MENU_SOURCE */
static void verify_reset_partitions(void){
    offline=ms=0;
    for(unsigned scope=0;scope<5;scope++){
        memset(removed,0,sizeof removed);
        bool config_reset=scope==BREEZE_RESET_SETTINGS||scope==BREEZE_RESET_FACTORY;
        memset(flash,0xa5,FLASH_TOTAL_SIZE);
        for(unsigned i=0;i<5;i++)rtc[i]=0x100+i;
        checksum_ok=3;lastsaveid=1;
        unsigned e=erases,r=resets,b=backs,w=writes,sd=sd_resets;
        // Opening and cancelling the confirmation must not erase or reboot.
        assert(menu_clear[scope].data==scope);
        ((void(*)(uint16_t))menu_clear[scope].reference)(menu_clear[scope].data);
        assert(opened&&selection==0&&opened[0].reference==(const void*)menu_back_cb);
        ((void(*)(uint16_t))opened[0].reference)(opened[0].data);
        assert(backs==b+1&&erases==e&&resets==r&&sd_resets==sd);
        for(unsigned j=0;j<49;j++)assert(!removed[j]);
        assert(opened[1].data==scope);
        ((void(*)(uint16_t))opened[1].reference)(opened[1].data);
        assert(erases==e+(scope==BREEZE_RESET_SETTINGS||scope==BREEZE_RESET_FACTORY)&&resets==r+1&&writes==w&&errors==0);
        assert(sd_resets==sd+(scope==BREEZE_RESET_PROFILES||scope==BREEZE_RESET_FACTORY));
        for(unsigned i=0;i<FLASH_TOTAL_SIZE;i++){
            uint32_t addr=FLASH_START_ADDRESS+i;
            assert(flash[i]==(config_reset&&addr>=SAVE_CONFIG_ADDR?0xff:0xa5));
        }
        bool clears_cal=scope==BREEZE_RESET_CALIBRATION||scope==BREEZE_RESET_FACTORY;
        bool adv=scope==BREEZE_RESET_ADV||scope==BREEZE_RESET_FACTORY;
        for(unsigned j=0;j<49;j++)assert(removed[j]==(j<21?clears_cal:adv));
        assert(checksum_ok==(clears_cal?0:3)&&lastsaveid==(clears_cal?NO_SAVE_SLOT:1));
        for(unsigned i=0;i<5;i++)assert(rtc[i]==(scope==BREEZE_RESET_FACTORY?0:0x100+i));
    }
    unsigned e=erases,r=resets;
    assert(!breeze_reset_storage((breeze_reset_scope_t)99)&&erases==e&&resets==r);
    fail_erase=true;rtc[0]=123;
    menu_reset_execute_cb(BREEZE_RESET_FACTORY);
    assert(erases==e+1&&errors==1&&resets==r+1&&rtc[0]==123);
    fail_erase=false;
    memset(removed,0,sizeof removed);
    offline=1;menu_reset_execute_cb(BREEZE_RESET_CALIBRATION);offline=0;
    ms=1;menu_reset_execute_cb(BREEZE_RESET_ADV);ms=0;
    assert(errors==3&&erases==e+1);
    for(unsigned j=0;j<49;j++)assert(!removed[j]);
    deny=true;menu_reset_execute_cb(BREEZE_RESET_FACTORY);deny=false;
    assert(errors==4&&erases==e+2&&!removed[0]);
    for(unsigned j=1;j<49;j++)assert(removed[j]);
    menu_reset_execute_cb(BREEZE_RESET_FACTORY);
    assert(errors==4&&removed[0]);
    printf("SD reset: exact paths, missing files, partial failure, MSC and absent card: PASS.\n");
    printf("Reset scopes: exact Flash boundaries, RTC isolation, confirmation/cancel and erase failure: PASS.\n");
}
int main(void){
    flash=mmap((void*)(uintptr_t)FLASH_START_ADDRESS,FLASH_TOTAL_SIZE,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(flash==(void*)(uintptr_t)FLASH_START_ADDRESS);
    for(uint32_t i=0;i<FLASH_TOTAL_SIZE;i+=FLASH_PAGESIZE)
        assert(h4_flash_writable(FLASH_START_ADDRESS+i,FLASH_PAGESIZE)==(i>=254*1024));
    assert(!h4_flash_writable(0x0803B800u,16384));
    assert(!h4_flash_writable(SAVE_CONFIG_ADDR,FLASH_PAGESIZE+1));
    assert(!h4_flash_writable(SAVE_CONFIG_ADDR+1,2));
    assert(!h4_flash_writable(SAVE_CONFIG_ADDR,UINT32_MAX));
    assert(!h4_flash_writable(0x0803E800u,4096));
    assert(!h4_flash_writable(0x0803F000u,2048));
    assert(SAVEAREA_MAX==7 && SAVE_PROP_CONFIG_ADDR==0x0803F800 && SAVE_CONFIG_ADDR==0x0803F800);
    assert(SAVE_FULL_AREA_SIZE==2*1024 && SAVE_CONFIG_ADDR-FLASH_START_ADDRESS==254*1024);
    memset(flash,0xa5,SAVE_PROP_CONFIG_ADDR-FLASH_START_ADDRESS);
    memset(flash+(SAVE_PROP_CONFIG_ADDR-FLASH_START_ADDRESS),0xff,SAVE_FULL_AREA_SIZE);
    // Simulate intact old 2-slot layout: reject old checksum tag at new physical addresses.
    config._brightness=77;config._bandwidth=19;
    config._reserved[0]=0x91;config._reserved[1]=0xff;config._reserved[2]=0xb3;
    assert(config_save()==0);
    assert(config._bandwidth==19);
    assert(((const config_t *)(uintptr_t)SAVE_CONFIG_ADDR)->_bandwidth==79);
    // Even valid RAM calibration must never cause a write to the old slot.
    load_default_properties();make_cal(7000000,7300000,401,1,1.0f);
    properties_t before=current_props;
    for(unsigned i=0;i<8;i++){
        assert(caldata_save_only(i)==-1 && caldata_recall_only(i)==1);
        assert(!memcmp(&current_props,&before,sizeof before));
    }
    freq_t bounds[7][2];uint8_t terms[7];
    cal_slot_scan(bounds,true,NULL);assert(!bounds[0][0]&&!bounds[6][0]);
    offline=0;
    cal_slot_scan(bounds,false,terms);assert(!bounds[2][0]);
    for(unsigned i=0;i<7;i++){
        current_props._velocity_factor=60+i;
        make_cal(7000000,7300000,401,1,i+1);
        assert(!caldata_save(i)&&lastsaveid==i);
    }
    for(unsigned i=0;i<7;i++){
        assert(!caldata_recall(i)&&current_props._velocity_factor==60+i);
        assert(current_props._cal_data[0][0][0]==i+1);
    }
    cal_slot_scan(bounds,false,terms);
    assert(terms[6]==(FULL_CAL&255));
    for(unsigned i=0;i<7;i++)assert(bounds[i][0]==7000000&&bounds[i][1]==7300000);
    cal_slot_scan(bounds,true,NULL);assert(bounds[2][0]==50000);
    assert(cal_slot_matches());current_props._cal_data[0][0][0]+=1;assert(!cal_slot_matches());
    current_props._velocity_factor=90;
    make_cal(2000000,3000000,101,2,88);
    current_props._cal_status=CALSTAT_ED|CALSTAT_ES|CALSTAT_ER|CALSTAT_APPLY;
    before=current_props;
    assert(!caldata_save_only(6)&&!memcmp(&before,&current_props,sizeof before));
    assert(!caldata_recall(6)&&current_props._velocity_factor==66);
    assert(current_props._cal_data[0][0][0]==88 && !(current_props._cal_status&CALSTAT_ET));
    assert(!caldata_recall_only(0)&&current_props._velocity_factor==66);
    short_write=1;assert(caldata_save(6));short_write=0;
    fail_commit=1;assert(caldata_save(6));fail_commit=0;
    assert(!caldata_recall(6)&&current_props._cal_data[0][0][0]==88);
    ms=1;assert(caldata_save(0)&&caldata_recall(1));ms=0;
    before=current_props;
    fd=fopen("C1.cal","r+b");assert(fd);fseek(fd,512,SEEK_SET);int v=fgetc(fd);fseek(fd,512,SEEK_SET);fputc(v^1,fd);fclose(fd);
    assert(caldata_recall(1)&&!memcmp(&before,&current_props,sizeof before));
    short_read=1;assert(caldata_recall(2)&&lastsaveid==NO_SAVE_SLOT&&!(current_props._cal_status&CALSTAT_APPLY));
    short_read=0;
    assert(writes==1 && erases==1);
    unsigned n=writes,e=erases;
    for(unsigned i=SAVEAREA_MAX;i<8;i++){assert(caldata_save(i)==-1 && !get_properties(i));assert(caldata_recall(i)==1);}
    assert(caldata_save(UINT32_MAX)==-1 && !get_properties(UINT32_MAX));
    assert(n==writes && e==erases);
    memset(&config,0,sizeof(config));assert(config_recall()==0 && config._brightness==77 && config._bandwidth==79);
    assert(config._reserved[0]==0x91&&config._reserved[1]==0xff&&config._reserved[2]==0xb3);
    clear_all_config_prop_data();
    for(unsigned i=0;i<FLASH_TOTAL_SIZE;i++)assert(flash[i]==(i<254*1024?0xa5:0xff));
    for(unsigned i=0;i<SAVEAREA_MAX;i++)assert(!get_properties(i));
    assert(config_recall()==-1);
    verify_reset_partitions();
    printf("Flash storage passed: properties %zu bytes, config %zu bytes; old slots rejected; no write/erase in firmware partition.\n",sizeof(properties_t),sizeof(config_t));
}
'''
cc=shlex.split(os.environ.get('CC','cc'))
with tempfile.TemporaryDirectory() as d:
    d=Path(d)
    (d/'ch.h').write_text('');(d/'hal.h').write_text('');(d/'nanovna.h').write_text(header)
    (d/'data_storage.c').write_text((root/'data_storage.c').read_text())
    (d/"breeze_slots.inc").write_text((root/"breeze_slots.inc").read_text())
    (d/"breeze_usb.h").write_text("")
    reset_ui=part(ui,'static UI_FUNCTION_CALLBACK(menu_reset_execute_cb)', '#else\nconst menuitem_t menu_clear[]')
    slots=[f"/Calibration/C{i}.{ext}" for i in range(7) for ext in ("cal","tmp","bak")]
    adv=[f"/CalibrationAdv/{base}.{ext}" for base in
         ("CABLOW","CABHIGH","CABUHF","LCLOW","LCHIGH","LCUHF","LCSRF","LCADAPT")
         for ext in ("CAL","TMP","BAK")]
    adv += [f"/CalibrationAdv/{base}.{ext}" for base in ("CABPAIR","LCSET") for ext in ("TXN","NEW")]
    test=test.replace('/* EXPECTED_PATHS */',','.join('"'+n+'"' for n in slots+adv))
    reset_ui=(part((root/'cable_cal_transaction.inc').read_text(),'static const char *const cab_sd[]','#define cable_sd_names')+
              part((root/'lc_adapter_sd.inc').read_text(),'#define LC_FILE','#define LC_MAGIC')+
              part(ui,'static bool mode_remove(', 'static mode_sd_result mode_sd_read(void)')+
              part(ui,'static bool reset_cal_files(breeze_reset_scope_t scope) {','#pragma GCC pop_options')+reset_ui)
    (d/'test.c').write_text(test.replace('static uint8_t *flash;',guard+defaults+'\nstatic uint8_t *flash;').replace('/* RESET_MENU_SOURCE */',reset_ui))
    subprocess.run(cc+['-std=c11','-DNANOVNA_F303','-DLCD_480x320','-D__VNA_MEASURE_MODULE__','-D__USE_SD_CARD__','-D__USE_BACKUP__','-Wno-int-to-pointer-cast','-o',str(d/'test'),str(d/'test.c')],check=True)
    subprocess.run([str(d/'test')],check=True,cwd=d)
    for name in ['save','recall']:
        m=part(menus,f'const menuitem_t menu_{name}[] = {{','};')
        processed=subprocess.check_output(cc+['-E','-P','-x','c','-DNANOVNA_F303','-I'+str(d),'-'],input='#include "nanovna.h"\n'+m,text=True,cwd=d)
        ids=re.findall(r'MT_ADV_CALLBACK,\s*(\d+),',processed)
        assert ids==list("0123456"),ids
    # GNU ld accepts the real MEMORY and assertions with a minimal stand-in
    # for ChibiOS rules; intentionally overflow flash0 to verify enforcement.
    (d/'rules.ld').write_text('SECTIONS { .text : { *(.text) } > flash0 }\n')
    for length in (254*1024,254*1024+4):
        (d/'size.s').write_text(f'.section .text\n.space {length}\n')
        subprocess.run(cc+['-c',str(d/'size.s'),'-o',str(d/'size.o')],check=True)
        result=subprocess.run(['ld','-T',str(ldscript),'-o',str(d/'test.elf'),str(d/'size.o')],cwd=d,capture_output=True,text=True)
        assert (result.returncode==0)==(length==254*1024),result.stderr
    print('Save/Recall menus: seven SD slots. Linker allows 254 KiB and rejects overflow.')
