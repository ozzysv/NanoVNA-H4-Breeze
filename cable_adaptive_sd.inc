/* SD calibration source for adaptive S11. Normally read-only, except
 * recovery of an interrupted calibration-set transaction. Included
 * only in the H4 UI, on the sweep/UI thread. LCD and FatFs share spi_buffer;
 * no screen drawing, capture, or profile writes while a file is open.
 * measured[][] is scratch until a fresh ordinary sweep has completed. */
#include "breeze_cable_adaptive.h"
#ifdef BREEZE_LC
#include "breeze_lc.h"
#endif
// Shared by OSL acquisition, the file header and validation on read.
static uint32_t sd_grid_edge(unsigned band, unsigned end) {
#ifdef BREEZE_LC
  if(lc_active) {
    static const uint32_t edge[]={BR_CABLE_SD_START,LC_MID_HZ,LC_HIGH_HZ,LC_MAX_HZ,BR_CABLE_SD_UHF_STOP};
    return edge[band+end];
  }
#endif
  return end?cable_cal_stop(band):cable_cal_start(band);
}
#define CAB_SD_BLOCK 256u
#define CAB_SD_TERMS 3u
#define CAB_SD_HEADER offsetof(properties_t,_cal_data)
_Static_assert(CAB_SD_HEADER<=sizeof(measured),"SD header fits measurement scratch");
_Static_assert(CAB_SD_TERMS*CAB_SD_BLOCK*2*sizeof(float)<=sizeof(measured),"SD block fits measurement scratch");
_Static_assert(offsetof(properties_t,checksum)%4==0 && CAB_SD_HEADER%4==0 &&
               offsetof(properties_t,checksum)==sizeof(properties_t)-4,"Checksum alignment/layout");

typedef struct {
  uint32_t start,stop;
  uint16_t base,count;
  uint8_t band,verified;
  bool open,first,transactional;
#ifdef BREEZE_LC
  uint32_t *checksums,generation;
  bool cancelled,cached;
#endif
} cable_sd_reader_t;

static bool cable_sd_cancel(cable_sd_reader_t *r) {
  if(!operation_requested)return false;
#ifdef BREEZE_LC
  r->cancelled=true;
#else
  (void)r;
#endif
  return true;
}
static bool cable_sd_read_exact(cable_sd_reader_t *r,void *dst,UINT bytes) {
  UINT n=0;
  return (r->transactional || !cable_sd_cancel(r)) && f_read(fs_file,dst,bytes,&n)==FR_OK && n==bytes;
}
static bool cable_sd_close(cable_sd_reader_t *r) {
  if(!r->open)return true;
  r->open=false;r->count=0;
  return f_close(fs_file)==FR_OK;
}
static bool cable_sd_open_named(cable_sd_reader_t *r,unsigned band,const char *name) {
#ifdef BREEZE_LC
  if(band>=SD_GRID_COUNT)return false;
#else
  if(band>=BR_CABLE_SD_BANDS)return false;
#endif
  if(r->open && r->band==band)return true;
  if(!cable_sd_close(r)||(!r->transactional && cable_sd_cancel(r)))return false;
  if(f_open(fs_file,name,FA_OPEN_EXISTING|FA_READ)!=FR_OK)return false;
  r->open=true;r->band=band;r->count=0;
  if(f_size(fs_file)!=sizeof(properties_t))return false;
  unsigned char *scratch=(unsigned char *)&measured;
  if(!cable_sd_read_exact(r,scratch,CAB_SD_HEADER))return false;
  // Copy only small fields, not a second 16 KiB properties_t.
  uint32_t magic,start,stop;uint16_t points,status;uint8_t power;float load;
#define CAB_FIELD(dst,field) memcpy(&(dst),scratch+offsetof(properties_t,field),sizeof(dst))
  CAB_FIELD(magic,magic);CAB_FIELD(start,_cal_frequency0);CAB_FIELD(stop,_cal_frequency1);
  CAB_FIELD(points,_cal_sweep_points);CAB_FIELD(status,_cal_status);CAB_FIELD(power,_cal_power);CAB_FIELD(load,_cal_load_r);
#undef CAB_FIELD
  const uint16_t required=CALSTAT_APPLY|CALSTAT_ED|CALSTAT_ES|CALSTAT_ER;
#ifdef BREEZE_LC
  if(lc_active){
    uint32_t id;
    memcpy(&id,scratch+offsetof(properties_t,_reserved1[6]),sizeof id);
    if(status!=required || !id || (r->generation && r->generation!=id))return false;
    r->generation=id;
  }
#endif
  if(magic!=PROPERTIES_MAGIC || start!=sd_grid_edge(band,0) ||
     stop!=sd_grid_edge(band,1) || points!=SWEEP_POINTS_MAX ||
     (status&required)!=required || power!=current_props._power || load!=50.0f)return false;
  r->start=start;r->stop=stop;
  if(r->verified&(1u<<band))return true;
#ifdef BREEZE_LC
  // During idle retries check the generation, header and stored checksum.
  // Entry, zero, periodic validation and error recovery always hash all bytes.
  if(r->cached){
    uint32_t stored;
    if(f_lseek(fs_file,offsetof(properties_t,checksum))!=FR_OK ||
       !cable_sd_read_exact(r,&stored,sizeof stored) || stored!=r->checksums[band])return false;
    r->verified|=1u<<band;
    return true;
  }
#endif
  // Same rotate/add checksum as internal Flash, WITHOUT the internal slot tag.
  // Verify the whole existing .cal, including all five error terms and header.
  uint32_t sum=caldata_checksum_update(0,scratch,CAB_SD_HEADER);
  size_t left=offsetof(properties_t,checksum)-CAB_SD_HEADER;
  while(left) {
    UINT n=left>sizeof(measured)?sizeof(measured):left;
    if(!cable_sd_read_exact(r,scratch,n))return false;
    sum=caldata_checksum_update(sum,scratch,n);left-=n;
  }
  uint32_t stored;
  if(!cable_sd_read_exact(r,&stored,sizeof stored) || stored!=sum)return false;
#ifdef BREEZE_LC
  if(r->checksums)r->checksums[band]=stored;
#endif
  r->verified|=1u<<band;
  return true;
}
static bool cable_sd_open(cable_sd_reader_t *r,unsigned band) {
  return cable_sd_open_named(r,band,cable_sd_names[band]);
}
static bool cable_sd_terms(cable_sd_reader_t *r,unsigned band,uint32_t hz,float terms[][2],unsigned *index,float *weight) {
  if(cable_sd_cancel(r) || !cable_sd_open(r,band) || hz<r->start || hz>r->stop)return false;
  const uint32_t n=SWEEP_POINTS_MAX-1,span=r->stop-r->start;
  uint32_t i=(uint64_t)(hz-r->start)*n/span;
  if(i>=n)i=n-1;
  uint32_t f0=r->start+((uint64_t)span*i+n/2)/n;
  uint32_t f1=r->start+((uint64_t)span*(i+1)+n/2)/n;
  // At a generator-mode boundary use at most one grid interval of
  // extrapolation, using two points in the SAME mode as the measurement.
  // Exact calibration points never require extrapolation.
  if(hz!=f0 && hz!=f1) {
    unsigned mode=si5351_get_harmonic_lvl(hz);
    unsigned m0=si5351_get_harmonic_lvl(f0),m1=si5351_get_harmonic_lvl(f1);
    if(m0!=mode || m1!=mode) {
      if(m0==mode && i>0) --i;
      else if(m1==mode && i+1<n) ++i;
      else return false;
      f0=r->start+((uint64_t)span*i+n/2)/n;
      f1=r->start+((uint64_t)span*(i+1)+n/2)/n;
      if(si5351_get_harmonic_lvl(f0)!=mode || si5351_get_harmonic_lvl(f1)!=mode ||
         (int64_t)hz<(int64_t)f0-(f1-f0)-1 || (uint64_t)hz>(uint64_t)f1+(f1-f0)+1)return false;
    }
  }
  if(!r->count || i<r->base || i+1>=r->base+r->count) {
    // Overlap one coefficient at block edges; normally just two blocks/band.
    unsigned base=(i/(CAB_SD_BLOCK-1))*(CAB_SD_BLOCK-1);
    unsigned count=SWEEP_POINTS_MAX-base;
    if(count>CAB_SD_BLOCK)count=CAB_SD_BLOCK;
    unsigned char *scratch=(unsigned char *)&measured;
    for(unsigned t=0;t<CAB_SD_TERMS;++t) {
      uint32_t offset=CAB_SD_HEADER+((t*SWEEP_POINTS_MAX+base)*2u)*sizeof(float);
      if(f_lseek(fs_file,offset)!=FR_OK || !cable_sd_read_exact(r,scratch+t*CAB_SD_BLOCK*2*sizeof(float),count*2*sizeof(float)))return false;
    }
    r->base=base;r->count=count;
  }
  float k=(float)((int32_t)hz-(int32_t)f0)/(float)(f1-f0);
  if(index)*index=i;
  if(weight)*weight=k;
  unsigned char *scratch=(unsigned char *)&measured;
  for(unsigned t=0;t<CAB_SD_TERMS;++t) {
    float v[2][2];
    memcpy(v,scratch+(t*CAB_SD_BLOCK+i-r->base)*2*sizeof(float),sizeof v);
    for(unsigned c=0;c<2;++c)terms[t][c]=hz==f0?v[0][c]:hz==f1?v[1][c]:v[0][c]+k*(v[1][c]-v[0][c]);
  }
  return true;
}
static bool cable_sd_sample(void *ctx,unsigned band,uint32_t hz,float out[2]) {
  cable_sd_reader_t *r=ctx;
  float terms[CAL_TYPE_COUNT][2];
  if(!cable_sd_terms(r,band,hz,terms,NULL,NULL))return false;
  bool ok=breeze_measure_sd_s11(hz,terms,out,r->first);
  r->first=false;
  return ok;
}
// Validate both files even if the first quarter-wave is entirely in LOW.
static bool cable_sd_pair(cable_sd_reader_t *r) {
  return cable_sd_open(r,1) && cable_sd_open(r,0);
}
// Call at setup/plot entry, not from a header repaint. measured is scratch;
// the caller must arrange a fresh ordinary sweep before using it again.
static bool breeze_sd_cal_check(void) {
  if(breeze_usb_storage_active() || operation_requested)return false;
  lcd_bulk_finish();
  bool ok=false;
  if(f_mount(fs_volume,"",1)==FR_OK) {
    cable_sd_reader_t r={0};
    ok=cable_cal_recover() && cable_sd_pair(&r);
    if(!cable_sd_close(&r))ok=false;
    breeze_measure_sd_finish();
  }
  f_mount(NULL,"",0);
  return ok;
}
static unsigned breeze_sd_cable_search(bool measure_vf,float known,breeze_cable_result_t *result,uint16_t *samples) {
  *samples=0;*result=(breeze_cable_result_t){.status=BR_CABLE_CHECK_RANGE};
  if(breeze_usb_storage_active())return BR_SD_ERROR;
  lcd_bulk_finish();
  if(f_mount(fs_volume,"",1)!=FR_OK){f_mount(NULL,"",0);return BR_SD_ABSENT;}
  if(!cable_cal_recover()){f_mount(NULL,"",0);breeze_measure_sd_finish();return BR_SD_ERROR;}
  FRESULT low=f_stat(cable_sd_names[0],NULL),high=f_stat(cable_sd_names[1],NULL);
  if(low==FR_NO_FILE && high==FR_NO_FILE){f_mount(NULL,"",0);return BR_SD_ABSENT;}
  unsigned ret=BR_SD_ERROR;
  cable_sd_reader_t r={.first=true};
  if(low==FR_OK && high==FR_OK && !operation_requested && cable_sd_pair(&r)) {
    if(breeze_cable_adaptive(cable_sd_sample,&r,measure_vf,known,result,samples))ret=BR_SD_USED;
  }
  if(!cable_sd_close(&r))ret=BR_SD_ERROR;
  f_mount(NULL,"",0);
  if(operation_requested)ret=BR_SD_ABORTED;
  // Never publish partly collected measurements or coefficient scratch as a sweep.
  breeze_measure_sd_finish();
  if(ret!=BR_SD_USED)*result=(breeze_cable_result_t){.status=BR_CABLE_CHECK_RANGE};
  return ret;
}
