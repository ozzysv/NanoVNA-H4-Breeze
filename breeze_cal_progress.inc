/* Only the sweep thread owns this state. Each standard covers all SD grids.
 * Advance in strips, aligning edges to glyphs so no letter is half erased. */
static H4_UI_CCM_ZERO struct {
  const char *label;
  uint16_t x,y,w,h,filled;
  uint8_t pass,total;
} cal_bar;

static void cal_bar_start(sub_rect_t r,const char *label,unsigned passes) {
  cal_bar.label=label;
  cal_bar.x=r.x+2;cal_bar.y=r.y+2;
  cal_bar.w=r.w-4;cal_bar.h=r.h-4;
  cal_bar.pass=cal_bar.filled=0;
  cal_bar.total=passes;
  grid_fill(cal_bar.x,cal_bar.y,cal_bar.w,cal_bar.h,breeze_theme.cal_next_bg);
  grid_text(r.x+r.w/2,r.y+r.h/2,label,&aa_font_22,r.w-4,
            breeze_theme.cal_next_text,breeze_theme.cal_next_bg);
  lcd_bulk_finish();
}

static void cal_bar_error(void) {
  if(!cal_bar.total)return;
  grid_fill(cal_bar.x,cal_bar.y,cal_bar.w,cal_bar.h,BREEZE_STATUS_RED);
  grid_text(cal_bar.x+cal_bar.w/2,cal_bar.y+cal_bar.h/2,cal_bar.label,
            &aa_font_22,cal_bar.w,RGB565(0,0,0),BREEZE_STATUS_RED);
  lcd_bulk_finish();
}

bool ui_cal_progress(unsigned done,unsigned points) {
  if(!cal_bar.total)return false;
  if(!points || cal_bar.pass>=cal_bar.total)return true;
  unsigned end=(cal_bar.pass*points+done)*cal_bar.w/(cal_bar.total*points);
  if(done==points)++cal_bar.pass;
  else if(end<cal_bar.filled+8u)return true;
  int start=cal_bar.filled;
  const aa_font_t *font=&aa_font_22;
  const char *p=cal_bar.label;
  int x=cal_bar.w/2-aa_width(font,p)/2;
  while(*p && x<start) x+=aa_glyph(font,*p++)->width;
  int edge=x;
  for(const char *q=p;*q && edge<(int)end;q++)
    edge+=aa_glyph(font,*q)->width;
  if(x<(int)end && edge>(int)end)end=edge;
  if(end<=cal_bar.filled)return true;
  grid_fill(cal_bar.x+start,cal_bar.y,end-start,cal_bar.h,GRID_BAND_SELECTED_BG);
  if(*p && x<(int)end) {
    pixel_t palette[16];
    aa_palette(palette,GRID_BAND_SELECTED_TEXT,GRID_BAND_SELECTED_BG);
    while(*p && x<(int)end)
      x+=aa_draw_glyph(font,*p++,cal_bar.x+x,cal_bar.y+cal_bar.h/2-font->height/2,palette);
  }
  cal_bar.filled=end;
  lcd_bulk_finish();
  return true;
}
