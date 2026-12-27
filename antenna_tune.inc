/* Breeze H4: private presentation code, included only by ui.c.
 * All persistent samples are CPU-only. Only spi_buffer goes to the LCD. */
#define AT_BG (breeze_theme.background)
#define AT_GREEN (breeze_theme.band_text)
#define AT_YELLOW (breeze_theme.trace_1)
#define AT_GRAPH (breeze_theme.graph_background)
#define AT_BAND (breeze_theme.band_fill)
#define AT_INFO (breeze_theme.advice_background)
#define AT_RULE (breeze_theme.rule)

#include <stdlib.h>

#include "breeze_plot_memory.h"
// Only access these views when the Breeze UI owns the shared plot memory.
#define at (breeze_plot_memory.swr.tune)
#define mb (breeze_plot_memory.swr.multi)

// Only compact per-band results; the native measured[] buffer is reused.
// A zero frequency is never valid, 0 SWR means no valid sample, 500 = HIGH.
#define MB_HIGH 500u
#define MB_ROWS 6
#define MB_SCAN_BG (breeze_theme.scan_background)
#define MB_SELECT (breeze_theme.selection)
static void multi_start(uint32_t mask);
static void multi_resume(void);
static void multi_leave(void);
static bool multi_frame(bool completed);

static unsigned tune_display_limit(void){return file_view?at.file_limit:tune_limit;}
static int tune_marker_index(void){return file_view?at.file_marker:markers[0].index;}
static uint32_t tune_frequency(int i){
  if(!file_view)return getFrequency(i);
  breeze_response_sweep_t sw={{at.start,at.stop},at.n,0};
  return breeze_response_frequency(&sw,i);
}
static int tune_nearest(uint32_t f) {
  int a=0,b=sweep_points-1;
  while (a<b) {
    int m=(a+b)/2;
    if (getFrequency(m)<f) a=m+1; else b=m;
  }
  if (a && f<getFrequency(a) && getFrequency(a)-f>f-getFrequency(a-1)) --a;
  return a;
}
static void tune_move(int i) {
  if (i<0 || i>=sweep_points) return;
  set_marker_index(0,i);
  at.dirty=true;
}
// Zoom is temporary: keep the original band range and marker frequency.
static void tune_restore_range(void) {
  if (!plot_cache_breeze_owned() || at.zoom<=1) return;
  uint32_t f=getFrequency(markers[0].index);
  set_sweep_range(at.base_start,at.base_stop);
  tune_move(tune_nearest(f));
  at.zoom=1;
  at.zoom_change=false;
}
static void tune_zoom(void) {
  if(file_view)return;
  uint32_t f=getFrequency(markers[0].index);
  uint32_t span=at.base_stop-at.base_start;
  if (!span) return;
  unsigned zoom=breeze_next_zoom(at.zoom);
  uint32_t width=span/zoom;
  if (!width) {zoom=1;width=span;}
  // Center on M1 when possible, but never scan outside the original range.
  uint32_t lo=f-at.base_start>=width/2?f-width/2:at.base_start;
  if (lo>at.base_stop-width) lo=at.base_stop-width;
  set_sweep_range(lo,lo+width);
  tune_move(tune_nearest(f));
  at.zoom=zoom;
  at.zoom_change=true;
  at.fresh=true;
  at.ready=false;
  sweep_mode|=SWEEP_ONCE;
}
static void tune_open_single(void) {
  plot_cache_set_native(false);
  at.zoom=1;
  at.zoom_change=false;
  at.base_start=getFrequency(0);
  at.base_stop=getFrequency(sweep_points-1);
  selection=-1;
  ui_mode=UI_TUNE;
  grid_menu_visible=false;
  menu_invalidate_display();
  set_area_size(0,0);
  props_mode&=~(TD_MARKER_TRACK|DOMAIN_MODE);
  markers[0].enabled=true;
  active_marker=0;
  tune_move(tune_nearest(at.base_start+(at.base_stop-at.base_start)/2));
  if (!mb.detail) mode_disk_save(false);
  at.fresh=true;
  at.ready=false;
  sweep_mode|=SWEEP_ONCE; // preserve pause after the requested refresh
}
static void tune_open(uint16_t data) {
  (void)data;
  if (mode_active==H4_MODE_MULTI) {
    uint32_t mask=band_matches_plot() && !band_last_manual?band_last_mask:0;
    mode_disk_save(false); // save the aggregate range before temporary sweeps
    multi_start(mask);
  } else tune_open_single();
}
static bool tune_band_return(void) {
  if (!menu_current_level) return false;
#ifdef BREEZE_RESPONSE_UI
  if (menu_stack[menu_current_level-1]==menu_response) {
    menu_move_back(false);response_open();return true;
  }
#endif
  if (menu_stack[menu_current_level-1]!=menu_swr) return false;
  menu_move_back(false);
  tune_open(0);
  return true;
}
static void tune_menu(bool bands) {
  if(file_view){breeze_show_launcher();return;}
  tune_restore_range();
  if (mb.detail) {
    if (!bands) {multi_resume();return;}
    // Bands edits the original multi-band selection, not the temporary range.
    multi_leave();
  }
  ui_mode=UI_MENU;
  menu_invalidate_display();
  selection=-1;
  mode_open_actions();
  if (bands) menu_band_open_cb(mode_active==H4_MODE_SWR,NULL);
  menu_draw(-1);
}

// Shared by Tune and Response. Keep the plot visible during format selection.
enum { SAVE_BACK=1, SAVE_BMP, SAVE_S2P, SAVE_WAIT };
static H4_UI_CCM_ZERO uint8_t graph_save;
static void graph_save_draw(unsigned focus);
static void graph_save_touch(int x,int y);
static void graph_save_lever(uint16_t status);

static void tune_touch(int x,int y) {
  touch_wait_release();
  if(graph_save){graph_save_touch(x,y);return;}
  if(file_view){
    if(y>=178 && y<270 && x>=8 && x<472){
      at.file_marker=((x-8)*(at.n-1)+231)/463;at.dirty=true;
    }else if(y>=289 && y<315){
      if(x>=7 && x<238)breeze_show_launcher();
      else if(x>=243 && x<474)h4_capture_screen();
    }
    return;
  }
  if (y<289 || y>=315 || x<7 || x>=474 || (x-7)%118>=113) return;
  switch ((x-7)/118) {
    case 0: tune_menu(false); break;
    case 1: tune_menu(true); break;
    case 2: tune_zoom(); break;
    case 3: graph_save_draw(SAVE_BMP); break;
  }
}
static void tune_update(void);
static void tune_lever(uint16_t status) {
  if(graph_save){graph_save_lever(status);return;}
  if (status&EVT_BUTTON_SINGLE_CLICK) {tune_menu(false);return;}
  unsigned repeat=0;
  do {
    if (!(status&(EVT_UP|EVT_DOWN))) break;
    int i=tune_marker_index(),step=1+(repeat++>>MARKER_SPEEDUP);
    i+=(status&EVT_UP)?step:-step;
    if(file_view){at.file_marker=i<0?0:i>=at.n?at.n-1:i;tune_update();continue;}
    tune_move(i<0?0:i>=sweep_points?sweep_points-1:i);
    if (at.ready && at.n==sweep_points && at.start==getFrequency(0) &&
        at.stop==getFrequency(at.n-1)) tune_update();
  } while ((status=btn_wait_release())!=0);
}

static void at_text(int x,int cy,const char *s,const aa_font_t *font,pixel_t fg,pixel_t bg) {
  const unsigned char *p=(const unsigned char *)s;
  aa_line(font,p,p+strlen(s),x,cy-font->height/2,LCD_WIDTH,&fg,bg);
}
static void at_right(int right,int cy,int width,const char *s,pixel_t fg,pixel_t bg) {
  const aa_font_t *font=&aa_font_17;
  int w=aa_width(font,s);
  if (w>width) {font=&aa_font_13;w=aa_width(font,s);}
  if (w>width) {s="--";w=aa_width(font,s);}
  at_text(right-w,cy,s,font,fg,bg);
}

#include "fonts/swr_bold.h"

// Keep the existing SWR formatting. Use a single native 100px raster,
// reducing only strings that cannot fit. No new persistent RAM or framebuffer.
#define AT_DIGIT_X 7
#define AT_DIGIT_Y 31
#define AT_DIGIT_W 181
#define AT_DIGIT_H 110

static inline unsigned at_digit_ink(const uint8_t **p,unsigned *pending,unsigned *left,unsigned *ink) {
  if (!*left) {
    unsigned code=pair_next_run(p,pending,swr_pairs);
    *left=(code>>4)+1;
    *ink=code&15;
  }
  --*left;
  return *ink;
}

static void at_digit_draw(const aa_glyph_t *glyph,int x,int y,int w,int h,
                          const pixel_t *palette) {
  const uint8_t *p=swr_runs+glyph->offset;
  // Keep the second run across scan lines and DMA strip boundaries.
  unsigned pending=AA_NO_RUN,left=0,ink=0;
  int sw=glyph->width;
  if (w==sw && h==SWR_GLYPH_HEIGHT) {
    int rows=SPI_BUFFER_SIZE/w;
    for (int row=0;row<h;row+=rows) {
      int n=rows<h-row?rows:h-row;
      for (int j=0;j<w*n;++j) spi_buffer[j]=palette[at_digit_ink(&p,&pending,&left,&ink)];
      lcd_bulk(x,y+row,w,n);
    }
    return;
  }
  // Box-filter only reductions. Use two rows at the end of the existing
  // SPI buffer as scratch, outside every DMA transfer. No extra stack array.
  pixel_t *ends=spi_buffer+SPI_BUFFER_SIZE-2*w;
  pixel_t *sum=ends+w;
  int rows=SPI_BUFFER_SIZE/w-2;
  for (int c=0;c<w;++c) ends[c]=((c+1)*sw+w/2)/w;
  int sy=0;
  for (int row=0;row<h;row+=rows) {
    int n=rows<h-row?rows:h-row;
    for (int r=0;r<n;++r) {
      int sy_end=((row+r+1)*SWR_GLYPH_HEIGHT+h/2)/h;
      int count_y=sy_end-sy;
      memset(sum,0,w*sizeof(*sum));
      for (;sy<sy_end;++sy) {
        int sx=0;
        for (int c=0;c<w;++c) {
          unsigned acc=sum[c];
          for (;sx<ends[c];++sx) acc+=at_digit_ink(&p,&pending,&left,&ink);
          sum[c]=acc;
        }
      }
      for (int c=0;c<w;++c) {
        unsigned count=count_y*(ends[c]-(c?ends[c-1]:0));
        spi_buffer[r*w+c]=palette[(sum[c]+count/2)/count];
      }
    }
    lcd_bulk(x,y+row,w,n);
  }
}

static int at_digits_rect(const char *s,pixel_t color,int rx,int ry,int rw,int rh) {
  int n=strlen(s);
  if (!n || n>6) return rx;
  const aa_glyph_t *glyph[6];
  int natural=(n-1)*3;
  for (int i=0;i<n;++i) {
    unsigned id=s[i]=='.'?10:s[i]=='-'?11:(unsigned)(s[i]-'0');
    if (id>=12) return rx;
    glyph[i]=&swr_glyphs[id];
    natural+=glyph[i]->width;
  }
  int width=natural>rw?rw:natural;
  if (rh<SWR_GLYPH_HEIGHT && width>natural*rh/SWR_GLYPH_HEIGHT)
    width=natural*rh/SWR_GLYPH_HEIGHT;
  int height=(SWR_GLYPH_HEIGHT*width+natural/2)/natural;
  int x=rx+(rw-width)/2,y=ry+(rh-height)/2;
  pixel_t palette[16];
  aa_palette(palette,color,AT_BG);
  lcd_bulk_finish();
  if (x>rx) grid_fill(rx,ry,x-rx,rh,AT_BG);
  if (x+width<rx+rw)
    grid_fill(x+width,ry,rx+rw-x-width,rh,AT_BG);
  if (y>ry) grid_fill(x,ry,width,y-ry,AT_BG);
  if (y+height<ry+rh)
    grid_fill(x,y+height,width,ry+rh-y-height,AT_BG);
  int start=x,source=0;
  for (int i=0;i<n;++i) {
    if (i) {
      source+=3;
      int next=start+(source*width+natural/2)/natural;
      if (next>x) grid_fill(x,y,next-x,height,AT_BG);
      x=next;
    }
    source+=glyph[i]->width;
    int next=start+(source*width+natural/2)/natural;
    at_digit_draw(glyph[i],x,y,next-x,height,palette);
    x=next;
  }
  return x;
}

static void at_digits(const char *s,pixel_t color) {
  if (!menu_tile_changed(0,color,s)) return;
  at_digits_rect(s,color,AT_DIGIT_X,AT_DIGIT_Y,AT_DIGIT_W,AT_DIGIT_H);
}

static void tune_buttons(void) {
  static const char *const keys[]={S_LARROW " Back","Bands","Zoom","Save"};
  int w=file_view?231:113;
  for (int i=0;i<(file_view?2:4);i++) {
    int x=7+(w+5)*i;
    pixel_t bg=i?GRID_TILE:GRID_EXIT;
    grid_fill(x,289,w,26,AT_RULE);
    grid_fill(x+1,290,w-2,24,bg);
    char zoom_label[12];
    const char *key=file_view && i?"Save BMP":keys[i];
    if (i==2) {plot_printf(zoom_label,sizeof(zoom_label),"Zoom x%u",at.zoom);key=zoom_label;}
    grid_text(x+w/2,302,key,band_tile_font(key,110,22),110,GRID_TEXT,bg);
  }
}
static void tune_background(void) {
  grid_fill(0,0,480,320,AT_BG);
  breeze_header_begin("Antenna Tune",31);
  for(int i=0;i<4;i++)grid_fill(188,59+25*i,285,1,GRID_BORDER);
  tune_buttons();
  grid_fill(7,177,466,94,AT_RULE);
  grid_fill(8,178,464,92,AT_GRAPH);
}
static void tune_status(void) {
  breeze_header_status(false);
}
static void tune_row_marker(int x,int cy,int number,pixel_t color) {
  const uint8_t *plate=MARKER_BITMAP(0),*symbol=MARKER_BITMAP(number);
  const int stride=(MARKER_WIDTH+7)/8;
  const pixel_t ink=breeze_theme_marker_ink(color);
  lcd_bulk_finish();
  for (int r=0;r<MARKER_HEIGHT;++r) for (int c=0;c<MARKER_WIDTH;++c) {
    unsigned mask=0x80u>>(c%8);
    int k=r*stride+c/8;
    spi_buffer[r*MARKER_WIDTH+c]=(symbol[k]&mask)?ink:
                               (plate[k]&mask)?color:AT_BG;
  }
  lcd_bulk(x,cy-MARKER_HEIGHT/2,MARKER_WIDTH,MARKER_HEIGHT);
}
static void tune_row(int row,const char *name,const char *value) {
  if (!menu_tile_changed(3+row,tune_display_limit(),value)) return;
  int y=46+25*row;
  int width=aa_width(&aa_font_13,name);
  grid_fill(188,y-11,285,23,AT_BG);
  at_text(190,y,name,&aa_font_13,GRID_SECONDARY,AT_BG);
  if (row==0 || row==3) {
    tune_row_marker(190+width+4,y,row==0?2:1,row==0?breeze_theme.marker_auto:breeze_theme.marker_manual);
    width+=MARKER_WIDTH+4;
  }
  at_right(470,y,276-width,value,row==3?breeze_theme.marker_manual:GRID_TEXT,AT_BG);
}
// Keep the selected band identity while zoom changes the active sweep.
static bool tune_band_matches(void) {
  return !file_view && band_applied && band_last.start==at.base_start && band_last.stop==at.base_stop;
}
static int tune_band(void) {
  if (mb.detail) return mb.list[mb.selected];
  if (!tune_band_matches() || !band_last_mask || (band_last_mask&(band_last_mask-1))) return -1;
  for (unsigned i=0;i<band_count;++i)
    if (band_last_mask&(UINT32_C(1)<<i)) return (int)i;
  return -1;
}
static float tune_edge(uint32_t f) {
  if (f<at.start || f>at.stop) return 0;
  int i=tune_nearest(f);
  uint32_t fi=tune_frequency(i);
  if (fi==f) return at.value[i];
  int j=fi<f?i+1:i-1;
  if (j<0 || j>=at.n || !at.value[i] || !at.value[j]) return 0;
  return at.value[i]+(at.value[j]-at.value[i])*
      ((float)((int32_t)f-(int32_t)fi)/((int32_t)tune_frequency(j)-(int32_t)fi));
}
static uint32_t tune_cross(int i,int j,float limit) {
  uint32_t a=tune_frequency(i),b=tune_frequency(j);
  float k=(limit-at.value[i])/(at.value[j]-at.value[i]);
  return a<b?a+(uint32_t)((b-a)*k+0.5f):a-(uint32_t)((a-b)*k+0.5f);
}
static void tune_bandwidth(char *buf,int size,float limit) {
  int a=at.best,b=a;
  if (a<0 || at.value[a]>limit || at.start==at.stop) {strcpy(buf,"---");return;}
  while (a>0 && at.value[a-1] && at.value[a-1]<=limit) --a;
  while (b+1<at.n && at.value[b+1] && at.value[b+1]<=limit) ++b;
  bool left=a>0 && at.value[a-1],right=b+1<at.n && at.value[b+1];
  // At full span, report the measured lower bound if the band is clipped.
  // In zoomed views, an incomplete bandwidth remains unavailable.
  if (at.zoom>1 && (!left || !right)) {strcpy(buf,"---");return;}
  uint32_t lo=left?tune_cross(a,a-1,limit):tune_frequency(a);
  uint32_t hi=right?tune_cross(b,b+1,limit):tune_frequency(b);
  plot_printf(buf,size,"%s%qHz",left&&right?"":">=",hi-lo);
}
static void tune_advice(uint32_t target) {
  char action[32]="",why[42]="---";
  int i=at.best;
  // Do not infer antenna length from a boundary, clipped trace or multiple bands.
  if (i>0 && i<at.n-1 && target && at.value[i-1]>at.value[i] && at.value[i+1]>at.value[i] &&
      !(tune_band_matches() && (band_last_mask&(band_last_mask-1)))) {
    uint32_t best=tune_frequency(i);
    uint32_t delta=best<target?target-best:best-target;
    float percent=100.0f*delta/target;
    if (delta && percent<100 && percent>=0.05f)
      plot_printf(action,sizeof(action),"%s %.1f%%",best<target?"SHORTEN":"LENGTHEN",percent);
  }
  if (i>=0 && target) {
    uint32_t best=tune_frequency(i);
    uint32_t delta=best<target?target-best:best-target;
    if (delta) plot_printf(why,sizeof(why),"Minimum %qHz %s target",delta,best<target?"below":"above");
    else strcpy(why,"Minimum at target");
  }
  bool change=menu_tile_changed(7,0,action);
  if (menu_tile_changed(8,0,why) || change) {
    pixel_t bg=*action?AT_INFO:AT_BG;
    grid_fill(7,142,466,29,bg);
    if (*action) at_text(17,156,action,&aa_font_17,AT_YELLOW,bg);
    int w=aa_width(&aa_font_13,why);
    if (w+aa_width(&aa_font_17,action)<440)
      at_text(462-w,156,why,&aa_font_13,GRID_TEXT,bg);
  }
}
static int tune_x(uint32_t f) {
  return h4_band_plot_x((h4_range_t){at.start,at.stop},f,8,464);
}
static int tune_y(float v,float top) {
  if (!v || v>=top) return 0;
  return 90-(int)(90*(v-1)/(top-1)+0.5f);
}
// Render complete dirty columns into the existing DMA-capable LCD buffer.
// A column is never erased on the LCD before its replacement is ready.
#define AT_GX 8
#define AT_GY 178
#define AT_GW 464
#define AT_GH 92
#define AT_TILE_W (SPI_BUFFER_SIZE / AT_GH)
#define AT_TILES ((AT_GW + AT_TILE_W - 1) / AT_TILE_W)
#define AT_ALL_TILES ((UINT32_C(1) << AT_TILES) - 1)
_Static_assert(AT_TILES < 32 && AT_TILE_W * AT_GH <= SPI_BUFFER_SIZE,
               "Antenna graph tile size");

static uint32_t tune_tiles(int x0,int x1) {
  if (x0<AT_GX) x0=AT_GX;
  if (x1>=AT_GX+AT_GW) x1=AT_GX+AT_GW-1;
  if (x0>x1) return 0;
  unsigned a=(x0-AT_GX)/AT_TILE_W,b=(x1-AT_GX)/AT_TILE_W;
  return ((UINT32_C(1)<<(b-a+1))-1)<<a;
}
static uint32_t tune_marker_tiles(int i) {
  if (i<0 || i>=at.n) return 0;
  int x=tune_x(tune_frequency(i))-X_MARKER_OFFSET;
  return tune_tiles(x,x+MARKER_WIDTH-1);
}
static inline void tune_pixel(int x,int y,int left,int w,pixel_t color) {
  breeze_graph_pixel(x,y,left,w,AT_GH,color);
}
static inline void tune_segment(int x0,int y0,int x1,int y1,int left,int w) {
  breeze_graph_line(x0,y0,x1,y1,left,w,AT_GH,AT_YELLOW,true);
}
// Compose existing Atkinson glyphs in the tile rather than writing to LCD.
static void tune_graph_text(int left,int w,int x,int cy,const char *s,
                            const aa_font_t *font,pixel_t fg,pixel_t bg) {
  int y=cy-font->height/2;
  pixel_t palette[16];
  aa_palette(palette,fg,bg);
  for (; *s && x<left+w; ++s) {
    const aa_glyph_t *g=aa_glyph(font,(unsigned char)*s);
    if (x+g->width>left) {
      const uint8_t *p=font->data+g->offset;
      unsigned n=0,pending=AA_NO_RUN,count=g->width*font->height;
      while (n<count) {
        unsigned code=aa_next_run(&p,&pending),run=(code>>4)+1;
        if (run>count-n) break;
        while (run--) {
          tune_pixel(x+n%g->width,y+n/g->width,left,w,palette[code&15]);
          ++n;
        }
      }
    }
    x+=g->width;
  }
}
static int tune_first_x(int x) {
  int lo=0,hi=at.n;
  while (lo<hi) {
    int mid=(lo+hi)/2;
    if (tune_x(tune_frequency(mid))<x) lo=mid+1; else hi=mid;
  }
  return lo;
}
static void tune_graph_marker(int left,int w,int i,int number,pixel_t color,bool reverse) {
  if (i<0 || at.y[i]==255) return;
  int x=tune_x(tune_frequency(i))-X_MARKER_OFFSET;
  if (x>=left+w || x+MARKER_WIDTH<=left) return;
  breeze_graph_marker(left,w,AT_GH,x,at.y[i],number,color,reverse);
}
static float tune_graph_top(float limit) {
  float top=tune_scales[file_view?0:tune_scale]*0.1f;
  if (!top) {
    top=limit+0.5f;
    for (int i=0;i<at.n;i++) if (at.value[i]>top) top=at.value[i];
    top=(int)(top+0.999f);
  }
  return top;
}
static void tune_graph(int target,float limit) {
  float top=tune_graph_top(limit);
  int threshold=limit<=top?tune_y(limit,top):-1;
  bool full=menu_tile_changed(10,(threshold+1)*2+band_visibility.applied,"");
  uint32_t dirty=full?AT_ALL_TILES:0;
  for (int i=0;i<at.n;i++) {
    int y=at.value[i]?tune_y(at.value[i],top):255;
    if (!full && at.y[i]!=y) {
      int a=i?i-1:i,b=i+1<at.n?i+1:i;
      dirty|=tune_tiles(tune_x(tune_frequency(a)),tune_x(tune_frequency(b)));
    }
    at.y[i]=y;
  }
  if (dirty || at.graph_target!=target || at.graph_best!=at.best) {
    if (!full) {
      dirty|=tune_marker_tiles(at.graph_target)|tune_marker_tiles(at.graph_best);
      dirty|=tune_marker_tiles(target)|tune_marker_tiles(at.best);
    }
  }
  at.graph_target=target;
  at.graph_best=at.best;
  if (!dirty) return;

  // No extra persistent buffer: a mask identifies bands in the current view.
  uint32_t visible=h4_band_visible_mask(band_table,band_count,(h4_range_t){at.start,at.stop},band_visibility.applied);
  char label[12]="";
  if (threshold>=0) {
    if (tune_limits[tune_display_limit()]%10) plot_printf(label,sizeof(label),"%.1f:1",limit);
    else plot_printf(label,sizeof(label),"%u:1",tune_limits[tune_display_limit()]/10u);
    int label_end=12+aa_width(&aa_font_13,label);
    for (unsigned i=0;i<band_count;++i)
      if ((visible&(UINT32_C(1)<<i)) && tune_x(band_table[i].start)<label_end &&
          tune_x(band_table[i].stop)>=12) {label[0]=0;break;}
  }
  bool target_reverse=at.y[target]<MARKER_HEIGHT*2;
  bool best_reverse=at.best>=0 && at.y[at.best]<MARKER_HEIGHT*2;
  // Separate nearby markers vertically when there is room on the other side.
  if (at.best>=0 && at.y[target]!=255 && at.y[at.best]!=255 &&
      target_reverse==best_reverse &&
      abs(tune_x(tune_frequency(target))-tune_x(tune_frequency(at.best)))<MARKER_WIDTH &&
      abs((int)at.y[target]-(int)at.y[at.best])<MARKER_HEIGHT) {
    int y=at.y[at.best];
    if (best_reverse?y>=Y_MARKER_OFFSET:y+MARKER_HEIGHT<AT_GH)
      best_reverse=!best_reverse;
    else {
      y=at.y[target];
      if (target_reverse?y>=Y_MARKER_OFFSET:y+MARKER_HEIGHT<AT_GH)
        target_reverse=!target_reverse;
    }
  }
  lcd_bulk_finish();
  for (int tile=0;tile<AT_TILES;++tile) {
    if (!(dirty&(UINT32_C(1)<<tile))) continue;
    int left=AT_GX+tile*AT_TILE_W,w=AT_GX+AT_GW-left;
    if (w>AT_TILE_W) w=AT_TILE_W;
    breeze_graph_background(left,w,AT_GH,AT_GX,AT_GW,
                            (h4_range_t){at.start,at.stop},visible);
    for (unsigned i=0;i<band_count;++i) {
      if (!(visible&(UINT32_C(1)<<i))) continue;
      const h4_band_t *b=&band_table[i];
      int lo=tune_x(b->start),hi=tune_x(b->stop);
      if (lo>=left+w || hi<left) continue;
      const aa_font_t *font=&aa_font_13;
      if (hi-lo-8>=aa_width(&aa_font_17,b->name)) font=&aa_font_17;
      if (lo+5+aa_width(font,b->name)<=hi)
        tune_graph_text(left,w,lo+5,11,b->name,font,AT_GREEN,AT_BAND);
    }
    if (threshold>=0) {
      for (int x=left;x<left+w;++x)
        if ((x-AT_GX)%7<4 && x-(x-AT_GX)%7<470)
          tune_pixel(x,threshold,left,w,breeze_theme.limit_line);
      if (*label)
        tune_graph_text(left,w,12,threshold<17?threshold+9:threshold-9,
                        label,&aa_font_13,AT_GREEN,AT_GRAPH);
    }
    int i=tune_first_x(left);
    if (i>0) --i;
    for (;i<at.n;++i) {
      int x=tune_x(tune_frequency(i));
      if (at.y[i]!=255) {
        if (i && at.y[i-1]!=255 && x>=left)
          tune_segment(tune_x(tune_frequency(i-1)),at.y[i-1],x,at.y[i],left,w);
        else if (!i || at.y[i-1]==255) {
          tune_pixel(x,at.y[i],left,w,AT_YELLOW);
          tune_pixel(x,at.y[i]+1,left,w,AT_YELLOW);
        }
      }
      if (x>=left+w) break;
    }
    tune_graph_marker(left,w,at.best,2,breeze_theme.marker_auto,best_reverse);
    tune_graph_marker(left,w,target,1,breeze_theme.marker_manual,target_reverse);
    lcd_bulk(left,AT_GY,w,AT_GH);
  }
}
static void tune_update(void) {
  int m=tune_marker_index();
  if (m<0 || m>=at.n) return;
  at.dirty=false;
  char buf[52],label[24];
  float limit=tune_limits[tune_display_limit()]*0.1f;
  float v=at.value[m];
  if (!v) strcpy(buf,"---");
  else      plot_printf(buf,sizeof(buf),v<9.995f?"%.2f":"%.1f",v);
  // Match the displayed hundredths at color boundaries.
  unsigned hundredths=(unsigned)(v*100.0f+0.5f);
  unsigned threshold=10u*tune_limits[tune_display_limit()];
  pixel_t color=!v?GRID_SECONDARY:hundredths>threshold?breeze_theme.swr_bad:
                hundredths>(100u+threshold)/2?breeze_theme.swr_mid:breeze_theme.swr_good;
  at_digits(buf,color);
  if (at.best<0) strcpy(buf,"---");
  else plot_printf(buf,sizeof(buf),"%.2f at %qHz",at.value[at.best],tune_frequency(at.best));
  tune_row(0,"Best SWR",buf);
  if (tune_limits[tune_display_limit()]%10) plot_printf(label,sizeof(label),"%.1f:1 bandwidth",limit);
  else plot_printf(label,sizeof(label),"%u:1 bandwidth",tune_limits[tune_display_limit()]/10u);
  tune_bandwidth(buf,sizeof(buf),limit);
  tune_row(1,label,buf);
  float a=0,b=0;
  if (at.band>=0) {
    a=tune_edge(band_table[at.band].start);
    b=tune_edge(band_table[at.band].stop);
  }
  char edge_a[16]="---",edge_b[16]="---";
  if (a) plot_printf(edge_a,sizeof(edge_a),"%.2f",a);
  if (b) plot_printf(edge_b,sizeof(edge_b),"%.2f",b);
  plot_printf(buf,sizeof(buf),"%s / %s",edge_a,edge_b);
  tune_row(2,"Band edges",buf);
  uint32_t f=tune_frequency(m);
  plot_printf(buf,sizeof(buf),"%qHz",f);
  tune_row(3,"Target frequency",buf);
  tune_advice(f);
  tune_graph(m,limit);
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
}

// Multi Band SWR: one independent native sweep per selected band.
// Nominal band boundaries (not Expansion) define the minimum and HIGH.
static unsigned multi_segments(unsigned swr) {
  if (!swr || swr>300) return 0;
  if (swr<=120) return 5;
  if (swr<=150) return 4;
  if (swr<=200) return 3;
  if (swr<=250) return 2;
  return 1;
}
static void multi_mark(unsigned index) {mb.dirty|=UINT32_C(1)<<index;}
static void multi_reveal(unsigned index) {
  unsigned top=mb.top;
  if (index<top) top=index;
  if (index>=top+MB_ROWS) top=index-MB_ROWS+1;
  if (top!=mb.top) {mb.top=top;mb.full=true;}
}
static void multi_row(unsigned row) {
  unsigned i=mb.top+row;
  int y=32+40*row,cy=y+19;
  pixel_t bg=i==mb.scan?MB_SCAN_BG:AT_BG;
  grid_fill(3,y,464,39,i<mb.count?bg:AT_BG);
  grid_fill(3,y+39,464,1,AT_RULE);
  if (i>=mb.count) return;
  unsigned id=mb.list[i];
  const char *name=band_table[id].name;
  const aa_font_t *font=&aa_font_22;
  if (aa_width(font,name)>175) font=&aa_font_13;
  grid_text(12+aa_width(font,name)/2,cy,name,font,175,i==mb.selected?MB_SELECT:GRID_TEXT,bg);
  unsigned swr=mb.result[id].swr;
  if (swr>=MB_HIGH) {
    at_right(452,cy,140,"HIGH",BREEZE_STATUS_ORANGE,bg);
  } else if (swr) {
    unsigned n=multi_segments(swr);
    if (n) for (unsigned j=0;j<5;++j)
      grid_fill(193+j*16,y+13,12,12,j<n?breeze_theme.swr_segments:AT_RULE);
    char buf[28];
    plot_printf(buf,sizeof(buf),"%u.%02u",swr/100,swr%100);
    unsigned threshold=10u*tune_limits[tune_limit];
    pixel_t fg=swr>threshold?breeze_theme.swr_bad:swr>(100u+threshold)/2?breeze_theme.swr_mid:breeze_theme.swr_good;
    at_right(326,cy,52,buf,fg,bg);
    unsigned khz=(mb.result[id].frequency+500u)/1000u;
    plot_printf(buf,sizeof(buf),"%u.%03u MHz",khz/1000u,khz%1000u);
    at_right(452,cy,121,buf,GRID_TEXT,bg);
  } else at_right(452,cy,140,"---",GRID_SECONDARY,bg);
  if (i==mb.selected) {
    grid_fill(3,y,464,2,MB_SELECT);grid_fill(3,y+37,464,2,MB_SELECT);
    grid_fill(3,y,2,39,MB_SELECT);grid_fill(465,y,2,39,MB_SELECT);
  }
}
static void multi_draw(void) {
  if (mb.full) {
    // Only the list/scrollbar is repainted when scrolling, not the header/buttons.
    for (unsigned row=0;row<MB_ROWS;++row) multi_row(row);
    grid_fill(472,32,5,240,AT_BG);
    if (mb.count>MB_ROWS) {
      grid_fill(472,32,5,240,AT_RULE);
      int h=240*MB_ROWS/mb.count;
      int y=32+(240-h)*mb.top/(mb.count-MB_ROWS);
      grid_fill(472,y,5,h,GRID_SECONDARY);
    }
    if (!mb.count)
      grid_text(240,150,"Select bands in Bands / range",&aa_font_17,460,GRID_TEXT,AT_BG);
    mb.full=false;
  } else {
    for (unsigned row=0;row<MB_ROWS && mb.top+row<mb.count;++row)
      if (mb.dirty&(UINT32_C(1)<<(mb.top+row))) multi_row(row);
  }
  mb.dirty=0;
  breeze_header_status(false);
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
}
static void multi_background(void) {
  static const char *const keys[]={S_LARROW " Back","Up","Down","Open"};
  menu_invalidate_display();
  grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,AT_BG);
  breeze_header_begin("Multi Band SWR",31);
  for (int i=0;i<4;++i) {
    int x=7+118*i;
    pixel_t bg=i?GRID_TILE:GRID_EXIT;
    grid_fill(x,289,113,26,AT_RULE);
    grid_fill(x+1,290,111,24,bg);
    grid_text(x+57,302,keys[i],band_tile_font(keys[i],110,22),110,GRID_TEXT,bg);
  }
  mb.full=true;
  multi_draw();
}
static void multi_set_range(void) {
  const h4_band_t *b=&band_table[mb.list[mb.scan]];
  set_sweep_range(b->start,b->stop);
  mb.discard=true; // UI can run after a completed sweep of the previous range
  sweep_mode|=SWEEP_ONCE;
}
static void multi_start(uint32_t mask) {
  plot_cache_set_native(false);
  memset(&mb,0,sizeof(mb));
  mb.mask=mask;
  mb.original=(h4_range_t){get_sweep_frequency(ST_START),get_sweep_frequency(ST_STOP)};
  for (unsigned i=0;i<band_count;++i)
    if (mask&(UINT32_C(1)<<i)) mb.list[mb.count++]=i;
  mb.active=true;
  ui_mode=UI_MULTI;
  grid_menu_visible=false;
  selection=-1;
  set_area_size(0,0);
  props_mode&=~(TD_MARKER_TRACK|DOMAIN_MODE);
  if (mb.count) multi_set_range();
  multi_background();
}
static void multi_leave(void) {
  if (!plot_cache_breeze_owned() || !mb.active) return;
  if (mb.detail) tune_restore_range();
  mb.active=mb.detail=false;
  set_sweep_range(mb.original.start,mb.original.stop);
  sweep_mode|=SWEEP_ONCE;
}
static void multi_back(void) {
  multi_leave();
  ui_mode=UI_MENU;
  menu_invalidate_display();
  selection=-1;
  mode_open_actions();
  menu_draw(-1);
}
static void multi_resume(void) {
  mb.detail=false;
  ui_mode=UI_MULTI;
  multi_set_range();
  multi_background();
}
static void multi_open(void) {
  if (!mb.count) return;
  // Use the existing Expansion setting for detailed analysis, but keep the
  // aggregate profile untouched. Band edges remain the nominal limits.
  unsigned id=mb.list[mb.selected];
  h4_range_t r;
  if (!h4_band_range(band_table,band_count,UINT32_C(1)<<id,band_last_expansion,
                     FREQUENCY_MIN,FREQUENCY_MAX,&r)) return;
  mb.detail=true;
  set_sweep_range(r.start,r.stop);
  tune_open_single();
}
static void multi_select(unsigned i) {
  if (i>=mb.count) return;
  multi_mark(mb.selected);
  mb.selected=i;
  multi_mark(i);
  mb.manual=true; // do not move the list while a user navigates
  multi_reveal(i);
  multi_draw();
}
static void multi_step(int step) {
  if (!mb.count) return;
  int i=(int)mb.selected+step;
  if (i<0) i=0;
  if (i>=mb.count) i=mb.count-1;
  multi_select((unsigned)i);
}
static void multi_touch(int x,int y) {
  touch_wait_release();
  if (y>=32 && y<272 && x>=3 && x<467) {
    unsigned i=mb.top+(y-32)/40;
    if (i<mb.count) {
      // Tap a row to select; tap it again or Open to inspect it.
      if (i==mb.selected && mb.manual) multi_open();
      else multi_select(i);
    }
    return;
  }
  if (y<289 || y>=315 || x<7 || x>=474 || (x-7)%118>=113) return;
  switch ((x-7)/118) {
    case 0: multi_back();break;
    case 1: multi_step(-1);break;
    case 2: multi_step(1);break;
    case 3: multi_open();break;
  }
}
static void multi_lever(uint16_t status) {
  if (status&EVT_BUTTON_SINGLE_CLICK) {multi_open();return;}
  do {
    if (!(status&(EVT_UP|EVT_DOWN))) break;
    multi_step(status&EVT_UP?1:-1);
  } while ((status=btn_wait_release())!=0);
}
static void multi_collect(void) {
  unsigned id=mb.list[mb.scan];
  uint32_t best_bits=UINT32_MAX,frequency=0;
  for (int i=0;i<sweep_points;++i) {
    union {float f;uint32_t u;} v;
    v.f=trace_info_list[TRC_SWR].get_value_cb(i,measured[0][i]);
    // Accept positive infinity (open/short = HIGH), reject NaN/invalid data.
    // Bit tests are intentional in the -ffast-math firmware.
    if (v.u>=0x3f800000u && v.u<=0x7f800000u && v.u<best_bits) {
      best_bits=v.u;frequency=getFrequency(i);
    }
  }
  union {float f;uint32_t u;} best={.u=best_bits};
  unsigned swr=0;
  if (frequency) {
    if (best_bits>=0x40a00000u) swr=MB_HIGH;
    else {
      swr=(unsigned)(best.f*100.0f+0.5f);
      if (swr>=MB_HIGH) swr=MB_HIGH-1; // HIGH only at actual SWR >= 5.0
    }
  }
  mb.result[id].frequency=frequency;
  mb.result[id].swr=swr;
  multi_mark(mb.scan);
}
static bool multi_frame(bool completed) {
  if (!mb.count) {multi_draw();return true;}
  const h4_band_t *b=&band_table[mb.list[mb.scan]];
  if (get_sweep_frequency(ST_START)!=b->start || get_sweep_frequency(ST_STOP)!=b->stop) {
    multi_set_range();
  } else if (mb.discard) mb.discard=false;
  else if (completed) {
    multi_collect();
    mb.scan=(mb.scan+1)%mb.count;
    multi_mark(mb.scan);
    if (!mb.manual) multi_reveal(mb.scan);
    multi_set_range();
    // This range change happened after collecting the just-completed frame.
    // The next completed sweep is already the new band.
    mb.discard=false;
  }
  sweep_mode|=SWEEP_ONCE;
  multi_draw();
  return true;
}

// Run at the normal display dispatch point, after native sweep processing.
// Never use a partial sweep or the last frame from before a range change.
bool ui_tune_frame(bool completed) {
#ifdef BREEZE_USB
  if (breeze_usb_dialog_active()) return false;
#endif
#ifdef BREEZE_LC
  if (ui_mode==UI_LC) return lc_frame();
#endif
#ifdef BREEZE_RESPONSE_UI
  if(graph_save) {
    if(ui_mode!=UI_TUNE && ui_mode!=UI_RESPONSE)graph_save=0;
    else if(graph_save!=SAVE_WAIT)return true;
    else if(!completed){sweep_mode|=SWEEP_ONCE;return true;}
    else {
      // A touch may interrupt a sweep. Only export a complete pair of traces.
      graph_save=0;
      h4_save_numbered(true);
    }
  }
  if (ui_mode==UI_RESPONSE) return response_frame(completed);
#endif
#ifdef BREEZE_CABLE_UI
  if (ui_mode==UI_CABLE) return cable_frame(completed);
#endif
#ifdef BREEZE_TDR_UI
  if (ui_mode==UI_TDR) return tdr_frame(completed);
#endif
  if (ui_mode==UI_MULTI) return multi_frame(completed);
  if (ui_mode!=UI_TUNE) return false;
  bool range_changed=!file_view && (at.start!=getFrequency(0) || at.stop!=getFrequency(sweep_points-1) ||
                     at.n!=sweep_points);
  if (at.fresh || range_changed) {
    if (range_changed && !at.zoom_change) {
      at.zoom=1;
      at.base_start=getFrequency(0);
      at.base_stop=getFrequency(sweep_points-1);
      tune_move(tune_nearest(at.base_start+(at.base_stop-at.base_start)/2));
    }
    at.zoom_change=false;
    if(!file_view){
      at.start=getFrequency(0);at.stop=getFrequency(sweep_points-1);
      at.n=sweep_points;at.band=tune_band();
    }
    at.fresh=at.ready=false;
    menu_invalidate_display();
    tune_background();
    tune_status();
    char s[28];
    plot_printf(s,sizeof(s),"%qHz",at.start);
    at_text(7,280,s,&aa_font_13,GRID_SECONDARY,AT_BG);
    plot_printf(s,sizeof(s),"%qHz",at.stop);
    at_text(473-aa_width(&aa_font_13,s),280,s,&aa_font_13,GRID_SECONDARY,AT_BG);
    if(!file_view){sweep_mode|=SWEEP_ONCE;return true;}
  }
  tune_status();
  if (file_view?!at.ready:completed) {
    at.best=-1;
    for (int i=0;i<at.n;++i) {
      union {float f;uint32_t u;} v;
      v.f=file_view?at.value[i]:trace_info_list[TRC_SWR].get_value_cb(i,measured[0][i]);
      // Integer test is intentional: the firmware builds with -ffast-math.
      at.value[i]=(v.u>=0x3f800000u && v.u<0x7f800000u)?v.f:0;
      if (at.value[i] && (at.best<0 || v.f<at.value[at.best])) at.best=i;
    }
    // A minimum at a sweep boundary or adjacent to missing data is not resolved.
    if (at.best<=0 || at.best>=at.n-1 || !at.value[at.best-1] || !at.value[at.best+1])
      at.best=-1;
    at.ready=at.dirty=true;
  }
  if (at.ready && at.dirty) tune_update();
  if (!at.ready && !(sweep_mode&SWEEP_ENABLE)) sweep_mode|=SWEEP_ONCE;
  return true;
}
