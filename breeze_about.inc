/* Included by the H4 UI and the headless renderer. */
#include "breeze_version.h"
#include "breeze_logo.h"

// Same strip discipline as launcher_icon, with 4 run bits and 3 coverage
// bits. A run can span both scan lines and DMA transfers.
static void about_art(int x,int y,int w,int h,const uint8_t *src,pixel_t ink){
  // About marks use plain RLE. Preserve both decoder states across strips.
  bool logo=src==about_logo;
  unsigned pending=AA_NO_RUN;
  int rows=SPI_BUFFER_SIZE/w,left=0;
  pixel_t color=GRID_BG;
  while(h){
    if(rows>h)rows=h;
    lcd_bulk_finish();
    for(int i=0;i<w*rows;i++){
      if(!left){
        unsigned c=logo?pair_next_run(&src,&pending,about_logo_pairs):*src++;
        left=(c>>4)+1;
        color=aa_mix(c&8?GRID_TEXT:ink,GRID_BG,((c&7)*15+3)/7);
      }
      spi_buffer[i]=color;
      left--;
    }
    lcd_bulk(x,y,w,rows);
    y+=rows;h-=rows;
  }
}

// Private marks keep the small font's fallback unchanged in all other menus.
static void about_line(int anchor,int cy,const char *s,pixel_t fg){
  int w=0;
  for(const unsigned char *p=(const unsigned char *)s;*p;p++)
    w+=*p<=5?about_width[*p-1]:aa_glyph(&aa_font_13,*p)->width;
  int x=anchor==32?32:anchor==240?240-w/2:anchor-w;
  pixel_t palette[16];aa_palette(palette,fg,GRID_BG);
  for(const unsigned char *p=(const unsigned char *)s;*p;p++){
    if(*p<=5){
      int j=*p-1;
      about_art(x,cy-7,about_width[j],15,about_marks+about_offset[j],fg);
      x+=about_width[j];
    }else x+=aa_draw_glyph(&aa_font_13,*p,x,cy-7,palette);
  }
}
static bool about_coffee_hit(int x,int y){
  return x>=288 && x<450 && y>=271 && y<315;
}
static void about_coffee(void){
  static const uint16_t cup[]={
    0x0240,0x0480,0x0240,0,0x7ffc,0x7ffe,0x7f83,0x7f83,
    0x7f86,0x7ffc,0x3f80,0x1f00,0,0xfffc
  };
  grid_fill(288,271,162,44,GRID_BORDER);
  grid_fill(289,272,160,42,GRID_TILE);
  lcd_bulk_finish();
  for(int y=0;y<28;y++)for(int x=0;x<32;x++)
    spi_buffer[y*32+x]=(cup[y/2] & (0x8000u>>(x/2)))?GRID_TEXT:GRID_TILE;
  lcd_bulk(295,279,32,28);
  lcd_bulk_finish();
  grid_text(387,293,"Buy me a coffee",&aa_font_17,120,GRID_TEXT,GRID_TILE);
}
static void about_support(void){
  // https://buymeacoffee.com/ozzysv, QR version 3-M, bit 0 at left.
  static const uint32_t qr[]={
    0x1fce5e7f,0x10550241,0x174aca5d,0x174d2a5d,0x17461c5d,
    0x105d9f41,0x1fd5557f,0x001fb600,0x00ad4769,0x1261b60a,
    0x0faafa7e,0x0d8d3332,0x1a72d277,0x0039f1b9,0x1f507f4a,
    0x0b9e9039,0x08ba23db,0x12e7fa86,0x19d7c651,0x181a5c3c,
    0x05f18761,0x1d1cd300,0x0956187f,0x17115d41,0x09f20c5d,
    0x1754235d,0x170e385d,0x09de7c41,0x0b73537f
  };
  grid_fill(0,0,480,320,GRID_BG);
  grid_text(240,17,"Support Breeze",&aa_font_22,460,GRID_TEXT,GRID_BG);
  // Four white modules on each side, six pixels per module.
  grid_fill(129,36,222,222,RGB565(255,255,255));
  _Static_assert(174*6<=SPI_BUFFER_SIZE,"QR strip");
  for(int y=0;y<29;y++){
    lcd_bulk_finish();
    for(int i=0;i<174*6;i++)
      spi_buffer[i]=(qr[y] & (1u<<((i%174)/6)))?0:RGB565(255,255,255);
    lcd_bulk(153,60+y*6,174,6);
  }
  lcd_bulk_finish();
  grid_text(240,285,"buymeacoffee.com/ozzysv",&aa_font_17,256,GRID_TEXT,GRID_BG);
  grid_fill(7,264,100,50,GRID_EXIT);
  grid_text(57,289,S_LARROW " Back",&aa_font_17,96,GRID_TEXT,GRID_EXIT);
}
static void about_static(void){

  static const char *const labels[]={"Breeze firmware","Base firmware","Platform",
    "Sweep points","Display","Time","Battery"};
  grid_fill(0,36,LCD_WIDTH,LCD_HEIGHT-36,GRID_BG);
  about_art(84,39,312,58,about_logo,GRID_HIGHLIGHT);
  grid_text(240,106,"NanoVNA-H4",&aa_font_17,240,GRID_SECONDARY,GRID_BG);
  grid_fill(30,119,420,1,GRID_BORDER);
  grid_fill(30,266,420,1,GRID_BORDER);
  for(int i=0;i<7;i++)about_line(32,133+i*19,labels[i],GRID_SECONDARY);
#ifdef BREEZE_PATCH
  about_line(448,133,BREEZE_VERSION "  \003  " BREEZE_PATCH,GRID_HIGHLIGHT);
#else
  about_line(448,133,BREEZE_VERSION,GRID_HIGHLIGHT);
#endif
  about_line(448,152,"NanoVNA-H " BREEZE_BASE_VERSION,GRID_TEXT);
  about_line(448,171,"STM32F303  \003  Cortex-M4",GRID_TEXT);
  char buf[12];plot_printf(buf,sizeof buf,"%u",(unsigned)sweep_points);
  about_line(448,190,buf,GRID_TEXT);
  about_line(448,209,"480 \005 320",GRID_TEXT);
  about_coffee();
  about_line(32,282,"\002 2019\0042026 NanoVNA.com  \003  GPL",GRID_SECONDARY);
  about_line(32,302,"Based on work by \001DiSlord and \001edy555",GRID_SECONDARY);
}
static void about_live(const char *time,int mv,int *previous){
  if(time){
    grid_fill(190,221,258,15,GRID_BG);
    about_line(448,228,time,GRID_TEXT);
  }
  if(mv!=*previous){
    *previous=mv;
    char buf[16]="---";
    if(mv>0)plot_printf(buf,sizeof buf,"%u.%03u V",mv/1000,mv%1000);
    grid_fill(340,240,108,15,GRID_BG);
    about_line(448,247,buf,GRID_TEXT);
  }
}
