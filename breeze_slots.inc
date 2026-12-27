/* H4 logical slots. Only the sweep thread may borrow the LCD/FatFs buffer. */
#include "breeze_usb.h"
#define SLOT_PATH "/Calibration/C0.cal"
#define SLOT_DIGIT (sizeof("/Calibration/C")-1)
#define SLOT_HEADER ((uint8_t *)spi_buffer+512)
_Static_assert(512+CAL_HEADER_BYTES+sizeof(FATFS)+sizeof(FIL)<=sizeof spi_buffer,
               "Slot header must not overlap FatFs");
static bool slot_read(void *dst,UINT bytes) {
  UINT n;
  return f_read(fs_file,dst,bytes,&n)==FR_OK && n==bytes;
}
// Take one snapshot per menu entry. No card I/O from the renderer.
void cal_slot_scan(freq_t bounds[][2],bool native,uint8_t *terms) {
  memset(bounds,0,SAVEAREA_MAX*sizeof *bounds);
  if(breeze_usb_storage_active()) return;
  lcd_bulk_finish();
  if(f_mount(fs_volume,"",1)==FR_OK) {
    char path[]=SLOT_PATH;
    for(unsigned i=0;i<SAVEAREA_MAX;i++) {
      path[SLOT_DIGIT]='0'+i;
      if(f_open(fs_file,path,FA_READ)!=FR_OK) continue;
      bool ok=f_size(fs_file)==sizeof current_props && slot_read(SLOT_HEADER,CAL_HEADER_BYTES);
      if(f_close(fs_file)!=FR_OK || !ok) continue;
      uint32_t magic;
      memcpy(&magic,SLOT_HEADER,sizeof magic);
      if(magic!=PROPERTIES_MAGIC) continue;
      if(terms) terms[i]=SLOT_HEADER[offsetof(properties_t,_cal_status)];
      size_t off=native?offsetof(properties_t,_frequency0):offsetof(properties_t,_cal_frequency0);
      freq_t f[2];
      memcpy(f,SLOT_HEADER+off,sizeof f);
      if(f[0]>=FREQUENCY_MIN && f[0]<=f[1] && f[1]<=FREQUENCY_MAX)
        memcpy(bounds[i],f,sizeof f);
    }
  }
  f_mount(NULL,"",0);
}
// Track live coefficients without remounting the SD card on profile saves.
static uint32_t bound_sum;
static uint32_t slot_sum(void) {
  uint32_t s=checksum(current_props._cal_data,sizeof current_props._cal_data);
  s=caldata_checksum_update(s,&current_props._cal_frequency0,2*sizeof(freq_t));
  s=caldata_checksum_update(s,&current_props._cal_load_r,sizeof(float));
  return s^current_props._cal_sweep_points^((uint32_t)current_props._cal_power<<16)^
    ((uint32_t)(current_props._cal_status&0xff)<<24);
}
void cal_slot_bind(uint32_t id) {
  lastsaveid=id;
  bound_sum=slot_sum();
  ui_calibration_source_clear();
}
bool cal_slot_matches(void) {
  return lastsaveid<SAVEAREA_MAX && bound_sum==slot_sum();
}
// Verify the entire file before changing any live data. Retain its header
// separately until the second pass (coefficients only) has also succeeded.
static bool slot_verify(const char *path,bool load,bool compare) {
  if(f_open(fs_file,path,FA_READ)!=FR_OK) return false;
  bool ok=false,touched=false;
  uint32_t magic,stored;
  if(f_size(fs_file)!=sizeof current_props || !slot_read(SLOT_HEADER,CAL_HEADER_BYTES)) goto done;
  memcpy(&magic,SLOT_HEADER,sizeof magic);
  if(magic!=PROPERTIES_MAGIC) goto done;
  uint32_t seed=checksum(SLOT_HEADER,CAL_HEADER_BYTES),sum=seed;
  for(size_t left=sizeof current_props._cal_data;left;) {
    UINT n=left>512?512:left;
    if(!slot_read(spi_buffer,n)) goto done;
    sum=caldata_checksum_update(sum,spi_buffer,n);
    left-=n;
  }
  if(!slot_read(&stored,sizeof stored) || sum!=stored || (compare && stored!=current_props.checksum)) goto done;
  if(load) {
    if(f_lseek(fs_file,CAL_HEADER_BYTES)!=FR_OK) goto done;
    touched=true;
    if(!slot_read(current_props._cal_data,sizeof current_props._cal_data) ||
       caldata_checksum_update(seed,current_props._cal_data,sizeof current_props._cal_data)!=sum) goto done;
  }
  ok=true;
done:
  if(f_close(fs_file)!=FR_OK) ok=false;
  if(!ok && touched) {
    current_props._cal_status &= CALSTAT_ENHANCED_RESPONSE;
    lastsaveid=NO_SAVE_SLOT;
    ui_calibration_source_clear();
  }
  return ok;
}
static bool slot_write(const char *path,bool exists) {
  char tmp[]=SLOT_PATH, bak[]=SLOT_PATH;
  tmp[SLOT_DIGIT]=bak[SLOT_DIGIT]=path[SLOT_DIGIT];
  memcpy(tmp+SLOT_DIGIT+1,".tmp",5);
  memcpy(bak+SLOT_DIGIT+1,".bak",5);
  if(f_stat(bak,NULL)!=FR_NO_FILE || f_open(fs_file,tmp,FA_CREATE_NEW|FA_WRITE)!=FR_OK) return false;
  UINT n;
  bool ok=f_write(fs_file,&current_props,sizeof current_props,&n)==FR_OK && n==sizeof current_props;
  if(f_close(fs_file)!=FR_OK || !ok || !slot_verify(tmp,false,true)) goto fail;
  if(exists && f_rename(path,bak)!=FR_OK) goto fail;
  if(f_rename(tmp,path)!=FR_OK) {
    if(exists) (void)f_rename(bak,path);
    goto fail;
  }
  if(exists) (void)f_unlink(bak);
  return true;
fail:
  (void)f_unlink(tmp);
  return false;
}
static bool slot_access(uint32_t id,bool save,bool only) {
  if(id>=SAVEAREA_MAX || breeze_usb_storage_active()) return false;
  char path[]=SLOT_PATH;
  path[SLOT_DIGIT]+=(char)id;
  bool ok=false;
  lcd_bulk_finish();
  if(f_mount(fs_volume,"",1)!=FR_OK) goto done;
  uint8_t original[CAL_HEADER_BYTES];
  memcpy(original,&current_props,sizeof original);
  uint32_t oldsum=current_props.checksum;
  if(save) {
    FRESULT r=f_mkdir("/Calibration");
    if(r!=FR_OK && r!=FR_EXIST) goto done;
    r=f_stat(path,NULL);
    if(r!=FR_OK && r!=FR_NO_FILE) goto done;
    if(only) {
      if(!cal_header_valid(&current_props)) goto done;
      if(r==FR_OK) {
        if(!slot_verify(path,false,false)) goto done;
        memcpy(&current_props,SLOT_HEADER,sizeof original);
      } else {
        memset(&current_props,0,sizeof original);
        load_default_properties();
        copy_cal_header(original);
        current_props._frequency0=current_props._cal_frequency0;
        current_props._frequency1=current_props._cal_frequency1;
        current_props._sweep_points=current_props._cal_sweep_points;
        current_props._power=current_props._cal_power;
      }
      uint16_t enhanced=current_props._cal_status&CALSTAT_ENHANCED_RESPONSE;
      copy_cal_header(original);
      current_props._cal_status=(current_props._cal_status&~CALSTAT_ENHANCED_RESPONSE)|enhanced;
      if(!cal_matches_sweep()) current_props._cal_status&=~CALSTAT_APPLY;
      cal_update_interpolation();
    }
    current_props.magic=PROPERTIES_MAGIC;
    current_props.checksum=checksum(&current_props,offsetof(properties_t,checksum));
    ok=slot_write(path,r==FR_OK);
    memcpy(&current_props,original,sizeof original);
    current_props.checksum=oldsum;
  } else {
    if(!slot_verify(path,true,false)) goto done;
    uint16_t enhanced=current_props._cal_status&CALSTAT_ENHANCED_RESPONSE;
    if(only) copy_cal_header(SLOT_HEADER);
    else memcpy(&current_props,SLOT_HEADER,sizeof original);
    if(!cal_header_valid(&current_props) || current_props._frequency0<FREQUENCY_MIN ||
       current_props._frequency1>FREQUENCY_MAX || current_props._frequency0>current_props._frequency1 ||
       current_props._sweep_points<2 || current_props._sweep_points>SWEEP_POINTS_MAX) {
      memcpy(&current_props,original,sizeof original);
      current_props._cal_status&=CALSTAT_ENHANCED_RESPONSE;
      lastsaveid=NO_SAVE_SLOT;
      ui_calibration_source_clear();
      goto done;
    }
    if(only) {
      bool apply=cal_has_correction(current_props._cal_status) && cal_matches_sweep();
      current_props._cal_status&=~(CALSTAT_APPLY|CALSTAT_ENHANCED_RESPONSE);
      current_props._cal_status|=enhanced|(apply?CALSTAT_APPLY:0);
      cal_update_interpolation();
    }
    current_props.checksum=checksum(&current_props,offsetof(properties_t,checksum));
    ok=true;
  }
  if(ok) cal_slot_bind(id);
done:
  f_mount(NULL,"",0);
  return ok;
}
