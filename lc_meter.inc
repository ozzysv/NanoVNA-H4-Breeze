/* LC is a transient screen. It does not load or save a native profile.
 * The active channel, sweep endpoints and calibration slot stay untouched. */
#pragma GCC push_options
#pragma GCC optimize ("Os")
static bool q_available(void){
  return meter.nominal!=0 && meter.cal && meter.ready && meter.filtered>=0.5f && !meter.zero;
}
static void lc_buttons(void) {
  static const char *const keys[]={S_LARROW " Back","Calibration " S_RARROW,">0<","Plot Q"};
  static const char *const plot_keys[]={S_LARROW " Back","Auto","Redraw","Save"};
  for(unsigned i=0;i<4;i++){
    int w=113,x=7+(w+5)*i;
    const char *key=meter.plot?(i==1 && meter.q_full?"Full":plot_keys[i]):i==3 && meter.ready && meter.nominal<0?"Plot |Z|":keys[i];
    bool disabled=meter.plot?(i==3 && !meter.ready):((i==3 && !q_available()) || (i==2 && !meter.cal));
    bool focus=i==meter.focus && !disabled;
    if(!menu_tile_changed(8+i,2*disabled+focus,key))continue;
    pixel_t bg=focus?GRID_SELECTED:i?GRID_TILE:GRID_EXIT;
    grid_tile_frame(x,282,w,32,bg,focus);
    grid_text(x+w/2,298,key,band_tile_font(key,w-8,28),w-8,disabled?GRID_SECONDARY:GRID_TEXT,bg);
  }
}
static void lc_text(unsigned slot,int x,int y,int width,const char *s,pixel_t fg,const aa_font_t *font){
  if(!menu_tile_changed(slot,fg,s))return;
  grid_fill(x-width/2,y-font->height/2,width,font->height,AT_BG);
  grid_text(x,y,s,font,width,fg,AT_BG);
}
static void lc_format(char *s,unsigned size,const char **unit){
  bool coil=meter.nominal>0;
  float v=meter.filtered;
  if(fabsf(v)<99.995f){
    unsigned n=(unsigned)(fabsf(v)*100+0.5f);
    *unit=coil?"nH":"pF";
    plot_printf(s,size,"%s%u.%02u",v<0 && n?"-":"",n/100,n%100);
    return;
  }
  unsigned digits,step;
  if(v<(coil?999.95f:9999.95f)){
    *unit=coil?"nH":"pF";
    unsigned n=(unsigned)(v*10+0.5f);
    plot_printf(s,size,"%u.%u",n/10,n%10);
    return;
  }else if(v>=999950.0f){
    // Preserve the previous large-unit fallback outside the intended range.
    *unit=coil?"mH":S_MICRO "F";step=100000;digits=1;
  }else{
    *unit=coil?S_MICRO "H":"nF";
    digits=(v>100000?1:v>50000?2:3)-coil;
    step=digits==3?1:digits==2?10:digits?100:1000;
  }
  unsigned scale=digits==3?1000:digits==2?100:digits?10:1;
  unsigned n=(unsigned)(v/step+0.5f);
  if(!digits)plot_printf(s,size,"%u",n);
  else plot_printf(s,size,digits==3?"%u.%03u":digits==2?"%u.%02u":"%u.%01u",n/scale,n%scale);
}
static void lc_update(void){
  char buf[32]="---";
  const char *unit="";
  bool valid=meter.ready && meter.filtered>=0.5f && meter.filtered<999950000;
  bool shown=valid || meter.residual;
  pixel_t ink=!valid?GRID_SECONDARY:meter.mask==3?GRID_GREEN:AT_YELLOW;
  const char *title=meter.notice[0]?meter.notice:valid?(meter.nominal>0?"Inductance":"Capacitance"):"Check component";
  lc_text(0,240,60,460,title,GRID_TEXT,&aa_font_22);
  if(shown)lc_format(buf,sizeof buf,&unit);
  uint32_t state=((uint32_t)ink<<16)|((uint8_t)unit[0]<<8)|(uint8_t)(shown?unit[1]:0);
  if(menu_tile_changed(1,state,buf)){
    grid_fill(430,82,50,106,AT_BG);
    int end=at_digits_rect(buf,ink,10,82,420,106);
    if(shown)at_text(end+9,177,unit,&aa_font_22,ink,AT_BG);
  }
  for(unsigned i=0;i<2;i++){
    uint32_t hz=i?meter.srf:meter.hz;
    if(shown && hz && i){
      unsigned khz=(hz+500)/1000;
      if(khz>=1000)plot_printf(buf,sizeof buf,"%u.%03u MHz",khz/1000,khz%1000);
      else plot_printf(buf,sizeof buf,"%u.%03u kHz",hz/1000,hz%1000);
    }else if(shown && hz)plot_printf(buf,sizeof buf,"%qHz",hz);
    else strcpy(buf,"---");
    lc_text(2+i,120+240*i,238,232,buf,GRID_TEXT,&aa_font_22);
    unsigned bit=1u<<i;
    lc_text(4+i,272+52*i,272,50,i?"SHORT":"OPEN",
      meter.errors&bit?BREEZE_STATUS_RED:meter.mask&bit?BREEZE_STATUS_GREEN:GRID_SECONDARY,&aa_font_13);
  }
  cable_sd_header=meter.cal?1:meter.checked?0:2;
  breeze_header_status(false);lc_buttons();
}
static void lc_background(void){
  menu_invalidate_display();
  grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,AT_BG);
  breeze_header_begin("LC Meter",35);
  grid_text(120,211,"Frequency",&aa_font_17,224,GRID_SECONDARY,AT_BG);
  grid_text(360,211,"SRF",&aa_font_17,224,GRID_SECONDARY,AT_BG);
  lc_update();
}
static void lc_enter(uint16_t data) {
  (void)data;
  lc_active=true;
  menu_current_level=0;selection=-1;ui_mode=UI_LC;grid_menu_visible=false;
  plot_cache_set_lc();
  memset(&meter,0,sizeof meter);
  meter.first=true;strcpy(meter.notice,"Scanning...");
  cable_sd_header=2;
  set_area_size(0,0);lc_background();
}
static void lc_choice_draw(void){
  bool focus=meter.focus==4;
  pixel_t bg=focus?GRID_SELECTED:GRID_TILE;
  grid_tile_frame(243,245,113,32,bg,focus);
  grid_text(299,261,"Reset",band_tile_font("Reset",105,28),105,GRID_TEXT,bg);
  lc_buttons();
}
// Q plot owns the LC workspace until Back. Never draw with FatFs mounted.
static int qx(unsigned i){return (i*432+100)/200;}
static unsigned qhz(unsigned i){return lc_q_hz(&meter,i);}
static void q_request(bool redraw){
  // Retain the requested frequency across an empty fixture and retries.
  meter.q_rescan=redraw || !meter.ready;
  if(!redraw){meter.cursor=100;meter.q_target=0;}
  else if(meter.ready)meter.q_target=qhz(meter.cursor);
  meter.q_pending=true;meter.ready=false;
  grid_fill(0,31,480,289,AT_BG);
  menu_tile_valid=0;
  grid_text(240,150,"Scanning...",&aa_font_22,460,GRID_TEXT,AT_BG);
  lcd_bulk_finish();
}
static __attribute__((noinline)) void q_plot(int old){
  char buf[40];
  bool z=meter.z_plot,full=meter.q_full || !meter.qstep;
  int top=meter.q[meter.peak],step=1;
  top+=top/8+1; // Leave room above Q max for the standard M2 bitmap.
  while(step*60<top)step*=10;
  step=(top+6*step-1)/(6*step)*step;
  unsigned unit=qhz(200)<10000000?1000:1000000;
  for(unsigned k=0;k<(old<0?2u:1u);k++){
    int x=117+k*242;
    unsigned i=k?meter.peak:meter.cursor,q=meter.q[i];
    if(old<0)grid_text(x,46,z?(k?"|Z| min (" S_OHM ")":"Marker |Z| (" S_OHM ")"):k?"Q max":"Marker",&aa_font_13,220,GRID_SECONDARY,AT_BG);
    grid_fill(x-113,55,226,25,AT_BG);
    if(z)plot_printf(buf,sizeof buf,meter.impedance[i]<1?"%.3qHz  %.3f":"%.3qHz  %.3F",
                     qhz(i),meter.impedance[i]);
    else if(q)plot_printf(buf,sizeof buf,"%.3qHz   %u.%u",qhz(i),q/10,q%10);
    else plot_printf(buf,sizeof buf,"%.3qHz   ---",qhz(i));
    grid_text(x,67,buf,&aa_font_22,226,k?breeze_theme.marker_auto:breeze_theme.marker_manual,AT_BG);
  }
  // Positions of 50 kHz, 200 kHz, 1, 5, 20 and 100 MHz on a log axis.
  static const uint16_t tick[]={0,79,170,262,341,432};
  if(old<0){
    if(z)grid_text(17,46,"|Z|, " S_OHM,&aa_font_13,34,GRID_SECONDARY,AT_BG);
    if(meter.mask==3)grid_fill(239,39,1,39,AT_RULE);
    for(unsigned i=0;i<=6;i++){
      unsigned t=i*step;
      plot_printf(buf,sizeof buf,t%10?"%u.%u":"%u",t/10,t%10);
      static const char *const ohms[]={".01",".1","1","10","100","1k","10k"};
      grid_text(17,250-i*160/6,z?ohms[i]:buf,&aa_font_13,34,GRID_SECONDARY,AT_BG);
    }
    if(full){
      static const char *const label[]={"50k","200k","1M","5M","20M","100M"};
      for(unsigned j=0;j<6;j++)
        grid_text(j==5?458:35+tick[j],265,label[j],&aa_font_13,44,GRID_SECONDARY,AT_BG);
    }else{
      for(unsigned i=0;i<=200;i+=40){
        unsigned f=(qhz(i)+unit/20)/(unit/10);
        plot_printf(buf,sizeof buf,f%10?"%u.%u":"%u",f/10,f%10);
        grid_text(35+qx(i),265,buf,&aa_font_13,52,GRID_SECONDARY,AT_BG);
      }
      grid_text(251,265,unit==1000?"kHz":"MHz",&aa_font_13,46,GRID_SECONDARY,AT_BG);
    }
  }
  // Same filtered L and units as LC Meter. Use disjoint halves of buf.
  const char *suffix;
  lc_format(buf+20,20,&suffix);
  plot_printf(buf,20,z?"C = %s %s":"L = %s %s",buf+20,suffix);
  int label_y=z?13:147;
  int label=216-aa_width(&aa_font_13,buf)/2;
  // 12 columns per DMA transfer. A missing sample breaks the line.
  _Static_assert(SPI_BUFFER_SIZE>=12*161,"Q strip too large");
  for(int l=0;l<433;l+=12){
    // With a fixed M2 only the old and new M1 strips need refreshing.
    if(old>=0 && abs(l-qx(old))>24 && abs(l-qx(meter.cursor))>24)continue;
    int w=l==432?1:12;
    lcd_bulk_finish();
    for(int j=0;j<w*161;j++)spi_buffer[j]=AT_GRAPH;
    for(int j=0;j<(full?6:11);j++)
      for(int y=0;y<=160;y++)breeze_graph_pixel(full?tick[j]:qx(20*j),y,l,w,161,breeze_theme.graph_grid);
    for(int j=0;j<=6;j++)
      for(int x=l;x<l+w;x++)breeze_graph_pixel(x,160-j*160/6,l,w,161,breeze_theme.graph_grid);
    int prev=-1;
    for(int i=0;i<=200;i++){
      int x=qx(i),v=meter.q[i],y=v?(z?161-v:160-v*160/(6*step)):-1;
      if(y>=0 && prev>=0 && x>=l && x<l+w+3)
        breeze_graph_line(qx(i-1),prev,x,y,l,w,161,AT_YELLOW,true);
      prev=y;
    }
    // Average 30% background opacity using the existing 4-bit alpha.
    // Composite before M1/M2 so neither marker is obscured.
    if(l+w>label-4 && l<436-label){
      for(int x=l;x<l+w;x++)if(x>=label-4 && x<436-label)
        for(int y=label_y-9;y<label_y+10;y++){
          pixel_t *dst=&spi_buffer[y*w+x-l];
          *dst=aa_mix(AT_BG,*dst,4+((x+y)&1));
        }
      response_overlay_text(l,w,161,label,label_y,buf,GRID_TEXT);
    }
    for(int k=1;k>=0;k--){
      int i=k?meter.peak:meter.cursor,x=qx(i)-X_MARKER_OFFSET;
      if(!meter.q[i])continue;
      if(x<0)x=0;
      if(x>433-MARKER_WIDTH)x=433-MARKER_WIDTH;
      if(x>=l+w || x+MARKER_WIDTH<=l)continue;
      int y=z?161-meter.q[i]:160-meter.q[i]*160/(6*step);
      bool reverse=y<Y_MARKER_OFFSET;
      if(!k && abs(qx(i)-qx(meter.peak))<2*MARKER_WIDTH && y+MARKER_HEIGHT<161)reverse=true;
      breeze_graph_marker(l,w,161,x,y,k+1,k?breeze_theme.marker_auto:breeze_theme.marker_manual,reverse);
    }
    lcd_bulk(35+l,90,w,161);
  }
  lcd_bulk_finish();
}

// Touch and initial placement choose the nearest sample. The lever skips
// holes in its direction, clamping an accelerated step at the last sample.
static int q_valid(int i,int dir){
  i=i<0?0:i>200?200:i;
  for(int d=0;d<=200;d++){
    if(dir<=0 && i>=d && meter.q[i-d])return i-d;
    if(dir>=0 && i+d<=200 && meter.q[i+d])return i+d;
  }
  if(dir){
    for(int j=i;j>=0 && j<=200;j-=dir)if(meter.q[j])return j;
  }
  return meter.peak;
}
static void q_move(int i){
  int old=meter.cursor;
  meter.cursor=q_valid(i,0);
  if(old!=meter.cursor)q_plot(old);
}
static void lc_action(unsigned i) {
  if(meter.plot){
    if(i==0){lc_enter(0);return;}
    if(i==1)meter.q_full=!meter.q_full;
    if(i==1 || i==2)q_request(i==2);
    if(i==3 && meter.ready)h4_capture_screen();
    lc_buttons();return;
  }
  if(i==3 && q_available()){
    meter.z_plot=meter.nominal<0;meter.plot=true;meter.q_full=false;meter.focus=4;
    menu_invalidate_display();
    breeze_header_begin(meter.z_plot?"LC Meter   /   |Z|(f)":"LC Meter   /   Plot Q",31);
    q_request(false);lc_buttons();return;
  }
  if(meter.choice){
    meter.choice=false;meter.focus=2;
    grid_fill(243,245,113,32,AT_BG);
    menu_tile_valid&=~(7u<<3);
    if(i==4)lc_reset_adapter();
    if(i!=2){lc_update();return;}
  }else if(i==2 && meter.cal && meter.mask==3 && !meter.errors){
    meter.choice=true;meter.focus=2;
    grid_fill(243,245,113,36,AT_BG);
    lc_choice_draw();return;
  }
  if(i==0){breeze_show_launcher();return;}
  if(i==1){
    if(!cable_cal_begin()){
      ui_message_box("LC Calibration","Check microSD",1500);lc_enter(0);return;
    }
    ui_mode=UI_MENU;menu_push_submenu(menu_cable_calibration);selection=0;
    menu_invalidate_display();menu_draw(-1);return;
  }
  if(i==2 && meter.cal){
    meter.zero=true;meter.ready=meter.residual=false;strcpy(meter.notice,"Checking contacts...");
    lc_update();
  }
}
static void lc_touch(int x,int y) {
  if(meter.plot){
    touch_wait_release();
    if(y>=282 && y<314 && x>=7 && x<474 && (x-7)%118<113){
      unsigned i=(x-7)/118;
      if(i==3 && !meter.ready)return;
      lc_action(i);
    }else if(meter.ready && x>=35 && x<=467 && y>=85 && y<=255){
      q_move(((x-35)*200+216)/432);
    }
    return;
  }
  if(meter.choice){
    unsigned i=5;
    if(x>=243 && x<356){
      if(y>=245 && y<277)i=4;
      if(y>=282 && y<314)i=2;
    }
    touch_wait_release();lc_action(i);return;
  }
  if(y<282||y>=314||x<7||x>=474||(x-7)%118>=113)return;
  unsigned i=(x-7)/118;
  if((i==2 && !meter.cal)||(i==3 && !q_available()))return;
  meter.focus=i;lc_buttons();touch_wait_release();lc_action(i);
}
static void lc_lever(uint16_t status){
  if(meter.plot){
    if(status&EVT_BUTTON_SINGLE_CLICK){lc_action(0);return;}
    if(!meter.ready)return;
    unsigned repeat=0;
    do{
      if(!(status&(EVT_UP|EVT_DOWN)))break;
      int step=1+(repeat++>>MARKER_SPEEDUP);
      int dir=status&EVT_UP?1:-1;
      q_move(q_valid(meter.cursor+dir*step,dir));
    }while((status=btn_wait_release())!=0);
    return;
  }
  if(status&EVT_BUTTON_SINGLE_CLICK){lc_action(meter.focus);return;}
  if(!(status&(EVT_UP|EVT_DOWN)))return;
  if(meter.choice){
    meter.focus=meter.focus==2?4:2;lc_choice_draw();return;
  }
  unsigned n=q_available()?4:meter.cal?3:2;
  meter.focus=(meter.focus+(status&EVT_UP?1:n-1))%n;lc_buttons();
}
static __attribute__((noinline)) bool lc_frame(void) {
  if(breeze_usb_storage_active()||operation_requested)return true;
  if(meter.plot){
    if(meter.q_pending){
      meter.q_pending=false;lc_refresh();
      if(meter.q_pending)return true; // Keep Scanning visible until input is handled.
      cable_sd_header=meter.cal;
      grid_fill(0,31,480,250,AT_BG);
      if(meter.ready){
        if(meter.mask!=3)grid_text(240,45,"No zero",&aa_font_13,76,GRID_SECONDARY,AT_BG);
        // The Full axis is logarithmic. Compare actual Hz across gaps.
        unsigned target=meter.q_target?meter.q_target:qhz(meter.cursor);
        if(!meter.q[meter.cursor] || qhz(meter.cursor)!=target){
          unsigned best=~0u;
          for(unsigned i=0;i<=200;i++)if(meter.q[i]){
            unsigned f=qhz(i),d=f>target?f-target:target-f;
            if(d<best){best=d;meter.cursor=i;}
          }
        }
        q_plot(-1);
      }
      else{
        grid_text(240,150,meter.notice[0]?meter.notice:meter.z_plot?"No valid |Z|":"No valid Q",&aa_font_22,460,GRID_TEXT,AT_BG);
      }
      lc_buttons();
    }
    breeze_header_status(false);return true;
  }
  if(meter.choice){breeze_header_status(false);return true;}
  uint32_t elapsed=chVTGetSystemTimeX()-meter.tick;
  if(!meter.first && !meter.zero && elapsed<(meter.ready?MS2ST(100):MS2ST(700))){
    breeze_header_status(false);return true;
  }
  meter.first=false;
  if(!meter.ready || meter.zero || meter.power!=current_props._power || meter.cycles>=150){
    lc_refresh();
    if(!meter.cal && meter.focus==2)meter.focus=1;
  }
  if(meter.ready){
    if(lc_track()){meter.change=0;++meter.cycles;}
    else if(!operation_requested && ++meter.change>=2){
      meter.ready=false;strcpy(meter.notice,"Scanning...");
    }
  }
  if(meter.focus==3 && !q_available())meter.focus=meter.cal?2:1;
  meter.tick=chVTGetSystemTimeX();
  lc_update();
  return true;
}
#pragma GCC pop_options
#undef meter
