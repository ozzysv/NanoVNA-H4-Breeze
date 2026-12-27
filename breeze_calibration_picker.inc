/* Breeze-only calibration list. FatFs and LCD share spi_buffer: finish the
 * LCD transfer, read/close/unmount, then render. Only one page stays in CCM.
 * Do not change the native browser or the on-disk properties_t layout. */
#include "breeze_cal_path.h"
#define CAL_PICK_PAGE 6u
#define CAL_PICK_HEADER offsetof(properties_t,_cal_data)
typedef struct {
  freq_t start,stop;
  uint16_t points,status;
  uint8_t power;
  float load;
} cal_pick_header_t;
static H4_UI_CCM_ZERO struct {
  struct {freq_t start,stop;uint8_t terms;char name[FF_LFN_BUF+1];} row[CAL_PICK_PAGE];
  uint32_t page;
  uint8_t count;
  bool more,error;
} cal_pick;
_Static_assert(CAL_PICK_HEADER<=512 && CAL_PICK_HEADER%4==0 && offsetof(properties_t,checksum)%4==0,
               "Calibration header/checksum scratch");
_Static_assert(512+sizeof(FATFS)+sizeof(FIL)<=sizeof(spi_buffer),"FatFs scratch disjoint from work objects");

static bool cal_pick_read_exact(void *out,UINT bytes) {
  UINT n=0;
  return f_read(fs_file,out,bytes,&n)==FR_OK && n==bytes;
}
static bool cal_pick_header(cal_pick_header_t *h) {
  if(f_size(fs_file)!=sizeof(properties_t) || !cal_pick_read_exact(spi_buffer,CAL_PICK_HEADER)) return false;
  const uint8_t *raw=(const uint8_t *)spi_buffer;
  uint32_t magic;
#define PICK_FIELD(dst,field) memcpy(&(dst),raw+offsetof(properties_t,field),sizeof(dst))
  PICK_FIELD(magic,magic);
  PICK_FIELD(h->start,_cal_frequency0);PICK_FIELD(h->stop,_cal_frequency1);
  PICK_FIELD(h->points,_cal_sweep_points);PICK_FIELD(h->status,_cal_status);
  PICK_FIELD(h->power,_cal_power);PICK_FIELD(h->load,_cal_load_r);
#undef PICK_FIELD
  return magic==PROPERTIES_MAGIC && h->start>=FREQUENCY_MIN && h->start<=h->stop &&
         h->stop<=FREQUENCY_MAX && h->points>=2 && h->points<=SWEEP_POINTS_MAX;
}
static bool cal_pick_extension(const char *name) {
  const char *ext=strrchr(name,'.');
  return ext && (ext[1]=='c'||ext[1]=='C') && (ext[2]=='a'||ext[2]=='A') &&
         (ext[3]=='l'||ext[3]=='L') && !ext[4];
}
// The logical list starts with all numbered slots, including absent files.
static unsigned cal_kind(unsigned status) {
  const unsigned osl=CALSTAT_ED|CALSTAT_ES|CALSTAT_ER, tx=CALSTAT_ET|CALSTAT_EX;
  status&=osl|tx;
  return status==osl?1:status==(osl|tx)?2:0;
}
static bool cal_pick_numbered(const char *name) {
  return (name[0]=='C'||name[0]=='c') && name[1]>='0' && name[1]<'0'+SAVEAREA_MAX &&
         name[2]=='.' && strlen(name)==6 && cal_pick_extension(name);
}
static void cal_pick_scan(void) {
  uint32_t first=cal_pick.page*CAL_PICK_PAGE;
  cal_pick.count=0;cal_pick.more=cal_pick.error=false;
  while(first+cal_pick.count<SAVEAREA_MAX) {
    if(cal_pick.count==CAL_PICK_PAGE) {cal_pick.more=true;break;}
    unsigned i=cal_pick.count++;
    strcpy(cal_pick.row[i].name,"C0.cal");
    cal_pick.row[i].name[1]+=(char)(first+i);
    cal_pick.row[i].start=cal_pick.row[i].stop=0;
  }
  lcd_bulk_finish();
  if(breeze_usb_storage_active()) {cal_pick.error=true;return;}
  if(f_mount(fs_volume,"",1)!=FR_OK) {cal_pick.error=true;goto unmount;}
  DIR dir;FILINFO info;char path[BREEZE_CAL_PATH_SIZE];
  for(unsigned i=0;i<cal_pick.count;i++) {
    if(!breeze_cal_path(path,cal_pick.row[i].name) || f_open(fs_file,path,FA_READ)!=FR_OK) continue;
    cal_pick_header_t h;
    bool ok=cal_pick_header(&h);
    if(f_close(fs_file)!=FR_OK) {cal_pick.error=true;goto unmount;}
    if(ok) {cal_pick.row[i].start=h.start;cal_pick.row[i].stop=h.stop;cal_pick.row[i].terms=(uint8_t)h.status;}
  }
  if(cal_pick.more) goto unmount;
  if(f_opendir(&dir,BREEZE_CAL_DIR)!=FR_OK) {cal_pick.error=true;goto unmount;}
  uint32_t skip=first>SAVEAREA_MAX?first-SAVEAREA_MAX:0;
  for(;;) {
    if(f_readdir(&dir,&info)!=FR_OK) {cal_pick.error=true;break;}
    if(!info.fname[0]) break;
    if((info.fattrib&AM_DIR) || !cal_pick_extension(info.fname) || cal_pick_numbered(info.fname) || info.fsize!=sizeof(properties_t)) continue;
    if(!breeze_cal_path(path,info.fname) || f_open(fs_file,path,FA_READ)!=FR_OK) continue;
    cal_pick_header_t h;
    bool ok=cal_pick_header(&h);
    if(f_close(fs_file)!=FR_OK) {cal_pick.error=true;break;}
    if(!ok) continue;
    if(skip) {--skip;continue;}
    if(cal_pick.count==CAL_PICK_PAGE) {cal_pick.more=true;break;}
    unsigned i=cal_pick.count++;
    cal_pick.row[i].start=h.start;cal_pick.row[i].stop=h.stop;cal_pick.row[i].terms=(uint8_t)h.status;
    memcpy(cal_pick.row[i].name,info.fname,strlen(info.fname)+1);
  }
  if(f_closedir(&dir)!=FR_OK) cal_pick.error=true;
unmount:
  f_mount(NULL,"",0);

}
/* Verify the selected file before touching the active coefficients. Stream
 * the five terms into their existing buffer; preserve mode/profile settings.
 * A media failure during the second read must leave correction disabled. */
static bool cal_pick_load(const char *name) {
  bool ok=false,touched=false;
  cal_pick_header_t h;
  lcd_bulk_finish();
  if(breeze_usb_storage_active()) return false;
  if(f_mount(fs_volume,"",1)!=FR_OK) goto unmount;
  char path[BREEZE_CAL_PATH_SIZE];
  if(!breeze_cal_path(path,name) || f_open(fs_file,path,FA_READ)!=FR_OK) goto unmount;
  if(!cal_pick_header(&h)) goto close;
  uint32_t sum=caldata_checksum_update(0,spi_buffer,CAL_PICK_HEADER);
  size_t left=offsetof(properties_t,checksum)-CAL_PICK_HEADER;
  while(left) {
    UINT n=left>512?512:left;
    if(!cal_pick_read_exact(spi_buffer,n)) goto close;
    sum=caldata_checksum_update(sum,spi_buffer,n);left-=n;
  }
  uint32_t stored;
  if(!cal_pick_read_exact(&stored,sizeof stored) || stored!=sum ||
     f_lseek(fs_file,CAL_PICK_HEADER)!=FR_OK) goto close;
  touched=true;
  ok=cal_pick_read_exact(current_props._cal_data,sizeof current_props._cal_data);
close:
  if(f_close(fs_file)!=FR_OK) ok=false;
unmount:
  f_mount(NULL,"",0);
  if(!ok) {
    if(touched) {
      cal_status&=CALSTAT_ENHANCED_RESPONSE;
      lastsaveid=NO_SAVE_SLOT;
      ui_calibration_source_clear();
      request_to_redraw(REDRAW_CAL_STATUS|REDRAW_PLOT);
    }
    return false;
  }
  cal_frequency0=h.start;cal_frequency1=h.stop;cal_sweep_points=h.points;
  cal_power=h.power;current_props._cal_load_r=h.load;
  cal_status=h.status&~(CALSTAT_APPLY|CALSTAT_INTERPOLATED|CALSTAT_ENHANCED_RESPONSE);
  const uint16_t terms=CALSTAT_ES|CALSTAT_ER|CALSTAT_ET;
  if(((h.status&CALSTAT_APPLY)||(h.status&terms)==terms) &&
      h.power==current_props._power && get_sweep_frequency(ST_START)>=h.start &&
      get_sweep_frequency(ST_STOP)<=h.stop) cal_status|=CALSTAT_APPLY;
  breeze_apply_global_enhanced();
  load_properties(NO_SAVE_SLOT); // refresh interpolation/grid, no native slot recall
  strcpy(cal_source_name,name);
  sweep_mode|=SWEEP_ONCE;
  return true;
}
