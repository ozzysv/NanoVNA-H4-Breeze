/* LC uses the same mounted-volume discipline as Cable Analysis. No drawing
 * or file writes during tracking. Adapter records contain corrected S11. */
#define LC_FILE "/CalibrationAdv/LCADAPT.CAL"
#define LC_TMP  "/CalibrationAdv/LCADAPT.TMP"
#define LC_BAK  "/CalibrationAdv/LCADAPT.BAK"
#define LC_MAGIC 0x4c430003u
#define meter (breeze_plot_memory.lc)
static H4_UI_CCM_ZERO cable_sd_reader_t lc_reader_sd;
static H4_UI_CCM_ZERO bool lc_disk_error;
static bool lc_close(bool ok){return f_close(fs_file)==FR_OK && ok;}
static bool lc_header_read(const char *path,lc_header *h) {
  if(f_open(fs_file,path,FA_READ)!=FR_OK){lc_disk_error=true;return false;}
  bool sized=f_size(fs_file)==sizeof(*h)+LC_BANDS*sizeof meter.adapter;
  if(f_size(fs_file)==9*sizeof(uint32_t)+3*sizeof meter.adapter){
    // Retire only the known three-grid format, after a successful read and close.
    if(!lc_close(cable_cal_read(&h->magic,sizeof h->magic)) ||
       h->magic!=0x4c430002u || f_unlink(path)!=FR_OK)lc_disk_error=true;
    return false;
  }
  if(!lc_close(!sized || cable_cal_read(h,sizeof *h))){lc_disk_error=true;return false;}
  return sized && h->magic==LC_MAGIC && h->valid<=3 &&
    h->check==caldata_checksum_update(0,h,offsetof(lc_header,check)) &&
    !memcmp(h->base,meter.base,sizeof h->base);
}
static bool lc_block(const char *path,unsigned band,const lc_header *h) {
  if(f_open(fs_file,path,FA_READ)!=FR_OK){lc_disk_error=true;return false;}
  if(!lc_close(f_lseek(fs_file,sizeof(*h)+band*sizeof meter.adapter)==FR_OK &&
    cable_cal_read(meter.adapter,sizeof meter.adapter))){lc_disk_error=true;return false;}
  return h->sum[band]==caldata_checksum_update(0,meter.adapter,sizeof meter.adapter);
}
static bool lc_verify(const char *path,lc_header *h) {
  if(!lc_header_read(path,h))return false;
  for(unsigned b=0;b<LC_BANDS;b++)if(!lc_block(path,b,h))return false;
  return true;
}
static bool lc_base(bool zero) {
  bool cached=meter.cal && !zero && meter.reuse && meter.power==current_props._power;
  lc_reader_sd=(cable_sd_reader_t){.first=true,.cached=cached,
    .checksums=cached?meter.base:meter.pending,.generation=cached?meter.generation:0};
  meter.band=LC_BANDS;meter.mask=0;meter.cal=false;lc_disk_error=false;
  if(!cable_cal_recover())return false;
  for(unsigned b=0;b<LC_BANDS;b++)if(!cable_sd_open(&lc_reader_sd,b))return false;
  if(!cable_sd_close(&lc_reader_sd))return false;
  if(cached)--meter.reuse;
  else {
    memcpy(meter.base,meter.pending,sizeof meter.base);
    meter.generation=lc_reader_sd.generation;
    meter.reuse=9;
  }
  meter.power=current_props._power;meter.cal=true;
  bool exists,bak;
  if(!cable_file_exists(LC_FILE,&exists)||!cable_file_exists(LC_BAK,&bak))return false;
  if(!exists && bak){
    if(f_rename(LC_BAK,LC_FILE)!=FR_OK)return false;
    exists=true;
  }
  if(exists){
    meter.hdr.magic=LC_MAGIC;memcpy(meter.hdr.base,meter.base,sizeof meter.base);
    if(!lc_verify(LC_FILE,&meter.hdr)){
      // Only an explicit zero may replace a damaged file. Never on I/O failure.
      if(lc_disk_error || (!zero && meter.hdr.magic==LC_MAGIC &&
          !memcmp(meter.hdr.base,meter.base,sizeof meter.base)))return false;
    }else meter.mask=meter.hdr.valid;
  }
  return true;
}
static bool lc_prepare(lc_point *p,uint32_t hz,unsigned band) {
  if(meter.band!=band){
    if(!cable_sd_close(&lc_reader_sd))return false;
    if(meter.mask==3 && !lc_block(LC_FILE,band,&meter.hdr))return false;
    meter.band=band;
  }
  unsigned i;float k;
  if(!cable_sd_terms(&lc_reader_sd,band,hz,p->terms,&i,&k))return false;
  p->hz=hz;
  p->fixture=(lc_pair){{1,0},{-1,0}};
  if(meter.mask==3){
    lc_pair *q=&meter.adapter[i];
#define LC_LERP(member) p->fixture.member=q[0].member+k*(q[1].member-q[0].member)
    LC_LERP(open.r);LC_LERP(open.i);LC_LERP(shorted.r);LC_LERP(shorted.i);
#undef LC_LERP
  }
  return true;
}
static bool lc_acquire(lc_point *p,lc_complex *g,bool first) {
  float out[2];
  if(!breeze_measure_sd_s11(p->hz,p->terms,out,first) ||
     !lc_finite(out[0])||!lc_finite(out[1]))return false;
  *g=(lc_complex){out[0],out[1]};
  return true;
}
static bool lc_read(uint32_t f,lc_sample *v) {
  if(lc_disk_error || operation_requested)return false;
  lc_point *p=&meter.scratch;
  if(!lc_prepare(p,f,lc_band(f))){lc_disk_error=!lc_reader_sd.cancelled;return false;}
  lc_complex g;
  if(!lc_acquire(p,&g,lc_reader_sd.first))return false;
  lc_reader_sd.first=false;
  return lc_convert(g,&p->fixture,v);
}
// Identify on CH0 at 1 MHz only. The standard itself is still acquired on
// all three complete grids. Small DUTs can mimic a standard at this frequency.
static unsigned lc_identify(void) {
  lc_point *p=&meter.scratch;
  lc_complex a,b;
  if(!lc_prepare(p,1000000,0) || !lc_acquire(p,&a,true) ||
     !lc_acquire(p,&b,false) || lc_abs2(lc_sub(a,b))>0.0004f ||
     fabsf(a.r)<0.93f || fabsf(a.r)>1.06f || fabsf(a.i)>0.04f)return 0;
  return a.r>0?1:2;
}
static bool lc_capture(unsigned kind) {
  lc_header h={.magic=LC_MAGIC,.valid=meter.mask|kind};
  memcpy(h.base,meter.base,sizeof h.base);
  if(!cable_sd_close(&lc_reader_sd)||!cable_file_remove(LC_TMP) ||
     f_open(fs_file,LC_TMP,FA_CREATE_NEW|FA_WRITE)!=FR_OK)return false;
  if(!lc_close(cable_cal_write(&h,sizeof h)))return false;
  for(unsigned b=0;b<LC_BANDS;b++){
    if(meter.mask){
      if(!lc_block(LC_FILE,b,&meter.hdr))return false;
    }else memset(meter.adapter,0,sizeof meter.adapter);
    uint32_t start=sd_grid_edge(b,0),step=(sd_grid_edge(b,1)-start)/400;
    for(unsigned i=0;i<=400;i++){
      lc_point *p=&meter.scratch;
      lc_pair *q=&meter.adapter[i];
      p->hz=start+i*step;
      lc_complex g;
      if(!cable_sd_terms(&lc_reader_sd,b,p->hz,p->terms,NULL,NULL) ||
         !lc_acquire(p,&g,!i)||lc_abs2(g)<0.49f||lc_abs2(g)>1.21f)return false;
      if(kind==1)q->open=g;else q->shorted=g;
      if(h.valid==3 && lc_abs2(lc_sub(q->open,q->shorted))<0.04f)return false;
    }
    if(!cable_sd_close(&lc_reader_sd))return false;
    h.sum[b]=caldata_checksum_update(0,meter.adapter,sizeof meter.adapter);
    if(f_open(fs_file,LC_TMP,FA_WRITE)!=FR_OK)return false;
    if(!lc_close(f_lseek(fs_file,sizeof h+b*sizeof meter.adapter)==FR_OK &&
                 cable_cal_write(meter.adapter,sizeof meter.adapter)))return false;
  }
  h.check=caldata_checksum_update(0,&h,offsetof(lc_header,check));
  if(f_open(fs_file,LC_TMP,FA_WRITE)!=FR_OK)return false;
  if(!lc_close(cable_cal_write(&h,sizeof h))||!lc_verify(LC_TMP,&h)||operation_requested)return false;
  bool exists;
  if(!cable_file_exists(LC_FILE,&exists)||!cable_file_remove(LC_BAK))return false;
  if(exists && f_rename(LC_FILE,LC_BAK)!=FR_OK)return false;
  if(f_rename(LC_TMP,LC_FILE)!=FR_OK){
    if(exists)(void)f_rename(LC_BAK,LC_FILE);
    return false;
  }
  (void)cable_file_remove(LC_BAK);
  meter.mask=h.valid;meter.hdr=h;meter.band=LC_BANDS;
  return true;
}
// Diagnostic only. Do not mark the meter ready or feed a residual to Q.
// Confirm the contact state at 1 MHz, then probe at the 10 MHz grid point.
static void lc_residual(void){
  if(meter.mask!=3 || lc_disk_error || operation_requested)return;
  unsigned kind=lc_identify();
  lc_point *p=&meter.scratch;
  lc_complex g;
  lc_sample z;
  bool open=kind==1;
  if(!kind || !lc_prepare(p,LC_HIGH_HZ,lc_band(LC_HIGH_HZ)) ||
     !lc_acquire(p,&g,true) ||
     lc_abs2(lc_sub(g,open?p->fixture.open:p->fixture.shorted))>0.004f ||
     !lc_impedance(g,&p->fixture,&z,open))return;
  float v=z.x*(open?1e8f:1e9f)/(6.28318530718f*LC_HIGH_HZ);
  if(!lc_finite(v) || fabsf(v)>10)return;
  meter.residual=true;meter.hz=LC_HIGH_HZ;meter.srf=0;
  meter.nominal=open?-1:1;meter.filtered=v;
  strcpy(meter.notice,open?"OPEN residual":"SHORT residual");
}
static bool lc_scan(void){
  meter.ready=false;meter.filtered=0;meter.cycles=0;meter.change=0;
  if(!lc_find(&meter,lc_read)){if(!meter.plot)lc_residual();return false;}
  if(lc_disk_error||operation_requested)return false;
  // Five neighboring samples plus two independent replacement sentinels.
  // Narrow the tracking window at the upper edge to keep five distinct probes.
  unsigned step=(meter.hz/100)*3;
  if(step>(LC_MAX_HZ-meter.hz)/2)step=(LC_MAX_HZ-meter.hz)/2;
  for(unsigned i=0;i<7;i++){
    uint32_t hz=i<5?meter.hz+(int)step*((int)i-2):
      i==5?meter.hz/2:meter.hz*2;
    if(hz<BR_CABLE_SD_START)hz=BR_CABLE_SD_START;
    if(hz>LC_MAX_HZ)hz=LC_MAX_HZ;
    lc_point *p=&meter.point[i];
    if(!lc_prepare(p,hz,lc_band(hz))||!lc_acquire(p,&p->reference,!i))return false;
  }
  return true;
}
// Delete recovery copies before the live file, so a failed reset cannot
// resurrect an older pair on the next mount. No OSL file is touched.
static void lc_reset_adapter(void){
  bool ok=cable_cal_mount();
  if(ok){
    ok=cable_file_remove(LC_TMP) && cable_file_remove(LC_BAK) && cable_file_remove(LC_FILE);
    cable_cal_unmount();
  }
  meter.ready=meter.residual=false;
  if(ok){
    meter.mask=meter.errors=0;meter.band=LC_BANDS;
    memset(&meter.hdr,0,sizeof meter.hdr);
    memset(meter.adapter,0,sizeof meter.adapter);
    memset(meter.point,0,sizeof meter.point);
  }else meter.errors=3;
  strcpy(meter.notice,ok?"Adapter reset":"Reset failed");
}
static bool lc_track(void);
static __attribute__((noinline)) void lc_refresh(void) {
  bool confirmed=meter.cal && meter.power==current_props._power;
  uint8_t mask=meter.mask;
  if(meter.ready)meter.reuse=0;
  meter.ready=false;
  meter.residual=false;
  bool zero=meter.zero;
  meter.zero=false;meter.notice[0]=0;
  if(!cable_cal_mount()){meter.checked=true;meter.cal=false;meter.mask=0;strcpy(meter.notice,"Check microSD");return;}
  bool ok=lc_base(zero), base_ok=ok;
  if(ok && zero){
    unsigned kind=lc_identify();
    if(!kind){
      // Unknown contact state: preserve both previously verified indicators.
      strcpy(meter.notice,"Check OPEN / SHORT");
    }else if(!lc_capture(kind)){
      if(!operation_requested)meter.errors|=kind;
      strcpy(meter.notice,"Zero failed");
    }else{
      meter.errors&=~kind;
      strcpy(meter.notice,kind==1?"OPEN saved":"SHORT saved");
    }
  }else if(ok && meter.plot){
    // Redraw shares the LC scan, SRF refinement and five-point median.
    // Keep the SD session open until the Q sweep is complete.
    if(meter.q_rescan && (!lc_scan() || (meter.nominal<0)!=meter.z_plot || !lc_track() || meter.filtered<0.5f)){
      strcpy(meter.notice,operation_requested?"Scanning...":meter.z_plot?"No capacitor":"No inductor");
    }else{
      lc_q_scan(&meter,lc_read);
      meter.ready=!operation_requested && meter.q[meter.peak]!=0;
    }
  }else if(ok)meter.ready=lc_scan();
  bool closed=cable_sd_close(&lc_reader_sd);
  if(!closed||lc_disk_error)ok=false;
  cable_cal_unmount();breeze_measure_sd_finish();
  // RF sampling can be interrupted before the SD reader sees the event.
  if((lc_reader_sd.cancelled && closed && !lc_disk_error) ||
     (ok && meter.plot && !meter.ready && operation_requested)){
    if(meter.plot)meter.q_pending=true;
    // A lever/touch interruption is not evidence that the OSL is invalid.
    // The pending checksums are not published until all LC bands pass.
    if(!meter.cal && confirmed){meter.cal=true;meter.mask=mask;}
    meter.ready=meter.residual=false;
    strcpy(meter.notice,zero?"Zero cancelled":"Scanning...");
    return;
  }
  meter.checked=true;
  if(!ok){
    if(meter.cal && !meter.plot && !(zero && base_ok))meter.errors=3;
    meter.reuse=0;
    meter.ready=meter.residual=false;
    strcpy(meter.notice,meter.cal?"Check LCADAPT.CAL":"Check LC calibration");
  }
}
// No filesystem traffic on the fast path.
static bool lc_track(void) {
  float v[5];
  for(unsigned i=0;i<7;i++){
    lc_point *p=&meter.point[i];lc_complex g;lc_sample z;
    if(!lc_acquire(p,&g,!i)||lc_abs2(lc_sub(g,p->reference))>0.0025f)return false;
    if(i>=5)continue;
    if(!lc_convert(g,&p->fixture,&z)||z.x*meter.nominal<=0||fabsf(z.x)<2)return false;
    float x=lc_value(p->hz,z.x);
    if(!lc_finite(x)||fabsf(x-fabsf(meter.nominal))>0.08f*fabsf(meter.nominal))return false;
    unsigned j=i;
    while(j && v[j-1]>x){v[j]=v[j-1];--j;}
    v[j]=x;
  }
  if(v[4]-v[0]>v[2]*0.07f)return false;
  meter.filtered=meter.filtered?meter.filtered+0.25f*(v[2]-meter.filtered):v[2];
  return true;
}
