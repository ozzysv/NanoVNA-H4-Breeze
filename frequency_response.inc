/* H4 dedicated Frequency Response screen. Included only by ui.c or the
 * host renderer harness. Uses the existing sweep data and LCD tile buffer. */
#define FR_X (response_is_loss()?46:29)
#define FR_Y 51
#define FR_W (response_is_loss()?374:response_s21_only()?444:422)
#define FR_H 210
#define FR_TILE_W (SPI_BUFFER_SIZE/FR_H)
#define FR_DETAIL_WIDTH 140
_Static_assert(FR_TILE_W>0, "Response tile must fit SPI buffer");
#define fr (breeze_plot_memory.response)

static bool response_is_antenna(void) {return file_view?(fr.live.graph>=BR_GRAPH_RX && fr.live.graph<=BR_GRAPH_SMITH):mode_active==H4_MODE_ANTENNA_ANALYSIS;}
static bool response_is_loss(void) {return file_view?fr.live.graph==BR_GRAPH_LOSS_S21:mode_active==H4_MODE_CABLE_LOSS;}
static bool response_s21_only(void) {return fr.live.graph==BR_GRAPH_S21_ONLY;}
static unsigned response_curves(void) {return response_is_loss() || response_s21_only()?1u:2u;}
static bool response_single_memory(void) {return response_curves()==1 || fr.live.graph==BR_GRAPH_SMITH;}
static h4_mode_id response_mode(void) {return response_is_loss()?H4_MODE_CABLE_LOSS:response_is_antenna()?H4_MODE_ANTENNA_ANALYSIS:H4_MODE_RESPONSE;}
static bool response_owned(void) {return response_is_antenna()?plot_cache_antenna_owned():plot_cache_response_owned();}
static bool response_is_s11_group(void) {return fr.live.graph==BR_GRAPH_SMITH;}
static float response_z0(void) {
#ifdef __VNA_Z_RENORMALIZATION__
  return current_props._portz;
#else
  return 50.0f;
#endif
}
static const char *response_name(unsigned graph,unsigned c) {
  if(graph>=BR_GRAPH_LOSS_S11)return c?"dB/100 m":graph==BR_GRAPH_LOSS_S21?"S21 Loss (dB)":"S11 Loss (dB)";
  static const char *const names[][2]={{"Resistance","Reactance"},{"S11 SWR","Reactance"},{"|Impedance|","Z Phase"},{"S11 Smith",""}};
  return graph<BR_GRAPH_COUNT?(c?response_second_names[graph]:"S21 LogMag"):names[graph-BR_GRAPH_COUNT][c];
}

static bool response_finite(float value) {
  uint32_t bits; memcpy(&bits,&value,sizeof(bits));
  return (bits&0x7f800000u)!=0x7f800000u;
}
static int response_x(unsigned i) {
  return FR_X+(int)((i*(FR_W-1)+(fr.live.points-1)/2)/(fr.live.points-1));
}
static unsigned response_policy(unsigned c) {
  if(response_is_loss())return BR_SCALE_AUTO_BOTH;
  if(file_view)return fr.file_scale[c];
  const h4_mode_range *r=h4_mode_range_for(response_mode());
  unsigned policy=c?r->swr_limit:r->swr_scale;
  return policy<BR_SCALE_COUNT?policy:BR_SCALE_DEFAULT;
}
static int response_y(float value,unsigned channel) {
  const breeze_response_axis_t *a=&fr.axis[channel];
  if (!response_finite(value) || value<a->lo || value>a->hi || a->hi<=a->lo) return -1;
  return (int)((response_is_loss()?value-a->lo:a->hi-value)/(a->hi-a->lo)*(FR_H-1)+0.5f);
}
static inline void response_pixel(int x,int y,int left,int w,pixel_t color) {
  breeze_graph_pixel(x,y,left,w,FR_H,color);
}
static inline void response_line(int x0,int y0,int x1,int y1,int left,int w,pixel_t color) {
  breeze_graph_line(x0,y0,x1,y1,left,w,FR_H,color,false);
}
static void response_overlay_font(int left,int w,int h,int x,int cy,const char *s,pixel_t fg,const aa_font_t *font) {
  int y=cy-font->height/2;
  for (;*s && x<left+w;++s) {
    const aa_glyph_t *g=aa_glyph(font,(unsigned char)*s);
    if (x+g->width>left) {
      const uint8_t *p=font->data+g->offset;
      unsigned n=0,pending=AA_NO_RUN,count=g->width*font->height;
      while (n<count) {
        unsigned code=aa_next_run(&p,&pending),run=(code>>4)+1;
        if (run>count-n) break;
        while (run--) {
          int px=x+n%g->width-left,py=y+n/g->width;
          if ((unsigned)px<(unsigned)w && (unsigned)py<(unsigned)h && (code&15)) {
            pixel_t *dst=&spi_buffer[py*w+px];
            *dst=aa_mix(fg,*dst,code&15);
          }
          ++n;
        }
      }
    }
    x+=g->width;
  }
}
static inline void response_overlay_text(int left,int w,int h,int x,int cy,const char *s,pixel_t fg) {
  response_overlay_font(left,w,h,x,cy,s,fg,&aa_font_13);
}
static void response_marker(int left,int w,unsigned channel) {
  int x=response_x(fr.marker)-X_MARKER_OFFSET;
  if (x>=left+w || x+MARKER_WIDTH<=left) return;
  int y=response_y(fr.value[channel][fr.marker],channel);
  if (y<0) return;
  breeze_graph_marker(left,w,FR_H,x,y,1,breeze_theme.marker_manual,y<Y_MARKER_OFFSET);
}
static unsigned response_analysis(void) {
  if(file_view)return fr.live.graph<BR_GRAPH_COUNT?fr.antenna_saved_analysis:BR_ANALYSIS_OFF;
  if(response_is_antenna() || response_is_loss()) return BR_ANALYSIS_OFF; // Filter analysis remains exclusive to Response
  unsigned a=h4_mode_view_for(H4_MODE_RESPONSE)->measure;
  return a<BR_ANALYSIS_COUNT?a:BR_ANALYSIS_OFF;
}
/* Same marker plate as M1, compact L/H/C and R/M glyphs (5x7).
 * Automatic markers never update the manual marker. */
static void response_auto_marker_xy(int left,int w,int x,int y,unsigned letter,bool reverse) {
  if(y<0)return;
  x-=X_MARKER_OFFSET;
  if (x>=left+w || x+MARKER_WIDTH<=left) return;
  y+=reverse?1:-Y_MARKER_OFFSET;
  const uint8_t *plate=reverse?MARKER_RBITMAP(0):MARKER_BITMAP(0);
  const pixel_t color=breeze_theme.marker_auto,ink=breeze_theme_marker_ink(color);
  static const uint8_t letters[5][7]={
    {16,16,16,16,16,16,31}, // L
    {17,17,17,31,17,17,17}, // H
    {14,17,16,16,16,17,14}, // C
    {30,17,17,30,20,18,17}, // R (RES)
    {17,27,21,21,17,17,17}  // M (MIN)
  };
  for (int r=0;r<MARKER_HEIGHT;++r) for (int c=0;c<MARKER_WIDTH;++c) {
    int k=r*((MARKER_WIDTH+7)/8)+c/8;
    if (plate[k]&(0x80u>>(c%8))) response_pixel(x+c,y+r,left,w,color);
  }
  int gx=x+(MARKER_WIDTH-5)/2,gy=y+(reverse?MARKER_HEIGHT-9:2);
  for(int r=0;r<7;++r) for(int c=0;c<5;++c)
    if(letters[letter][r]&(16u>>c)) response_pixel(gx+c,gy+r,left,w,ink);
}
static void response_auto_marker(int left,int w,uint32_t hz,int y,unsigned letter) {
  if (y<0 || hz<fr.live.range.start || hz>fr.live.range.stop) return;
  int x=FR_X+(int)(((float)(hz-fr.live.range.start)/(float)(fr.live.range.stop-fr.live.range.start))*(FR_W-1)+0.5f);
  response_auto_marker_xy(left,w,x,y,letter,y<Y_MARKER_OFFSET);
}
static void response_cut_marker(int left,int w,uint32_t hz,unsigned letter) {
  response_auto_marker(left,w,hz,response_y(fr.filter.level_db,0),letter);
}
static void response_cut_label(char *s,unsigned size,const char *name,bool valid,uint32_t hz) {
  if(valid) plot_printf(s,size,"%s: %qHz",name,hz);
  else plot_printf(s,size,"%s: ---",name);
}
/* Memory uses its own sweep frequencies, not the live sample indices.
 * Draw native saved segments so a narrow saved resonance is not lost
 * when the current sweep uses fewer points. */
static bool response_memory_matches(void) {
  if(response_is_s11_group() && (fr.stored.range.start!=fr.live.range.start || fr.stored.range.stop!=fr.live.range.stop))return false;
  return fr.memory_valid && fr.memory_visible && fr.stored.points>=2 &&
         fr.stored.points<=BR_POINTS_MAX && fr.stored_trace<2 &&
         breeze_response_memory_compatible(fr.stored.graph,fr.live.graph,fr.stored_trace) &&
         fr.stored.range.start<fr.stored.range.stop &&
         fr.live.range.start<fr.live.range.stop &&
         fr.stored.range.start<=fr.live.range.stop && fr.stored.range.stop>=fr.live.range.start;
}
static const char *response_memory_name(void) {
  return fr.stored.graph==BR_GRAPH_SMITH?"S11 (complex)":response_name(fr.stored.graph,fr.stored_trace);
}
static float response_memory_x(uint32_t hz) {
  float offset=hz>=fr.live.range.start?(float)(hz-fr.live.range.start):-(float)(fr.live.range.start-hz);
  return FR_X+offset*(FR_W-1)/(float)(fr.live.range.stop-fr.live.range.start);
}
static void response_memory_draw(int left,int w) {
  if(!response_memory_matches()) return;
  const breeze_response_sweep_t *s=&fr.stored;
  unsigned c=fr.stored_trace;
  unsigned kind=breeze_response_kind(s->graph,c);
  // Binary search for the first segment intersecting this tile, with a
  // one-pixel guard for the rounded coordinates used by the rasterizer.
  unsigned lo=1,hi=s->points;
  while(lo<hi) {
    unsigned mid=(lo+hi)/2;
    if(response_memory_x(breeze_response_frequency(s,mid))<left-1)lo=mid+1;
    else hi=mid;
  }
  for(unsigned i=lo;i<s->points;++i) {
    uint32_t fa=breeze_response_frequency(s,i-1),fb=breeze_response_frequency(s,i);
    if(fb<fr.live.range.start)continue;
    if(fa>fr.live.range.stop)break;
    float xa=response_memory_x(fa),xb=response_memory_x(fb);
    if(xa>=left+w+1)break;
    float a=fr.memory[i-1],b=fr.memory[i];
    if(!response_finite(a)||!response_finite(b))continue;
    if(kind==BR_VALUE_SWR && (a<1.0f||b<1.0f))continue;
    // As with the live curve, do not draw a false line across the phase seam.
    if(kind==BR_VALUE_PHASE && (a-b>180.0f||b-a>180.0f))continue;
    if(fa<fr.live.range.start) {
      if(!breeze_response_memory_at(&fr,fr.live.range.start,&a))continue;
      xa=FR_X;
    }
    if(fb>fr.live.range.stop) {
      if(!breeze_response_memory_at(&fr,fr.live.range.stop,&b))continue;
      xb=FR_X+FR_W-1;
    }
    if(!breeze_response_clip(&fr.axis[c],&xa,&a,&xb,&b))continue;
    int y0=response_y(a,c),y1=response_y(b,c);
    if(y0>=0 && y1>=0)response_line((int)(xa+0.5f),y0,(int)(xb+0.5f),y1,left,w,breeze_theme.trace_memory);
  }
}
// S11 group: the circular chart occupies the full height below the header.
// The controls overlay the bottom without ever resizing the graph.
#define S11_TOP 36
#define S11_H (LCD_HEIGHT-S11_TOP)
#define SMITH_R 139
#define SMITH_CX (LCD_WIDTH/2)
#define SMITH_CY SMITH_R
#define S11_SIDE 100
#define SMITH_AXIS_SIDE 90
#define SMITH_DETAIL_BOTTOM 158
#define S11_TIMEOUT MS2ST(5000)
#define S11_BUTTON_Y 282
#define SMITH_FREQ_Y 308
#define SMITH_FREQ_MARGIN 10
// A single CPU-only virtual timer wakes the existing sweep/UI thread. It
// never touches the display, SPI, measurement buffers or calibration in ISR.
// Zero-initialized timer has func == NULL (unarmed) in ChibiOS.
static H4_UI_CCM_ZERO virtual_timer_t s11_timer;
static void response_s11_timer_cb(void *arg) {
  (void)arg;
  if(ui_mode==UI_RESPONSE && response_is_antenna() && (file_view || plot_cache_antenna_owned()) &&
     response_is_s11_group() && fr.s11_controls)
    operation_requested|=OP_UI_TIMER;
}
static void response_s11_show_controls(void) {
  fr.s11_controls=true;
  fr.s11_touch_ticks=chVTGetSystemTimeX();
  chVTSet(&s11_timer,S11_TIMEOUT,response_s11_timer_cb,NULL);
}
static void response_s11_hide_controls(void) {
  if(fr.s11_controls){fr.s11_controls=false;fr.smith_restore_bottom=true;chVTReset(&s11_timer);}
}
_Static_assert(SPI_BUFFER_SIZE/S11_H>0,"S11 tile fits");
_Static_assert(S11_SIDE*18<=SPI_BUFFER_SIZE,"Smith label row fits");
_Static_assert(S11_SIDE<SMITH_CX-SMITH_R,"Smith label margin outside chart");
static void response_buttons_draw(void);
/* Integer Smith impedance grid, normalized to the port reference. The
 * squared-distance band is approximately one pixel wide. No sqrt per pixel.
 * Same principal circles as the classic plot, but independent geometry. */
static bool response_smith_grid(int x,int y) {
  const int r=SMITH_R;
  int d=x*x+y*y;
  if(d>r*r+r)return false;
  if(d>=r*r-r || y==0)return true;
  if(y<0)y=-y;
  if(x>=0) {
    if(x>=r/2) {
      int v=d-2*r*x-r*y+r*r+r/2;
      if((unsigned)v<=(unsigned)r)return true;
      v=d-(3*r/2)*x+r*r/2+r/4;
      if(v<0)return false;
      if(v<=r/2)return true;
    }
    int v=d-2*r*x-2*r*y+r*r+r;
    if((unsigned)v<=(unsigned)(2*r))return true;
    v=d-r*x+r/2;
    if(v<0)return false;
    if(v<=r)return true;
  }
  int v=d-2*r*x-4*r*y+r*r+2*r;
  if((unsigned)v<=(unsigned)(4*r))return true;
  v=d-(r/2)*x-r*r/2+3*r/4;
  return (unsigned)v<=(unsigned)(3*r/2);
}
// Fixed SWR=2 reference: |Gamma|=1/3, rounded to the nearest pixel.
// A dashed one-pixel midpoint circle is composed into each intersecting
// tile, above the grid but below measured/memory curves and M1.
#define SMITH_SWR2_R ((SMITH_R+1)/3)
static void response_smith_swr2(int left,int w,int h,pixel_t color) {
  const int r=SMITH_SWR2_R;
  if(left>SMITH_CX+r || left+w<=SMITH_CX-r)return;
  int x=r,y=0,err=1-r;
  while(x>=y) {
    if(y%7<4) {
      for(int sx=-1;sx<=1;sx+=2)for(int sy=-1;sy<=1;sy+=2) {
        breeze_graph_pixel(SMITH_CX+sx*x,SMITH_CY+sy*y,left,w,h,color);
        breeze_graph_pixel(SMITH_CX+sx*y,SMITH_CY+sy*x,left,w,h,color);
      }
    }
    ++y;
    if(err<0)err+=2*y+1;
    else {--x;err+=2*(y-x)+1;}
  }
}
static bool response_smith_xy(float re,float im,int *x,int *y) {
  return breeze_smith_xy(re,im,SMITH_CX,SMITH_CY,SMITH_R,x,y);
}
static void response_smith_trace(int left,int w,const float *re,const float *im,unsigned n,pixel_t color) {
  int x0=0,y0=0;bool prev=false;
  for(unsigned i=0;i<n;++i) {
    int x=0,y=0;bool valid=response_smith_xy(re[i],im[i],&x,&y);
    if(valid) {
      if(prev) {
        int a=x0,b=y0,c=x,d=y;
        if(a>c){a=x;b=y;c=x0;d=y0;}
        if(c>=left && a<left+w)breeze_graph_line(a,b,c,d,left,w,S11_H,color,false);
      } else breeze_graph_pixel(x,y,left,w,S11_H,color);
    }
    x0=x;y0=y;prev=valid;
  }
}
// Compose a complete text row, including its background, in the existing
// LCD tile buffer. Never erase a visible label before sending its new pixels.
static void response_smith_row(int left,int w,int x,int mid_y,const char *text,pixel_t fg,const aa_font_t *font) {
  // Fixed row height prevents stale pixels when the font falls back.
  const int h=aa_font_17.height;
  lcd_bulk_finish();
  for(int i=0;i<w*h;++i)spi_buffer[i]=breeze_theme.background;
  response_overlay_font(left,w,h,x,h/2,text,fg,font);
  lcd_bulk(left,mid_y-h/2,w,h);
}
static void response_smith_label(int left,int mid_y,const char *text,pixel_t fg) {
  const int w=S11_SIDE;
  const aa_font_t *font=&aa_font_17;
  int tw=aa_width(font,text);
  if(tw>w){font=&aa_font_13;tw=aa_width(font,text);}
  if(tw>w)tw=w;
  response_smith_row(left,w,left+(w-tw)/2,mid_y,text,fg,font);
}
static void response_smith_labels(void) {
  char text[32];
  const int right=LCD_WIDTH-S11_SIDE;
  bool full=!fr.smith_labels_valid,mem=response_memory_matches();
  if(full) {
    response_smith_label(0,48,"S11 Smith",breeze_theme.trace_1);
    plot_printf(text,sizeof(text),"Z0: %.0f Ohm",response_z0());
    response_smith_label(0,68,text,GRID_SECONDARY);
    // Mark the short/open ends of the impedance axis in the grid color.
    response_smith_row(3,SMITH_AXIS_SIDE-6,SMITH_AXIS_SIDE-3-aa_width(&aa_font_13,"0 Ohm"),
                       S11_TOP+SMITH_CY,"0 Ohm",breeze_theme.graph_grid,&aa_font_13);
    at_text(LCD_WIDTH-SMITH_AXIS_SIDE+3,S11_TOP+SMITH_CY,S_INFINITY,&aa_font_22,
            breeze_theme.graph_grid,breeze_theme.background);
    response_smith_label(right,48,file_view?"M1":"M1 >",breeze_theme.marker_manual);
    response_smith_label(right,88,"MHz",GRID_SECONDARY);
    response_smith_label(right,148,"Ohm",GRID_SECONDARY);
  }
  if(full || mem!=fr.smith_label_memory) {
    response_smith_label(0,88,mem?"MEM":"",breeze_theme.trace_memory);
    fr.smith_label_memory=mem;
  }
  uint32_t hz=fr.ready?breeze_response_frequency(&fr.live,fr.marker):0;
  breeze_antenna_detail_t d;
  float a[2]={fr.value[0][fr.marker],fr.value[1][fr.marker]};
  bool valid=hz && breeze_response_antenna_detail(a,response_z0(),hz,&d);
  for(unsigned i=0;i<3;++i) {
    if(i==0) {
      if(hz)plot_printf(text,sizeof(text),"%u.%06u",hz/1000000u,hz%1000000u);else strcpy(text,"---");
    } else if(valid)plot_printf(text,sizeof(text),i==1?"R: %.2F":"X: %.2F",i==1?d.r:d.x);
    else strcpy(text,i==1?"R: ---":"X: ---");
    if(full || strcmp(text,fr.smith_label[i])) {
      response_smith_label(right,i==0?68:i==1?108:128,text,i==0?breeze_theme.marker_manual:breeze_theme.trace_1);
      strcpy(fr.smith_label[i],text);
    }
  }
  fr.smith_labels_valid=true;
}
static void response_s11_draw(void) {
  const int h=S11_H,tile=SPI_BUFFER_SIZE/S11_H;
  pixel_t bg=breeze_theme.background;
  // Reuse the theme's existing limit role, softened toward the grid.
  const pixel_t limit=aa_mix(breeze_theme.limit_line,breeze_theme.graph_grid,8);
  lcd_bulk_finish();
  // Only restore the two margins actually covered by the temporary strip.
  // The graph tiles below restore the central part of the strip themselves.
  bool restore=fr.smith_restore_bottom && !fr.s11_controls;
  if(restore) {
    grid_fill(0,S11_BUTTON_Y,S11_SIDE,LCD_HEIGHT-S11_BUTTON_Y,bg);
    grid_fill(LCD_WIDTH-S11_SIDE,S11_BUTTON_Y,S11_SIDE,LCD_HEIGHT-S11_BUTTON_Y,bg);
    fr.smith_restore_bottom=false;
  }
  int shown=fr.s11_controls?S11_BUTTON_Y-S11_TOP:h;
  char start[28],stop[28];int stop_x=0;
  if(!fr.s11_controls) {
    plot_printf(start,sizeof(start),"%qHz",fr.live.range.start);
    plot_printf(stop,sizeof(stop),"%qHz",fr.live.range.stop);
    stop_x=LCD_WIDTH-SMITH_FREQ_MARGIN-aa_width(&aa_font_17,stop);
    // The frequency labels straddle the side margins and central tiles.
    // Paint the margin portions only on entry or after hiding controls.
    if(restore || !fr.smith_labels_valid) {
      response_smith_row(0,S11_SIDE,SMITH_FREQ_MARGIN,SMITH_FREQ_Y,start,GRID_SECONDARY,&aa_font_17);
      response_smith_row(LCD_WIDTH-S11_SIDE,S11_SIDE,stop_x,SMITH_FREQ_Y,stop,GRID_SECONDARY,&aa_font_17);
    }
  }
  for(int left=S11_SIDE;left<LCD_WIDTH-S11_SIDE;left+=tile) {
    int w=LCD_WIDTH-S11_SIDE-left;if(w>tile)w=tile;
    for(int y=0;y<shown;++y)for(int x=left;x<left+w;++x)
      spi_buffer[y*w+x-left]=response_smith_grid(x-SMITH_CX,y-SMITH_CY)?breeze_theme.graph_grid:bg;
    response_smith_swr2(left,w,shown,limit);
    if(fr.ready) {
      if(response_memory_matches())response_smith_trace(left,w,fr.memory,fr.smith_memory_im,fr.stored.points,breeze_theme.trace_memory);
      response_smith_trace(left,w,fr.value[0],fr.value[1],fr.live.points,breeze_theme.trace_1);
      int x,y;
      if(response_smith_xy(fr.value[0][fr.marker],fr.value[1][fr.marker],&x,&y))
        breeze_graph_marker(left,w,h,x-X_MARKER_OFFSET,y,1,breeze_theme.marker_manual,y<Y_MARKER_OFFSET);
    }
    // Composite the remaining parts of the range labels into the same
    // tile before transfer, never erase/redraw them in a separate pass.
    if(!fr.s11_controls) {
      response_overlay_font(left,w,h,SMITH_FREQ_MARGIN,SMITH_FREQ_Y-S11_TOP,start,GRID_SECONDARY,&aa_font_17);
      response_overlay_font(left,w,h,stop_x,SMITH_FREQ_Y-S11_TOP,stop,GRID_SECONDARY,&aa_font_17);
    }
    lcd_bulk(left,S11_TOP,w,shown);
  }
  response_smith_labels();
}
/* Explicit length units: %F already includes an SI prefix. */
static void response_loss_length_text(char *text,const char *label,float length) {
  if(length<1.0f)plot_printf(text,28,"%s%.1f mm",label,length*1000.0f);
  else if(length<1000.0f)plot_printf(text,28,"%s%.3f m",label,length);
  else plot_printf(text,28,"%s%.4Fm",label,length);
}
static void response_rect_graph_draw(void) {
  char labels[3][28];
  int label_width=0;
  unsigned label_count=response_s21_only()?2:3;
  if (fr.ready) {
    plot_printf(labels[0],sizeof(labels[0]),response_is_antenna() && !file_view?"M1: %qHz >":"M1: %qHz",breeze_response_frequency(&fr.live,fr.marker));
    for (unsigned c=0;c<response_curves();++c) {
      float v=fr.value[c][fr.marker];
      unsigned kind=breeze_response_kind(fr.live.graph,c);
      const char *unit=kind==BR_VALUE_DB?"dB":kind==BR_VALUE_PHASE?"deg":kind==BR_VALUE_SWR?"SWR":"Ohm";
      if (response_finite(v)) plot_printf(labels[c+1],sizeof(labels[0]),"%.2f %s",v,unit);
      else strcpy(labels[c+1],"---");
    }
    if(!response_is_loss())for (unsigned i=0;i<label_count;++i) {
      int n=aa_width(&aa_font_13,labels[i]);if (n>label_width) label_width=n;
    }
  } else {
    strcpy(labels[0],"M1: ---");strcpy(labels[1],"---");strcpy(labels[2],"---");
    label_width=aa_width(&aa_font_13,labels[0]);
  }
  if(response_is_loss()) {
    if(fr.ready && response_finite(fr.value[0][fr.marker])) {
      plot_printf(labels[1],sizeof(labels[1]),"%.2f dB",fr.value[0][fr.marker]);
      if(fr.loss_length>0)plot_printf(labels[2],sizeof(labels[2]),"%.2f dB/100 m",fr.value[0][fr.marker]*100.0f/fr.loss_length);
      else labels[2][0]=0;
    } else {strcpy(labels[1],"---");labels[2][0]=0;}
    for(unsigned i=0;i<3;++i){int n=aa_width(&aa_font_13,labels[i]);if(n>label_width)label_width=n;}
  }
  if(response_is_antenna() && label_width<FR_DETAIL_WIDTH)label_width=FR_DETAIL_WIDTH;
  char analysis_labels[5][28];
  unsigned analysis=response_analysis(), analysis_rows=0;
  int analysis_width=0;
  unsigned cuts=fr.ready?fr.filter.valid:0;
  unsigned ant=response_is_antenna()?(file_view?fr.antenna_saved_analysis:antenna_analysis()):0;
  bool res=fr.ready && fr.antenna.res.hz, min=fr.ready && fr.antenna.min.hz;
  if(response_is_loss()) {
    const h4_mode_range *r=h4_mode_range_for(H4_MODE_CABLE_LOSS);
    if(file_view){
      if(fr.loss_length>0)response_loss_length_text(analysis_labels[analysis_rows++],"Length: ",fr.loss_length);
    }else if(fr.loss_cal!=BREEZE_CAL_OK && fr.loss_cal!=BREEZE_CAL_INT)
      strcpy(analysis_labels[analysis_rows++],"Full CAL required");
    else if(r->swr_scale!=H4_LENGTH_NONE) {
      if(fr.loss_length>0)response_loss_length_text(analysis_labels[analysis_rows++],r->swr_scale==H4_LENGTH_AUTO?"Est. length: ":"Length: ",fr.loss_length);
#ifdef BREEZE_ADAPTIVE_SD
      else if(fr.loss_sd==BR_SD_ABORTED)strcpy(analysis_labels[analysis_rows++],"Search cancelled");
#endif
      else strcpy(analysis_labels[analysis_rows++],fr.loss_length_attempted||r->swr_scale==H4_LENGTH_MANUAL?"Length unavailable":"Measuring length...");
#ifdef BREEZE_ADAPTIVE_SD
      if(fr.loss_sd==BR_SD_USED && fr.loss_length>0)strcpy(analysis_labels[analysis_rows++],"Length: Adv. CAL");
#endif
      if(r->swr_scale==H4_LENGTH_AUTO && r->swr_limit) {
        float max=breeze_cable_s21_limit(fr.base,fr.live.points,h4_cable_vf_percent(velocity_factor,r));
        response_loss_length_text(analysis_labels[analysis_rows++],"Phase limit: ",max);
      }
    }
  } else if(ant) {
    const breeze_antenna_point_t *r=&fr.antenna.res,*m=&fr.antenna.min;
    if(ant&H4_ANT_ANALYSIS_RES) {
      response_cut_label(analysis_labels[analysis_rows++],28,"RES",res,r->hz);
      if(res)plot_printf(analysis_labels[analysis_rows++],28,"R: %.1F SWR: %.2F",r->r,r->swr);
    }
    if(ant&H4_ANT_ANALYSIS_MIN) {
      response_cut_label(analysis_labels[analysis_rows++],28,"MIN",min,m->hz);
      if(min) {
        plot_printf(analysis_labels[analysis_rows++],28,"R: %.1F X: %.1F",m->r,m->x);
        plot_printf(analysis_labels[analysis_rows++],28,"SWR: %.2F",m->swr);
      }
    }
  } else if(analysis==BR_ANALYSIS_BPF || analysis==BR_ANALYSIS_BSF) {
    response_cut_label(analysis_labels[0],sizeof(analysis_labels[0]),"FL",cuts&BR_CUT_LOW,fr.filter.low_hz);
    response_cut_label(analysis_labels[1],sizeof(analysis_labels[1]),"FH",cuts&BR_CUT_HIGH,fr.filter.high_hz);
    bool bw=cuts==(BR_CUT_LOW|BR_CUT_HIGH) && fr.filter.high_hz>fr.filter.low_hz;
    response_cut_label(analysis_labels[2],sizeof(analysis_labels[2]),"BW",bw,bw?fr.filter.high_hz-fr.filter.low_hz:0);
    analysis_rows=3;
  } else if(analysis==BR_ANALYSIS_LPF || analysis==BR_ANALYSIS_HPF) {
    bool low=analysis==BR_ANALYSIS_HPF;
    response_cut_label(analysis_labels[0],sizeof(analysis_labels[0]),"Fc",cuts&(low?BR_CUT_LOW:BR_CUT_HIGH),low?fr.filter.low_hz:fr.filter.high_hz);
    analysis_rows=1;
  }
  for(unsigned i=0;i<analysis_rows;++i) {
    int n=aa_width(&aa_font_13,analysis_labels[i]);if(n>analysis_width)analysis_width=n;
  }
  const int right=FR_X+FR_W-5,overlay_top=FR_H-5-16*label_count;
  const int analysis_left=FR_X+5,analysis_top=FR_H-5-16*analysis_rows;
  unsigned opacity=(breeze_theme.overlay_opacity*15u+50u)/100u;
  if (opacity>15) opacity=15;
  uint32_t visible=response_is_loss()?0:h4_band_visible_mask(band_table,band_count,fr.live.range,band_visibility.applied);
  lcd_bulk_finish();
  for (int left=FR_X;left<FR_X+FR_W;left+=FR_TILE_W) {
    int w=FR_X+FR_W-left;if (w>FR_TILE_W) w=FR_TILE_W;
    breeze_graph_background(left,w,FR_H,FR_X,FR_W,fr.live.range,visible);
    for (int i=0;i<=10;++i) {
      int x=FR_X+(FR_W-1)*i/10;
      if (x>=left && x<left+w) for (int y=0;y<FR_H;++y) response_pixel(x,y,left,w,breeze_theme.graph_grid);
    }
    for (int i=0;i<=6;++i) {
      int y=(FR_H-1)*i/6;
      for (int x=left;x<left+w;++x) response_pixel(x,y,left,w,breeze_theme.graph_grid);
    }
    for (unsigned i=0;i<band_count;++i) {
      if (!(visible&(UINT32_C(1)<<i))) continue;
      int lo=h4_band_plot_x(fr.live.range,band_table[i].start,FR_X,FR_W);
      int hi=h4_band_plot_x(fr.live.range,band_table[i].stop,FR_X,FR_W);
      if (lo>=left+w || hi<left) continue;
      if (lo+5+aa_width(&aa_font_13,band_table[i].name)<=hi)
        response_overlay_text(left,w,FR_H,lo+5,11,band_table[i].name,breeze_theme.band_text);
    }
    if (fr.ready) {
      response_memory_draw(left,w);
      // Each segment is considered only in the tiles it intersects. The
      // input has at most 401 points; no additional framebuffer is needed.
      for (unsigned c=0;c<response_curves();++c) {
        pixel_t color=c?breeze_theme.trace_2:breeze_theme.trace_1;
        unsigned kind=breeze_response_kind(fr.live.graph,c);
        // Start near the first intersecting segment instead of rescanning
        // all preceding points for every tile. Include one rounding guard.
        int first=(left-FR_X)*(fr.live.points-1)/(FR_W-1)-1;
        if(first<1) first=1;
        for (unsigned i=first;i<fr.live.points;++i) {
          int x0=response_x(i-1),x1=response_x(i);
          if (x1<left) continue;
          if (x0>=left+w) break;
          float a=fr.value[c][i-1],b=fr.value[c][i];
          if (!response_finite(a)||!response_finite(b)) continue;
          if (kind==BR_VALUE_SWR && (a<1.0f || b<1.0f)) continue;
          if (kind==BR_VALUE_PHASE && (a-b>180.0f || b-a>180.0f)) continue;
          float xa=x0,xb=x1;
          if (!breeze_response_clip(&fr.axis[c],&xa,&a,&xb,&b)) continue;
          int y0=response_y(a,c),y1=response_y(b,c);
          if (y0<0 || y1<0) continue;
          response_line((int)(xa+0.5f),y0,(int)(xb+0.5f),y1,left,w,color);
        }
      }
      if((ant&H4_ANT_ANALYSIS_RES) && res)
        response_auto_marker(left,w,fr.antenna.res.hz,response_y(0.0f,1),3);
      if((ant&H4_ANT_ANALYSIS_MIN) && min)
        response_auto_marker(left,w,fr.antenna.min.hz,response_y(fr.value[0][fr.antenna.min.index],0),4);
      if(analysis!=BR_ANALYSIS_OFF) {
        bool single=analysis==BR_ANALYSIS_LPF || analysis==BR_ANALYSIS_HPF;
        if(cuts&BR_CUT_LOW)response_cut_marker(left,w,fr.filter.low_hz,single?2:0);
        if(cuts&BR_CUT_HIGH)response_cut_marker(left,w,fr.filter.high_hz,single?2:1);
      }
      for(unsigned c=0;c<response_curves();++c)response_marker(left,w,c);
    }
    // Blend only the small label rectangle; preserve the curves underneath.
    for (int x=left;x<left+w;++x) if (x>=right-label_width-4 && x<=right+2)
      for (int y=overlay_top;y<FR_H-2;++y) {
        pixel_t *dst=&spi_buffer[y*w+x-left];
        *dst=aa_mix(breeze_theme.graph_background,*dst,opacity);
      }
    for (unsigned i=0;i<label_count;++i)
      response_overlay_text(left,w,FR_H,right-aa_width(&aa_font_13,labels[i]),overlay_top+9+16*i,labels[i],
                            i==0?breeze_theme.marker_manual:i==1?breeze_theme.trace_1:breeze_theme.trace_2);
    if(analysis_rows) {
      for(int x=left;x<left+w;++x) if(x>=analysis_left-3 && x<analysis_left+analysis_width+4)
        for(int y=analysis_top;y<FR_H-2;++y) {
          pixel_t *dst=&spi_buffer[y*w+x-left];
          *dst=aa_mix(breeze_theme.graph_background,*dst,opacity);
        }
      for(unsigned i=0;i<analysis_rows;++i)
        response_overlay_text(left,w,FR_H,analysis_left,analysis_top+9+16*i,analysis_labels[i],breeze_theme.text);
    }
    lcd_bulk(left,FR_Y,w,FR_H);
  }
}
static void response_graph_draw(void) {
  if(response_is_s11_group())response_s11_draw();else response_rect_graph_draw();
}
/* Loss uses wider gutters and a consistent precision for each axis.
 * Other response modes retain their original 422x210 plot. */
static void response_loss_tick(char *text,float value,float step,int width) {
  unsigned precision=step>=10.0f?0:step>=1.0f?1:step>=0.1f?2:step>=0.01f?3:4;
  if(fabsf(value)<1000000.0f && step>=0.0001f) {
    do {
      plot_printf(text,24,"%.*f",(int)precision,value);
      if(aa_width(&aa_font_13,text)<=width-4)return;
    } while(precision--);
  }
  plot_printf(text,24,"%.3F",value);
}
/* Only repaint the numeric gutters when an axis changes. */
static void response_axes_draw(void) {
  if(response_is_s11_group())return;
  char text[24];
  grid_fill(0,FR_Y-7,FR_X,FR_H+14,breeze_theme.background);
  grid_fill(FR_X+FR_W,FR_Y-7,LCD_WIDTH-FR_X-FR_W,FR_H+14,breeze_theme.background);
  for(unsigned c=0;c<2;++c) {
    if(response_s21_only() && c)continue;
    if(response_is_loss() && c && !(fr.loss_length>0))continue;
    const breeze_response_axis_t *a=&fr.axis[response_is_loss()?0:c];
    float factor=response_is_loss() && c?100.0f/fr.loss_length:1.0f;
    float step=(a->hi-a->lo)*factor/6.0f;
    int width=c?LCD_WIDTH-FR_X-FR_W:FR_X;
    for(int i=0;i<=6;++i) {
      float v=response_is_loss()?(i==6?a->hi*factor:a->lo*factor+step*i):(i==6?a->lo*factor:a->hi*factor-step*i);
      if(fabsf(v)<(response_is_loss()?step*0.00001f:0.0001f)) v=0;
      // Compact labels: use decimal places only when needed; large values
      // use the firmware's SI float formatter (e.g. 10k) to fit the gutter.
      if(response_is_loss())response_loss_tick(text,v,step,width);
      else if(v>=10000.0f || v<=-10000.0f) plot_printf(text,sizeof(text),"%.1F",v);
      else if(step<1.0f) {
        float tenth=v*10.0f;
        int rounded=(int)(tenth+(tenth>=0?0.5f:-0.5f));
        plot_printf(text,sizeof(text),tenth-rounded>0.001f || tenth-rounded<-0.001f?"%.2f":"%.1f",v);
      }
      else if(v-(int)v>0.049f || v-(int)v<-0.049f) plot_printf(text,sizeof(text),"%.1f",v);
      else plot_printf(text,sizeof(text),"%d",(int)(v+(v>=0?0.001f:-0.001f)));
      if(aa_width(&aa_font_13,text)>width-3) plot_printf(text,sizeof(text),"%.1f",v);
      if(aa_width(&aa_font_13,text)>width-3) plot_printf(text,sizeof(text),"%.0f",v);
      if(aa_width(&aa_font_13,text)>width-3) plot_printf(text,sizeof(text),"%.0F",v);
      int n=aa_width(&aa_font_13,text);
      if(n>width-2) continue;
      at_text(c?LCD_WIDTH-1-n:FR_X-3-n,FR_Y+(FR_H-1)*i/6,text,&aa_font_13,
              c?breeze_theme.trace_2:breeze_theme.trace_1,breeze_theme.background);
    }
  }
}
static void response_buttons_draw(void) {
  bool smith=response_is_s11_group();
  if(smith)grid_fill(0,S11_BUTTON_Y,LCD_WIDTH,LCD_HEIGHT-S11_BUTTON_Y,breeze_theme.background);
  char text[28];
  static const char *const keys[]={S_LARROW " Back","Zoom","Save","Memory"};
  int count=file_view?2:smith?3:4,w=file_view?231:smith?152:113;
  for (int i=0;i<count;++i) {
    int x=7+(file_view?236:smith?157:118)*i,k=(file_view || smith) && i>0?i+1:i;
    bool active=k==3 && fr.memory_valid && fr.memory_visible;
    pixel_t bg=active?breeze_theme.band_selected_bg:k==0?GRID_EXIT:GRID_TILE;
    grid_fill(x,282,w,32,GRID_BORDER);grid_fill(x+1,283,w-2,30,bg);
    const char *key=file_view && k==2?"Save BMP":keys[k];
    if(k==1 && response_is_antenna()) {
      grid_text(x+w/2,291,"Analysis",&aa_font_13,w-4,GRID_TEXT,bg);
      grid_text(x+w/2,305,antenna_analysis_names[antenna_analysis()],&aa_font_13,w-4,GRID_TEXT,bg);
      continue;
    }
    if (k==1) {plot_printf(text,sizeof(text),"Zoom x%u",fr.zoom);key=text;}
    grid_text(x+w/2,298,key,band_tile_font(key,w-4,28),w-4,active?breeze_theme.band_selected_text:GRID_TEXT,bg);
  }
}
#include "breeze_version.h"
static const char *const response_scale_names[]={"Default","Auto Max","Auto Min","Auto Min Max","Set MIN","Set MAX",S_LARROW " Back","Apply"};
static const uint8_t response_types[BR_GRAPH_SMITH][2]={{TRC_LOGMAG,TRC_SWR},{TRC_LOGMAG,TRC_LOGMAG},{TRC_LOGMAG,TRC_PHASE},{TRC_LOGMAG,0},
                                                      {TRC_R,TRC_X},{TRC_SWR,TRC_X},{TRC_Z,TRC_ZPHASE}};
enum { GRAPH_S2P_HEADER_SIZE=320 };
// Format into the same SPI scratch space as the subsequent Touchstone rows.
static unsigned graph_s2p_header(char *buf) {
  const h4_mode_range *loss=NULL;
  // B1 wire IDs: mode, graph within mode, analysis. Independent of patch number.
  unsigned mode=1,g=0,a=0;
  if(ui_mode==UI_RESPONSE){
    if(response_is_loss()){
      loss=h4_mode_range_for(H4_MODE_CABLE_LOSS);
      mode=3;g=1;
    }else if(response_is_antenna()){
      mode=2;g=antenna_graph();if(g!=3)a=antenna_analysis();
    }else{
      mode=0;g=response_graph();a=response_analysis();
    }
  }
  if(ui_mode==UI_TUNE ? !at.ready : !fr.ready)return 0;
  static const char options[]="# Hz S RI R 50\r\n";
  const unsigned room=GRAPH_S2P_HEADER_SIZE-(sizeof options-1);
  unsigned n=plot_printf(buf,room,"! NanoVNA-H4 Breeze " BREEZE_VERSION_LABEL "\r\n"
    "! B1 %u %u %u\r\n",mode,g,a);
  if(loss){
    if(fr.loss_length>0)
      n+=plot_printf(buf+n,room-n,"! L=%.3f\r\n",fr.loss_length);
    // Tenths of a percent are thousandths of the velocity ratio.
    unsigned vf=velocity_factor*10u+loss->expansion;
    n+=plot_printf(buf+n,room-n,"! V=%u.%03u\r\n",vf/1000u,vf%1000u);
  }
  if(ui_mode==UI_TUNE)
    n+=plot_printf(buf+n,room-n,"! S=%.1f\r\n",tune_limits[tune_limit]*0.1f);
  memcpy(buf+n,options,sizeof options);
  return n+sizeof options-1;
}
static void graph_save_draw(unsigned focus) {
  static const char *const keys[]={S_LARROW " Back","BMP","S2P"};
  int y=ui_mode==UI_TUNE?289:282,h=ui_mode==UI_TUNE?26:32;
  if(!graph_save)grid_fill(7,y,467,h,AT_BG);
  graph_save=focus;
  for(int i=0;i<3;i++){
    int x=7+157*i;
    pixel_t bg=i?GRID_TILE:GRID_EXIT;
    grid_tile_frame(x,y,152,h,bg,focus==i+1u);
    grid_text(x+76,y+h/2,keys[i],&aa_font_17,148,GRID_TEXT,bg);
  }
}
static void graph_save_action(unsigned key) {
  graph_save=0;
  if(ui_mode==UI_TUNE){
    grid_fill(7,289,467,26,AT_BG);
    tune_buttons();
  }else if(response_is_s11_group()){
    response_s11_hide_controls();
    response_s11_draw();
  }else{
    grid_fill(7,282,467,32,AT_BG);
    response_buttons_draw();
  }
  if(key==SAVE_BMP)h4_capture_screen();
  if(key==SAVE_S2P){graph_save=SAVE_WAIT;sweep_mode|=SWEEP_ONCE;}
}
static void graph_save_touch(int x,int y) {
  int top=ui_mode==UI_TUNE?289:282;
  if(graph_save!=SAVE_WAIT && y>=top && y<top+(ui_mode==UI_TUNE?26:32) &&
     x>=7 && x<473 && (x-7)%157<152)graph_save_action(1+(x-7)/157);
}
static void graph_save_lever(uint16_t status) {
  if(graph_save==SAVE_WAIT)return;
  if(status&EVT_BUTTON_SINGLE_CLICK)graph_save_action(graph_save);
  else if(status&(EVT_UP|EVT_DOWN))graph_save_draw(1+(graph_save+(status&EVT_UP?1:0))%3);
}
static void response_background(void) {
  grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,breeze_theme.background);
  breeze_header_begin(response_is_loss()?"Cable Loss":response_is_antenna()?"Antenna analysis":"Frequency response",31);
  if(response_is_s11_group()){fr.smith_labels_valid=false;fr.smith_restore_bottom=false;response_s11_draw();if(fr.s11_controls)response_buttons_draw();return;}
  at_text(FR_X,40,response_name(fr.live.graph,0),&aa_font_13,breeze_theme.trace_1,breeze_theme.background);
  const char *name=response_is_loss() && !(fr.loss_length>0)?"":response_name(fr.live.graph,1);
  at_text(FR_X+FR_W-aa_width(&aa_font_13,name),40,name,&aa_font_13,breeze_theme.trace_2,breeze_theme.background);
  char text[28];
  if(response_memory_matches()) {
    plot_printf(text,sizeof(text),"MEM %s",response_memory_name());
    grid_text(FR_X+FR_W/2,40,text,&aa_font_13,136,breeze_theme.trace_memory,breeze_theme.background);
  }
  response_axes_draw();
  plot_printf(text,sizeof(text),"%qHz",fr.live.range.start);
  at_text(FR_X,274,text,&aa_font_13,GRID_SECONDARY,breeze_theme.background);
  plot_printf(text,sizeof(text),"%qHz",fr.live.range.stop);
  at_text(FR_X+FR_W-aa_width(&aa_font_13,text),274,text,&aa_font_13,GRID_SECONDARY,breeze_theme.background);
  response_buttons_draw();
  response_graph_draw();
}
static h4_range_t response_range(void) {
  return (h4_range_t){getFrequency(0),getFrequency(sweep_points-1)};
}
static void response_open(void) {
  chVTReset(&s11_timer);
  if(response_is_antenna())plot_cache_set_antenna();else plot_cache_set_response();
  breeze_response_open(&fr,response_range(),sweep_points);
  if(response_is_antenna())fr.antenna_saved_analysis=antenna_analysis();
#ifdef BREEZE_ADAPTIVE_SD
  if(!file_view && loss_auto_s11())cable_sd_header=2;
#endif
  selection=-1;ui_mode=UI_RESPONSE;grid_menu_visible=false;
  menu_invalidate_display();set_area_size(0,0);
  props_mode&=~(TD_MARKER_TRACK|DOMAIN_MODE);
  sweep_mode|=SWEEP_ONCE;
}
/* Only the completed-sweep dispatch may read S11 for this screen. The
 * measured array may be partly overwritten when a touch interrupts sweep(). */
static void response_detail_value(unsigned i,const char *value) {
  int x=7+(i%2)*236,y=67+(i/2)*53;
  grid_fill(x+1,y+23,229,25,GRID_TILE);
  grid_text(x+116,y+36,value,&aa_font_22,220,GRID_TEXT,GRID_TILE);
}
static void response_detail_draw(void) {
  static const char *const names[]={"SWR","Return loss","Resistance (R)","Reactance (X)",
    "|Impedance|","Impedance phase","Series equivalent","Reactance type"};
  grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,GRID_BG);
  breeze_header_begin("Antenna details",35);
  grid_text(240,48,"Waiting for completed sweep",&aa_font_17,468,GRID_SECONDARY,GRID_BG);
  for(unsigned i=0;i<8;++i) {
    int x=7+(i%2)*236,y=67+(i/2)*53;
    grid_fill(x,y,231,49,GRID_BORDER);grid_fill(x+1,y+1,229,47,GRID_TILE);
    grid_text(x+116,y+13,names[i],&aa_font_13,220,GRID_SECONDARY,GRID_TILE);
    response_detail_value(i,"---");
  }
  grid_fill(7,282,231,32,GRID_BORDER);grid_fill(8,283,229,30,GRID_EXIT);
  grid_text(122,298,S_LARROW " Back",&aa_font_22,220,GRID_TEXT,GRID_EXIT);
}
static void response_detail_update(void) {
  char text[48];
  unsigned i=fr.marker;
  uint32_t hz=breeze_response_frequency(&fr.live,i);
#ifdef __VNA_Z_RENORMALIZATION__
  float z0=current_props._portz;
#else
  float z0=50.0f;
#endif
  breeze_antenna_detail_t d;
  bool valid=breeze_response_antenna_detail(measured[0][i],z0,hz,&d);
  grid_fill(0,35,LCD_WIDTH,29,GRID_BG);
  plot_printf(text,sizeof(text),"M1: %qHz  Z0: %.1f Ohm",hz,z0);
  grid_text(240,48,text,&aa_font_17,468,GRID_TEXT,GRID_BG);
  if(!valid) {
    for(unsigned n=0;n<8;++n)response_detail_value(n,"---");
    response_detail_value(7,"Invalid S11");
    return;
  }
  plot_printf(text,sizeof(text),d.swr<1000.0f?"%.2f":"%.3F",d.swr);response_detail_value(0,text);
  if(d.matched)response_detail_value(1,"Inf dB");
  else {
    float rl=-trace_info_list[TRC_LOGMAG].get_value_cb(i,measured[0][i]);
    if(response_finite(rl))plot_printf(text,sizeof(text),"%.2f dB",rl);else strcpy(text,"---");
    response_detail_value(1,text);
  }
  plot_printf(text,sizeof(text),"%.3F Ohm",d.r);response_detail_value(2,text);
  plot_printf(text,sizeof(text),"%+.3F Ohm",d.x);response_detail_value(3,text);
  plot_printf(text,sizeof(text),"%.3F Ohm",d.z);response_detail_value(4,text);
  float phase=trace_info_list[TRC_ZPHASE].get_value_cb(i,measured[0][i]);
  if(response_finite(phase))plot_printf(text,sizeof(text),"%+.2f deg",phase);else strcpy(text,"---");
  response_detail_value(5,text);
  if(d.x!=0.0f && d.equivalent>0.0f)
    plot_printf(text,sizeof(text),d.x>0.0f?"L: %.3FH":"C: %.3FF",d.equivalent);
  else strcpy(text,"---");
  response_detail_value(6,text);
  response_detail_value(7,d.x>0.0f?"Inductive":d.x<0.0f?"Capacitive":"Resistive");
}
static void response_detail_open(void) {
  fr.detail_menu=true;response_s11_hide_controls();
  response_detail_draw();
  if(!(sweep_mode&SWEEP_ENABLE))sweep_mode|=SWEEP_ONCE;
}
static void response_detail_back(void) {
  fr.detail_menu=false;
  response_background();
}
static void response_restore_range(void) {
  if(file_view){response_s11_hide_controls();return;}
  if (!response_owned()) return;
  if(response_is_s11_group())response_s11_hide_controls();
  if (fr.zoom<=1) return;
  set_sweep_range(fr.base.start,fr.base.stop);fr.zoom=1;
}
static void response_back(void) {
  if(file_view){response_s11_hide_controls();breeze_show_launcher();return;}
  response_restore_range();
  if(response_is_antenna() && !response_is_s11_group() && fr.antenna_saved_analysis!=antenna_analysis())mode_disk_write(true);
  ui_mode=UI_MENU;selection=-1;menu_invalidate_display();mode_open_actions();menu_draw(-1);
}
static void response_zoom(void) {
  if (file_view || response_is_antenna() || !fr.ready || fr.memory_menu || fr.scale_menu) return;
  uint32_t center=breeze_response_frequency(&fr.live,fr.marker);
  unsigned z=breeze_next_zoom(fr.zoom);h4_range_t range;
  if (!breeze_response_zoom_range(fr.base,center,z,&range)) return;
  set_sweep_range(range.start,range.stop);
  fr.zoom=z;fr.marker=tune_nearest(center);fr.live.points=0;fr.ready=false;
  sweep_mode|=SWEEP_ONCE;
}
static void response_analysis_or_zoom(void) {
  if(file_view)return;
  if(!response_is_antenna()){response_zoom();return;}
  if(fr.memory_menu || fr.scale_menu || fr.detail_menu || response_is_s11_group())return;
  h4_mode_view_for(H4_MODE_ANTENNA_ANALYSIS)->measure=(antenna_analysis()+1)%H4_ANT_ANALYSIS_COUNT;
  response_background(); // use the cached completed sweep, do not restart it
}
#pragma GCC push_options
#pragma GCC optimize ("Os")
enum { SCALE_SET_MIN=4, SCALE_SET_MAX, SCALE_BACK, SCALE_APPLY, SCALE_TILES, SCALE_MANUAL=4 };
static void response_scale_draw(void) {
  unsigned c=fr.scale_menu-1;
  grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,GRID_BG);
  char title[32];
  plot_printf(title,sizeof(title),"%s scale",response_name(fr.live.graph,c));
  breeze_header_begin(title,35);
  for(unsigned i=0;i<SCALE_TILES;++i) {
    int x=7+(i%2)*236,y=39+(i/2)*69,h=64;
    bool active=i<4?i==fr.scale_draft:i<6 && fr.scale_draft==SCALE_MANUAL;
    pixel_t bg=active?breeze_theme.band_selected_bg:i<6?breeze_theme.band_unselected_bg:i==SCALE_BACK?GRID_EXIT:GRID_TILE;
    pixel_t fg=active?breeze_theme.band_selected_text:i<6?breeze_theme.band_unselected_text:GRID_TEXT;
    pixel_t edge=i==fr.scale_focus?breeze_theme.accent:GRID_BORDER;
    int border=i==fr.scale_focus?2:1;
    grid_fill(x,y,231,h,edge);grid_fill(x+border,y+border,231-2*border,h-2*border,bg);
    if(i==SCALE_SET_MIN || i==SCALE_SET_MAX) {
      grid_text(x+116,y+19,response_scale_names[i],&aa_font_22,216,fg,bg);
      plot_printf(title,sizeof(title),"%.4F",fr.scale_edit[i-SCALE_SET_MIN]);
      grid_text(x+116,y+46,title,&aa_font_17,216,fg,bg);
    }else grid_text(x+116,y+h/2,response_scale_names[i],&aa_font_22,216,fg,bg);
  }
}
static void response_scale_open(unsigned c) {
  fr.scale_menu=c+1;
  fr.scale_draft=(fr.manual_scale&(1u<<c))?SCALE_MANUAL:response_policy(c);
  fr.scale_focus=fr.scale_draft;
  fr.scale_edit[0]=fr.axis[c].lo;fr.scale_edit[1]=fr.axis[c].hi;
  response_scale_draw();
}
static bool file_view_number(const char *p,float *out);
static void response_scale_keypad_done(unsigned upper,bool commit) {
  if(commit) {
    float v;
    if(!file_view_number(kp_buf,&v) || v < -1000000.0f || v > 1000000.0f ||
       (upper?v<=fr.scale_edit[0]:v>=fr.scale_edit[1])) {
      draw_numeric_input("Invalid value");return;
    }
    fr.scale_edit[upper]=v;fr.scale_draft=SCALE_MANUAL;
  }
  ui_mode=UI_RESPONSE;response_scale_draw();
}
static void response_scale_action(unsigned i) {
  if(i<BR_SCALE_COUNT){fr.scale_draft=i;fr.scale_focus=i;response_scale_draw();return;}
  if(i<SCALE_BACK){fr.scale_focus=i;ui_mode_keypad(i==SCALE_SET_MIN?KM_SET_MIN:KM_SET_MAX);return;}
  if(i==SCALE_APPLY) {
    unsigned c=fr.scale_menu-1,bit=1u<<c;
    bool manual=fr.scale_draft==SCALE_MANUAL;
    if(manual || (fr.manual_scale&bit) || fr.scale_draft!=response_policy(c)){
      if(!file_view){
        h4_manual[response_is_antenna()][c]=manual?
          (h4_bounds){fr.scale_edit[0],fr.scale_edit[1]}:(h4_bounds){0,0};
        if(!manual){
          h4_mode_range *r=h4_mode_range_for(response_mode());
          if(c)r->swr_limit=fr.scale_draft;else r->swr_scale=fr.scale_draft;
        }
        mode_disk_write(true);
      }else if(!manual)fr.file_scale[c]=fr.scale_draft;
      if(manual){
        fr.manual_scale|=bit;
        fr.axis[c]=(breeze_response_axis_t){fr.scale_edit[0],fr.scale_edit[1],0,true};
      }else{
        fr.manual_scale&=~bit;
        breeze_response_scale_reset(&fr,c);
        breeze_response_scale_update(&fr,c,response_policy(c));
      }
    }
  }
  fr.scale_menu=0;response_background();
}
#pragma GCC pop_options
/* Approved variant 3: two Store tiles, one full-width visibility tile,
 * Back and Clear. Keep the existing response workspace while in the menu. */
static void response_memory_menu_draw(void) {
  grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,GRID_BG);
  breeze_header_begin("Memory Trace",33);
  for(unsigned i=0;i<5;++i) {
    if(response_single_memory() && i==1)continue;
    int x=i==1||i==4?243:7, y=i<2?36:i==2?131:226;
    int w=i==2||(response_single_memory() && i==0)?468:231,h=i<3?89:88;
    bool active=i==2 && fr.memory_valid && fr.memory_visible;
    bool enabled=i<2?fr.ready:i==2||i==4?fr.memory_valid:true;
    pixel_t bg=active?breeze_theme.band_selected_bg:i==2?breeze_theme.band_unselected_bg:i==3?GRID_EXIT:GRID_TILE;
    pixel_t fg=!enabled?GRID_SECONDARY:active?breeze_theme.band_selected_text:i==2?breeze_theme.band_unselected_text:GRID_TEXT;
    int border=i==fr.memory_focus?2:1;
    grid_fill(x,y,w,h,i==fr.memory_focus?breeze_theme.accent:GRID_BORDER);
    grid_fill(x+border,y+border,w-2*border,h-2*border,bg);
    const char *title=i<2?(response_is_s11_group()?"S11 (complex)":response_name(fr.live.graph,i)):i==2?(!fr.memory_valid?"Memory: Empty":fr.memory_visible?"Memory: ON":"Memory: OFF"):i==3?S_LARROW " Back":"Clear Memory";
    const char *subtitle=i<2?"Store":i==2 && fr.memory_valid?response_memory_name():NULL;
    grid_text(x+w/2,y+h/2-(subtitle?10:0),title,&aa_font_22,w-16,fg,bg);
    if(subtitle)grid_text(x+w/2,y+h/2+15,subtitle,&aa_font_22,w-16,fg,bg);
  }
}
static void response_memory_menu_open(void) {
  fr.memory_menu=true;fr.memory_focus=0;response_s11_hide_controls();
  response_memory_menu_draw();
}
static void response_memory_action(unsigned i) {
  if(i>=5 || (response_single_memory() && i==1))return;
  fr.memory_focus=i;
  if(i<2)breeze_response_store(&fr,i);
  else if(i==2 && fr.memory_valid)fr.memory_visible=!fr.memory_visible;
  else if(i==3){fr.memory_menu=false;response_background();return;}
  else if(i==4)breeze_response_clear(&fr);
  response_memory_menu_draw();
}
static void response_s11_touch(int x,int y) {
  bool shown=fr.s11_controls;
  if(y>=LCD_HEIGHT/2)response_s11_show_controls();
  // First tap reveals the strip without activating an invisible button.
  if(!shown && y>=S11_BUTTON_Y){response_buttons_draw();return;}
  if(shown && y>=S11_BUTTON_Y) {
    if(y<314 && x>=7 && x<474 && (x-7)%157<152) {
      switch((x-7)/157) {
        case 0:response_back();break;
        case 1:graph_save_draw(SAVE_BMP);break;
        case 2:response_memory_menu_open();break;
      }
    }
    return;
  }
  if(!file_view && fr.ready && x>=LCD_WIDTH-S11_SIDE && y>=S11_TOP && y<SMITH_DETAIL_BOTTOM) {
    response_detail_open();return;
  }
  if(fr.ready) {
    int dx=x-SMITH_CX,dy=y-S11_TOP-SMITH_CY;
    if(dx*dx+dy*dy<=(SMITH_R+5)*(SMITH_R+5)) {
      int best=0x7fffffff;
      for(unsigned i=0;i<fr.live.points;++i) {
        int px,py;
        if(!response_smith_xy(fr.value[0][i],fr.value[1][i],&px,&py))continue;
        dx=x-px;dy=y-S11_TOP-py;int d=dx*dx+dy*dy;
        if(d<best){best=d;fr.marker=i;}
      }
    }
  }
  response_s11_draw();
  if(!shown && fr.s11_controls)response_buttons_draw();
}
static void response_touch(int x,int y) {
  touch_wait_release();
  if(graph_save){graph_save_touch(x,y);return;}
  if(fr.detail_menu) {
    if(x>=7 && x<238 && y>=282 && y<314)response_detail_back();
    return;
  }
  if(fr.memory_menu) {
    if(x>=7 && x<474) {
      if(response_single_memory() && y>=36 && y<125)response_memory_action(0);
      else if(y>=131 && y<220)response_memory_action(2);
      else if((x-7)%236<231) {
        if(y>=36 && y<125)response_memory_action(response_single_memory()?0:(x-7)/236);
        else if(y>=226 && y<314)response_memory_action(3+(x-7)/236);
      }
    }
    return;
  }
  if(fr.scale_menu) {
    if(x>=7 && x<474 && (x-7)%236<231 && y>=39 && y<314) {
      unsigned row=(y-39)/69;
      if(row<4 && (y-39)%69<64) response_scale_action(row*2+(x-7)/236);
    }
    return;
  }
  if(file_view && y>=282 && y<314 && (!response_is_s11_group() || fr.s11_controls)){
    if(x>=7 && x<238)response_back();
    else if(x>=243 && x<474)graph_save_action(SAVE_BMP);
    return;
  }
  if(response_is_s11_group()){response_s11_touch(x,y);return;}
  if(y>=FR_Y-7 && y<FR_Y+FR_H+7 && (x<FR_X || x>=FR_X+FR_W)) {
    if(!response_is_loss())response_scale_open(!response_s21_only() && x>=FR_X+FR_W);
    return;
  }
  if(!file_view && response_is_antenna() && fr.ready && x>=FR_X+FR_W-5-FR_DETAIL_WIDTH-4 &&
     x<FR_X+FR_W && y>=FR_Y+FR_H-53 && y<FR_Y+FR_H) {
    response_detail_open();return;
  }
  if (y>=282 && y<314 && x>=7 && x<474 && (x-7)%118<113) {
    switch ((x-7)/118) {
      case 0:response_back();break;
      case 1:response_analysis_or_zoom();break;
      case 2:
        if(response_is_loss() && fr.live.graph!=BR_GRAPH_LOSS_S21)h4_capture_screen();
        else graph_save_draw(SAVE_BMP);
        break;
      case 3:response_memory_menu_open();break;
    }
  } else if (fr.ready && x>=FR_X && x<FR_X+FR_W && y>=FR_Y && y<FR_Y+FR_H) {
    fr.marker=((x-FR_X)*(fr.live.points-1)+(FR_W-1)/2)/(FR_W-1);
    response_graph_draw();
  }
}
static void response_lever(uint16_t status) {
  if(graph_save){graph_save_lever(status);return;}
  if(fr.detail_menu) {
    if(status&EVT_BUTTON_SINGLE_CLICK)response_detail_back();
    return;
  }
  if(fr.memory_menu) {
    if(status&EVT_BUTTON_SINGLE_CLICK){response_memory_action(fr.memory_focus);return;}
    if(status&(EVT_UP|EVT_DOWN)){
      do {fr.memory_focus=(fr.memory_focus+((status&EVT_UP)?4:1))%5;}while(response_single_memory() && fr.memory_focus==1);
      response_memory_menu_draw();
    }
    return;
  }
  if(fr.scale_menu) {
    if(status&EVT_BUTTON_SINGLE_CLICK){response_scale_action(fr.scale_focus);return;}
    if(status&(EVT_UP|EVT_DOWN)){fr.scale_focus=(fr.scale_focus+((status&EVT_UP)?7:1))%8;response_scale_draw();}
    return;
  }
  if (status&EVT_BUTTON_SINGLE_CLICK) {response_back();return;}
  if (!fr.ready) return;
  unsigned repeat=0;
  do {
    if (!(status&(EVT_UP|EVT_DOWN))) break;
    int step=1+(repeat++>>MARKER_SPEEDUP),i=(int)fr.marker+((status&EVT_UP)?step:-step);
    fr.marker=i<0?0:i>=fr.live.points?fr.live.points-1:i;
    response_graph_draw();
  } while ((status=btn_wait_release())!=0);
}
#ifdef BREEZE_ADAPTIVE_SD
static bool response_sd_length(const h4_mode_range *loss) {
  if(!loss || loss->swr_limit || loss->swr_scale!=H4_LENGTH_AUTO || fr.loss_length_attempted ||
     (fr.loss_cal!=BREEZE_CAL_OK && fr.loss_cal!=BREEZE_CAL_INT))return false;
  breeze_cable_result_t cable;uint16_t count;
  unsigned sd=breeze_sd_cable_search(false,h4_cable_vf_percent(velocity_factor,loss),&cable,&count);
  if(sd!=BR_SD_ABORTED)cable_sd_header=sd==BR_SD_USED;
  fr.loss_sd=sd;fr.loss_length_attempted=true;
  fr.loss_length=sd==BR_SD_USED && (cable.valid&BR_CABLE_LENGTH)?cable.length_m:0;
  if(!(fr.loss_length>=.001f && fr.loss_length<=1e9f))fr.loss_length=0;
  // Scratch may have overwritten measured[][]; always acquire a fresh
  // ordinary loss sweep, using its untouched active calibration.
  sweep_mode|=SWEEP_ONCE;return true;
}
#endif
static bool response_frame(bool completed) {
  if(!file_view && !response_owned()){response_open();return true;}
  if(file_view)completed=false;
  if(response_is_s11_group() && fr.s11_controls &&
     (uint32_t)(chVTGetSystemTimeX()-fr.s11_touch_ticks)>=S11_TIMEOUT) {
    response_s11_hide_controls();
    if(!completed && !fr.memory_menu && !fr.detail_menu)response_graph_draw();
  }
  if(file_view){
    // Draw only after the browser and FatFs stack frames have unwound.
    if(file_view&8){file_view&=~8u;response_background();}
    else breeze_header_status(false);
    return true;
  }
#ifdef BREEZE_ADAPTIVE_SD
  if(loss_auto_s11() && cable_sd_header==2) {
    cable_sd_header=breeze_sd_cal_check();
    completed=false;
    sweep_mode|=SWEEP_ONCE;
  }
#endif
  if(fr.scale_menu){breeze_header_status(false);return true;}
  h4_range_t range=response_range();
  const h4_mode_range *loss=response_is_loss()?h4_mode_range_for(H4_MODE_CABLE_LOSS):NULL;
  unsigned g=loss?(unsigned)BR_GRAPH_LOSS_S11+loss->swr_limit:response_is_antenna()?BR_GRAPH_RX+antenna_graph():response_graph();
  if(g>=BR_GRAPH_TOTAL){response_back();return true;}
  if (fr.live.points!=sweep_points || fr.live.range.start!=range.start || fr.live.range.stop!=range.stop || fr.live.graph!=g) {
    // An unsolicited range change is a new base, not a saved zoom. A zoom
    // explicitly clears points before this dispatch and retains its base.
    if (fr.live.points) {fr.base=range;fr.zoom=1;fr.marker=sweep_points/2;fr.loss_length=0;fr.loss_length_attempted=false;fr.loss_sd=0;}
    if(loss)fr.loss_cal=breeze_cal_state();
    // Reload by side only, including after a graph or zoom change.
    fr.manual_scale=0;
    if(g<BR_GRAPH_SMITH)for(unsigned c=0;c<2;++c){
      h4_bounds v=h4_manual[response_is_antenna()][c];
      if(response_finite(v.lo) && response_finite(v.hi) && v.lo>=-1e6f && v.hi<=1e6f && v.lo<v.hi){
        fr.manual_scale|=1u<<c;
        fr.axis[c]=(breeze_response_axis_t){v.lo,v.hi,0,true};
      }
    }
    if (breeze_response_begin(&fr,range,sweep_points,g)) {
      if(!response_is_s11_group())for(unsigned c=0;c<response_curves();++c){breeze_response_scale_reset(&fr,c);breeze_response_scale_update(&fr,c,response_policy(c));}
      // First completed sweep must immediately establish the auto range.
      for(unsigned c=0;c<2;++c)fr.axis[c].valid=false;
      if(fr.detail_menu)response_detail_draw();else if(fr.memory_menu)response_memory_menu_draw();else response_background();
    }
#ifdef BREEZE_ADAPTIVE_SD
    if(response_sd_length(loss))response_background();
#endif
    sweep_mode|=SWEEP_ONCE;
    return true; // do not consume a completed sweep from the old UI/range
  }
  breeze_header_status(false);
  if(loss) {
    unsigned cal=breeze_cal_state();
    // Do not display a calibrated result with the wrong range/power.
    if(cal!=fr.loss_cal && (cal==BREEZE_CAL_OFF || cal==BREEZE_CAL_PWR || fr.loss_cal==BREEZE_CAL_OFF || fr.loss_cal==BREEZE_CAL_PWR)) {
      fr.loss_cal=cal;fr.ready=false;fr.loss_length=0;fr.loss_length_attempted=false;fr.loss_sd=0;
      breeze_response_clear(&fr);response_background();
#ifdef BREEZE_ADAPTIVE_SD
      if(response_sd_length(loss))response_background();
#endif
      sweep_mode|=SWEEP_ONCE;return true;
    }
    fr.loss_cal=cal;
    if(cal==BREEZE_CAL_OFF || cal==BREEZE_CAL_PWR)return true;
  }
  if (completed) {
    bool was_ready=fr.ready;
    if (breeze_response_begin(&fr,range,sweep_points,g)) {
      bool length_changed=false;
      if(loss) {
        for(unsigned i=0;i<(unsigned)sweep_points;++i) {
          fr.value[0][i]=breeze_cable_loss(measured[loss->swr_limit][i],loss->swr_limit!=0);
          fr.value[1][i]=NAN;
        }
        if(!fr.loss_length_attempted) {
          fr.loss_length_attempted=true;
          if(loss->swr_scale==H4_LENGTH_MANUAL && real_cable_len>0)fr.loss_length=real_cable_len;
          else if(loss->swr_scale==H4_LENGTH_AUTO) {
            float vf=h4_cable_vf_percent(velocity_factor,loss);
            if(loss->swr_limit)fr.loss_length=breeze_cable_s21_length(range,sweep_points,measured[1],vf);
            // S11 Auto length is provided exclusively by response_sd_length().
          }
          if(!(fr.loss_length>=0.001f && fr.loss_length<=1e9f))fr.loss_length=0;
          length_changed=true;
        }
      } else if(response_is_s11_group()) {
        for(unsigned c=0;c<2;++c)for(int i=0;i<sweep_points;++i)fr.value[c][i]=measured[0][i][c];
      } else {
        for (unsigned c=0;c<response_curves();++c) {
          unsigned ch=g<BR_GRAPH_COUNT && (c==0 || g==BR_GRAPH_S21_PHASE);
          unsigned t=response_types[g][c];
          for (int i=0;i<sweep_points;++i)
            fr.value[c][i]=trace_info_list[t].get_value_cb(i,measured[ch][i]);
        }
      }
      breeze_response_commit(&fr);
      if(response_is_antenna() && !response_is_s11_group()) {
#ifdef __VNA_Z_RENORMALIZATION__
        breeze_response_analyze_antenna(&fr,measured[0],current_props._portz);
#else
        breeze_response_analyze_antenna(&fr,measured[0],50.0f);
#endif
      } else if(!response_is_antenna() && !loss)breeze_response_analyze(&fr,response_analysis());
      bool axes_changed=false;
      if(!response_is_s11_group())for(unsigned c=0;c<response_curves();++c) axes_changed|=breeze_response_scale_update(&fr,c,response_policy(c));
      if(fr.detail_menu)response_detail_update();
      else if(fr.memory_menu) {if(!was_ready)response_memory_menu_draw();}
      else if(length_changed)response_background();
      else {if(axes_changed)response_axes_draw();response_graph_draw();}
    }
  }
  if (!fr.ready && !(sweep_mode&SWEEP_ENABLE)) sweep_mode|=SWEEP_ONCE;
  return true;
}
// File importer: no acquisition data or profile changes. The inactive Memory
// Trace area holds the integer frequencies until the linear grid is verified.
#pragma GCC push_options
#pragma GCC optimize ("Os")
// This slot is never imported as Cable Loss S11. It is an intermediate
// parser tag only, replaced by the Tune workspace after the file closes.
#define FILE_TUNE_TAG BR_GRAPH_LOSS_S11
static void file_view_begin(void) {
  plot_cache_set_response();
  breeze_response_open(&fr,(h4_range_t){0,0},0);
  fr.live.graph=BR_GRAPH_TOTAL; // no B1 record yet
}
// The existing numeric converter accepts arbitrary suffixes and unbounded
// exponents. Validate the S2P token grammar before calling it.
static bool file_view_number(const char *p,float *out) {
  const char *start=p;
  if(*p=='+' || *p=='-')++p;
  unsigned n=0;
  while(*p>='0' && *p<='9'){++p;++n;}
  if(n>9)return false;
  if(*p=='.'){++p;while(*p>='0' && *p<='9'){++p;++n;}}
  if(!n)return false;
  if(*p=='e' || *p=='E'){
    ++p;if(*p=='+' || *p=='-')++p;
    const char *exp=p;
    while(*p>='0' && *p<='9')++p;
    if(p==exp || p-exp>2 || my_atoui(exp)>45)return false;
  }
  if(*p)return false;
  *out=my_atof(start);
  return response_finite(*out);
}
static bool file_view_line(char *line) {
  while(*line==' ' || *line=='\t')++line;
  if(!*line)return true;
  if(*line=='!'){
    if(!strncmp(line,"! B1",4)){
      if(fr.live.graph!=BR_GRAPH_TOTAL || strlen(line)!=10 || line[4]!=' ' ||
         line[6]!=' ' || line[8]!=' ')return false;
      unsigned g=line[7]-'0',a=line[9]-'0';
      if(line[5]=='0' && g<BR_GRAPH_COUNT && a<BR_ANALYSIS_COUNT)fr.live.graph=g;
      else if(line[5]=='1' && !g && !a)fr.live.graph=FILE_TUNE_TAG;
      else if(line[5]=='2' && g<=3 && a<H4_ANT_ANALYSIS_COUNT && (g!=3 || !a))
        fr.live.graph=BR_GRAPH_RX+g;
      else if(line[5]=='3' && g==1 && !a)fr.live.graph=BR_GRAPH_LOSS_S21;
      else return false;
      fr.antenna_saved_analysis=a;
    }else if(!strncmp(line,"! S=",4)){
      if(fr.scale_focus || fr.scale_draft || strlen(line)!=7 || line[5]!='.' ||
         (unsigned)(line[4]-'0')>9 || (unsigned)(line[6]-'0')>9)return false;
      unsigned v=10*(line[4]-'0')+line[6]-'0';
      for(unsigned k=0;k<sizeof tune_limits;++k)if(tune_limits[k]==v)fr.scale_draft=k+1;
      if(!fr.scale_draft)return false;
    }else if(!strncmp(line,"! L=",4)){
      if(fr.scale_focus || fr.loss_length || !file_view_number(line+4,&fr.loss_length) ||
         fr.loss_length<0.001f || fr.loss_length>1e9f)return false;
    }
    return true;
  }
  if(*line=='#'){
    if(fr.scale_focus || fr.live.graph>=BR_GRAPH_TOTAL ||
       (fr.live.graph==FILE_TUNE_TAG && !fr.scale_draft) ||
       strcmp(line,"# Hz S RI R 50"))return false;
    fr.scale_focus=1;return true;
  }
  char *args[9];int n=parse_line(line,args,9);
  unsigned i=fr.live.points;
  if(!fr.scale_focus || n!=9 || i>=BR_POINTS_MAX)return false;
  const char *q=args[0];
  while(*q>='0' && *q<='9')++q;
  if(*q || q==args[0] || q-args[0]>10)return false;
  // Bound before parsing, to reject unsigned wraparound.
  if(q-args[0]==10 && strcmp(args[0],"2000000000")>0)return false;
  uint32_t hz=my_atoui(args[0]);
  if(hz<FREQUENCY_MIN || hz>FREQUENCY_MAX || (i && hz<=fr.live.range.stop))return false;
  float v[2][2],unused;
  for(unsigned k=0;k<8;++k)
    if(!file_view_number(args[k+1],k<4?&v[k/2][k%2]:&unused))return false;
  unsigned g=fr.live.graph;
  if(g>=BR_GRAPH_RX && g<=BR_GRAPH_SMITH){
    memcpy(fr.file_s11[i],v[0],sizeof v[0]);
    memcpy(&fr.value[0][i],&hz,sizeof hz);
  }else{
    memcpy(&fr.memory[i],&hz,sizeof hz);
    if(g==FILE_TUNE_TAG)fr.value[0][i]=trace_info_list[TRC_SWR].get_value_cb(i,v[0]);
    else if(g==BR_GRAPH_LOSS_S21)fr.value[0][i]=breeze_cable_loss(v[1],true);
    else{
      fr.value[0][i]=trace_info_list[TRC_LOGMAG].get_value_cb(i,v[1]);
      if(g!=BR_GRAPH_S21_ONLY)
        fr.value[1][i]=trace_info_list[response_types[g][1]].get_value_cb(i,v[g==BR_GRAPH_S21_PHASE]);
    }
  }
  if(!i)fr.live.range.start=hz;
  fr.live.range.stop=hz;
  fr.live.points=i+1;
  return true;
}
static bool file_view_finish(void) {
  if(!breeze_response_begin(&fr,fr.live.range,fr.live.points,fr.live.graph))return false;
  unsigned g=fr.live.graph;
  bool ant=g>=BR_GRAPH_RX && g<=BR_GRAPH_SMITH;
  for(unsigned i=0;i<fr.live.points;++i){
    uint32_t hz;memcpy(&hz,ant?&fr.value[0][i]:&fr.memory[i],sizeof hz);
    uint32_t expected=breeze_response_frequency(&fr.live,i);
    if(hz>expected+1 || expected>hz+1)return false;
    if(ant)for(unsigned c=0;c<2;++c)
      fr.value[c][i]=g==BR_GRAPH_SMITH?fr.file_s11[i][c]:
        trace_info_list[response_types[g][c]].get_value_cb(i,fr.file_s11[i]);
  }
  fr.marker=fr.live.points/2;
  breeze_response_commit(&fr);
  // The recorded span is the entire file. Never inherit live scale settings.
  if(g!=BR_GRAPH_SMITH && g!=FILE_TUNE_TAG){
    bool loss=g==BR_GRAPH_LOSS_S21;
    for(unsigned c=0;c<(loss || g==BR_GRAPH_S21_ONLY?1u:2u);++c)
      breeze_response_scale_update(&fr,c,loss?BR_SCALE_AUTO_BOTH:BR_SCALE_DEFAULT);
    if(ant)breeze_response_analyze_antenna(&fr,fr.file_s11,50.0f);
    else if(!loss)breeze_response_analyze(&fr,fr.antenna_saved_analysis);
  }
  return fr.ready;
}
#pragma GCC pop_options
static void file_view_open(void) {
  // Do not change mode_active, properties, calibration or the sweep range.
  file_view=4|8|(sweep_mode&(SWEEP_ENABLE|SWEEP_ONCE));
  sweep_mode&=~(SWEEP_ENABLE|SWEEP_ONCE);
  selection=-1;ui_mode=UI_RESPONSE;grid_menu_visible=false;
  if(fr.live.graph==FILE_TUNE_TAG){
    // Changing cache owner clears the union. FatFs has already closed the
    // file, so the existing LCD buffer can bridge this transition.
    _Static_assert(sizeof(spi_buffer)>=sizeof(at.value),"SWR transfer");
    breeze_response_sweep_t sw=fr.live;
    unsigned limit=fr.scale_draft-1;
    memcpy(spi_buffer,fr.value[0],sizeof at.value);
    plot_cache_set_native(false);
    memcpy(at.value,spi_buffer,sizeof at.value);
    at.start=sw.range.start;at.stop=sw.range.stop;at.n=sw.points;
    at.band=-1;at.zoom=1;at.file_marker=at.n/2;at.file_limit=limit;
    at.fresh=true;ui_mode=UI_TUNE;
  }
  menu_invalidate_display();set_area_size(0,0);
}
#undef FILE_TUNE_TAG
#undef fr
