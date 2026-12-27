/*
 * Copyright (c) 2019-2023, Dmitry (DiSlord) dislordlive@gmail.com
 * Based on TAKAHASHI Tomohiro (TTRFTECH) edy555@gmail.com
 * All rights reserved.
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * The software is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with GNU Radio; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */

#include "nanovna.h"
#include "hal.h"
#include "breeze_usb.h"
#include "chprintf.h"
#include <string.h>
#include <stddef.h>
#include "si5351.h"
#include "bands.h"
#include "modes.h"
#include "mode_store.h"
#include "cable_presets.h"
#include "breeze_version.h"

// Use size optimization (UI not need fast speed, better have smallest size)
#pragma GCC optimize ("Os")

// Hardware UI buttons/touch data / functions
#define NO_EVENT                    0
#define EVT_BUTTON_SINGLE_CLICK     0x01
#define EVT_BUTTON_DOUBLE_CLICK     0x02
#define EVT_BUTTON_DOWN_LONG        0x04
#define EVT_UP                      0x10
#define EVT_DOWN                    0x20
#define EVT_REPEAT                  0x40

#define BUTTON_DOWN_LONG_TICKS      MS2ST(500)   // 500ms
#define BUTTON_DOUBLE_TICKS         MS2ST(250)   // 250ms
#define BUTTON_REPEAT_TICKS         MS2ST( 30)   //  30ms
#define BUTTON_DEBOUNCE_TICKS       MS2ST( 20)   //  20ms

/* lever switch assignment */
#define BUTTON_DOWN                 (1<<GPIOA_LEVER1)
#define BUTTON_PUSH                 (1<<GPIOA_PUSH)
#define BUTTON_UP                   (1<<GPIOA_LEVER2)
#define READ_BUTTONS()              (palReadPort(GPIOA) & (BUTTON_DOWN | BUTTON_PUSH | BUTTON_UP))

static uint16_t  last_button = 0b0000;
static systime_t last_button_down_ticks;
static systime_t last_button_repeat_ticks;

// Touch screen
#define EVT_TOUCH_NONE              0
#define EVT_TOUCH_DOWN              1
#define EVT_TOUCH_PRESSED           2
#define EVT_TOUCH_RELEASED          3

#define TOUCH_INTERRUPT_ENABLED     1
static uint8_t touch_status_flag = 0;
static uint8_t last_touch_status = EVT_TOUCH_NONE;
static int16_t last_touch_x;
static int16_t last_touch_y;
uint8_t operation_requested = OP_NONE;

//==============================================
static uint16_t menu_button_height = MENU_BUTTON_HEIGHT(MENU_BUTTON_MIN);

enum {
  UI_NORMAL, UI_MENU, UI_KEYPAD,
#ifdef __SD_FILE_BROWSER__
  UI_BROWSER,
#endif
  UI_TUNE, UI_MULTI, UI_RESPONSE, UI_CABLE, UI_CABLE_PICKER, UI_TDR, UI_LC,
};

typedef struct {
  uint8_t bg;
  uint8_t fg;
  uint8_t border;
  int8_t  icon;
  union {
    int32_t  i;
    uint32_t u;
    float    f;
    const char *text;
  } p1;        // void data for label printf
  char label[32];
} button_t;

// Save/Load formats enum
#ifdef __USE_SD_CARD__
enum {
  FMT_S1P_FILE=0, FMT_S2P_FILE, FMT_BMP_FILE,
#ifdef __SD_CARD_DUMP_TIFF__
  FMT_TIF_FILE,
#endif
  FMT_CAL_FILE,
#ifdef __SD_CARD_DUMP_FIRMWARE__
  FMT_BIN_FILE,
#endif
};
#endif

// Keypad structures
// Enum for keypads_list
enum {
  KM_START = 0, KM_STOP, KM_CENTER, KM_SPAN, KM_CW, KM_STEP, KM_VAR, // frequency input
  KM_POINTS,
  KM_TOP, KM_nTOP,
  KM_BOTTOM, KM_nBOTTOM,
  KM_SCALE, KM_nSCALE,
  KM_REFPOS, KM_EDELAY, KM_VAR_DELAY, KM_S21OFFSET, KM_VELOCITY_FACTOR,
#ifdef __S11_CABLE_MEASURE__
  KM_ACTUAL_CABLE_LEN,
#endif
  KM_XTAL, KM_THRESHOLD, KM_VBAT,
#ifdef __S21_MEASURE__
  KM_MEASURE_R,
#endif
#ifdef __VNA_Z_RENORMALIZATION__
  KM_Z_PORT,
  KM_CAL_LOAD_R,
#endif
#ifdef __USE_RTC__
  KM_RTC_DATE,
  KM_RTC_TIME,
  KM_RTC_CAL,
#endif
#ifdef __USE_SD_CARD__
  KM_S1P_NAME, KM_S2P_NAME, KM_BMP_NAME, // Must be equal to Save/Load format enum (TODO fix this)
#ifdef __SD_CARD_DUMP_TIFF__
  KM_TIF_NAME,
#endif
  KM_CAL_NAME,
#ifdef __SD_CARD_DUMP_FIRMWARE__
  KM_BIN_NAME,
#endif
#endif
#if defined(LCD_480x320) && defined(__VNA_MEASURE_MODULE__) && defined(__USE_SD_CARD__)
  KM_BAND_EXPANSION, KM_BAND_START, KM_BAND_STOP, KM_CABLE_VF, KM_CABLE_LEN,
  KM_SET_MIN, KM_SET_MAX,
#endif
  KM_NONE
};

typedef struct {
  uint16_t x_offs;
  uint16_t y_offs;
  uint16_t width;
  uint16_t height;
} keypad_pos_t;

typedef struct {
  uint8_t size, type;
  struct {
  uint8_t pos;
   uint8_t   c;
  } buttons[];
} keypads_t;

typedef void (*keyboard_cb_t)(uint16_t data, button_t *b);
#define UI_KEYBOARD_CALLBACK(ui_kb_function_name) void ui_kb_function_name(uint16_t data, button_t *b)

typedef struct {
  uint8_t keypad_type;
  uint8_t data;
  const char *name;
  const keyboard_cb_t cb;
} __attribute__((packed)) keypads_list;

// Max keyboard input length
#define NUMINPUT_LEN 12
#if defined(FF_USE_LFN)
#define TXTINPUT_LEN (FF_MAX_LFN - 4)
#else
#define TXTINPUT_LEN (8)
#endif

#if NUMINPUT_LEN + 2 > TXTINPUT_LEN + 1
static char    kp_buf[NUMINPUT_LEN+2];  // !!!!!! WARNING size must be + 2 from NUMINPUT_LEN or TXTINPUT_LEN + 1
#else
static char    kp_buf[TXTINPUT_LEN+1];  // !!!!!! WARNING size must be + 2 from NUMINPUT_LEN or TXTINPUT_LEN + 1
#endif
static uint8_t ui_mode = UI_NORMAL;
static const keypads_t *keypads;
static uint8_t keypad_mode;
static uint8_t keyboard_temp;           // Use for custom keyboard processing
static uint8_t menu_current_level = 0;
#if defined(LCD_480x320) && defined(__VNA_MEASURE_MODULE__) && defined(__USE_SD_CARD__)
#define H4_GRID_MENU 1
#define BREEZE_ADAPTIVE_SD 1
#define BREEZE_LC 1
// Only new CPU-only UI state belongs in CCM; legacy state and DMA stay in SRAM.
#define H4_UI_CCM_ZERO __attribute__((section(".ram4_clear.h4_ui"), aligned(4)))
#define H4_UI_CCM_INIT __attribute__((section(".ram4_init.h4_ui"), aligned(4)))
// Temporary developer shortcut: tap top center to capture the current LCD.
#define H4_DEBUG_SCREENSHOT 1
static H4_UI_CCM_ZERO bool grid_menu_visible;
static H4_UI_CCM_ZERO bool profi_active, settings_session;
// Viewer flags: 4 active, 8 initial draw pending, low two bits saved sweep flags.
static H4_UI_CCM_ZERO uint8_t file_view;
// Runtime provenance only: SD names never enter profiles or calibration files.
static H4_UI_CCM_ZERO char cal_source_name[FF_LFN_BUF+1];
static H4_UI_CCM_ZERO uint8_t slot_terms[SAVEAREA_MAX];
static H4_UI_CCM_ZERO freq_t slot_bounds[SAVEAREA_MAX][2];
static H4_UI_CCM_ZERO uint8_t missing_slot; // one-based, zero means none
void ui_calibration_source_clear(void) { cal_source_name[0]=0; missing_slot=0; }
#include "breeze_sweep_settings.h"
static H4_UI_CCM_ZERO uint16_t breeze_cal_saved_points;
static void breeze_apply_global_enhanced(void) {
  cal_status=(cal_status&~CALSTAT_ENHANCED_RESPONSE)|
    (breeze_sweep_read(config._reserved).enhanced?CALSTAT_ENHANCED_RESPONSE:0);
}
static void breeze_apply_global_sweep(void) {
  breeze_sweep_settings g=breeze_sweep_read(config._reserved);
  set_bandwidth(g.bandwidth);
  set_power(g.power);
  breeze_apply_global_enhanced();
}
// Change only the calibration acquisition grid; return to the mode's grid
// after Done or Back. Coefficients retain their own calibration grid.
static void breeze_cal_prepare(void) {
  if (profi_active || breeze_cal_saved_points) return;
  breeze_cal_saved_points=sweep_points;
  breeze_apply_global_sweep();
  set_sweep_points(breeze_sweep_read(config._reserved).points);
}
static void breeze_cal_restore(void) {
  if (!breeze_cal_saved_points) return;
  uint16_t points=breeze_cal_saved_points;
  breeze_cal_saved_points=0;
  set_sweep_points(points);
}
bool ui_native_calibration_mode(void) { return profi_active; }
// Cache the visible menu, not a framebuffer. -1 means LCD content was lost.
static H4_UI_CCM_INIT int menu_drawn_layout = -1;
static H4_UI_CCM_ZERO const char *menu_drawn_title;
#define H4_TILE_CACHE_MAX 16u
static H4_UI_CCM_ZERO struct { uint32_t state; char label[64]; } menu_tile_cache[H4_TILE_CACHE_MAX];
static H4_UI_CCM_ZERO uint32_t menu_tile_valid;
// New CPU-only keyboard navigation state; do not move legacy SRAM objects.
static H4_UI_CCM_ZERO bool keypad_from_menu;
static H4_UI_CCM_ZERO int8_t keypad_menu_focus;

static bool menu_tile_changed(unsigned i, uint32_t state, const char *label) {
  if (i>=H4_TILE_CACHE_MAX) return true;
  uint32_t bit=UINT32_C(1)<<i;
  if ((menu_tile_valid&bit) && menu_tile_cache[i].state==state &&
      strcmp(menu_tile_cache[i].label,label)==0) return false;
  size_t len=strlen(label);
  if (len>=sizeof(menu_tile_cache[i].label)) {
    menu_tile_valid&=~bit;
    return true;
  }
  menu_tile_cache[i].state=state;
  memcpy(menu_tile_cache[i].label,label,len+1);
  menu_tile_valid|=bit;
  return true;
}
static void menu_invalidate_display(void) {
  menu_drawn_layout=-1;
  menu_tile_valid=0;
  menu_drawn_title=NULL;
}
#endif
static int8_t  selection = -1;

// UI menu structure
// Type of menu item:
enum {
  MT_NEXT = 0,       // reference is next menu or 0 if end
  MT_SUBMENU,        // reference is submenu button
  MT_CALLBACK,       // reference is pointer to: void ui_function_name(uint16_t data)
  MT_ADV_CALLBACK    // reference is pointer to: void ui_function_name(uint16_t data, button_t *b)
};

// Button definition (used in MT_ADV_CALLBACK for custom)
#define BUTTON_ICON_NONE            -1
#define BUTTON_ICON_NOCHECK          0
#define BUTTON_ICON_CHECK            1
#define BUTTON_ICON_GROUP            2
#define BUTTON_ICON_GROUP_CHECKED    3
#define BUTTON_ICON_CHECK_AUTO       4
#define BUTTON_ICON_CHECK_MANUAL     5

#define BUTTON_BORDER_WIDTH_MASK     0x07

// Define mask for draw border (if 1 use light color, if 0 dark)
#define BUTTON_BORDER_NO_FILL        0x08
#define BUTTON_BORDER_TOP            0x10
#define BUTTON_BORDER_BOTTOM         0x20
#define BUTTON_BORDER_LEFT           0x40
#define BUTTON_BORDER_RIGHT          0x80

#define BUTTON_BORDER_FLAT           0x00
#define BUTTON_BORDER_RISE           (BUTTON_BORDER_TOP|BUTTON_BORDER_RIGHT)
#define BUTTON_BORDER_FALLING        (BUTTON_BORDER_BOTTOM|BUTTON_BORDER_LEFT)

// Call back functions for MT_CALLBACK type
typedef void (*menuaction_cb_t)(uint16_t data);
#define UI_FUNCTION_CALLBACK(ui_function_name) void ui_function_name(uint16_t data)

typedef void (*menuaction_acb_t)(uint16_t data, button_t *b);
#define UI_FUNCTION_ADV_CALLBACK(ui_function_name) void ui_function_name(uint16_t data, button_t *b)

// Set structure align as WORD (save flash memory)
typedef struct {
  uint8_t type;
  uint8_t data;
  const char *label;
  const void *reference;
} __attribute__((packed)) menuitem_t;

static void ui_mode_normal(void);
static void ui_mode_menu(void);
static void ui_mode_keypad(int _keypad_mode);

static void menu_draw(uint32_t mask);
#ifdef H4_GRID_MENU
static void response_scale_keypad_done(unsigned upper, bool commit);
static void breeze_show_launcher(void);
static void breeze_header_status(bool force);
static void breeze_header_begin(const char *title, int height);
static bool breeze_cal_complete(void);
static bool breeze_osl(void);
static bool reflection_only(void);
void breeze_cal_sync(bool selected);
static void breeze_legacy_colors(uint16_t fg, uint16_t bg);
static bool breeze_message_draw(const char *header, const char *text);
static bool breeze_browser_button(int x,int y,int w,int h,unsigned border,bool focused,bool deleting,bool fill);
static bool breeze_browser_label(int x,int y,int w,int h,const char *text,pixel_t fg,pixel_t bg);
static pixel_t breeze_capture_feedback(bool ok);
#endif
static void menu_move_back(bool leave_ui);
static void menu_push_submenu(const menuitem_t *submenu);
static void menu_set_submenu(const menuitem_t *submenu);
#ifdef H4_GRID_MENU
static bool band_back_apply(void);
static UI_FUNCTION_CALLBACK(menu_theme_open_cb);
static UI_FUNCTION_CALLBACK(menu_theme_action_cb);
static UI_FUNCTION_ADV_CALLBACK(menu_theme_item_acb);
static void theme_menu_cancel(void);
static unsigned theme_tile_state(const menuitem_t *m);
static const menuitem_t menu_theme[9];
static void mode_disk_save(bool force);
static void mode_disk_write(bool force);
static bool mode_sd_reset(void);
static bool reset_cal_files(breeze_reset_scope_t scope);
static bool tune_band_return(void);
static void tune_open(uint16_t data);
static void response_open(void);
static void cable_open(void);
static void tdr_open(uint16_t data);
#ifdef BREEZE_ADAPTIVE_SD
static bool breeze_sd_cal_check(void);
static bool cable_cal_begin(void), cable_cal_collect(unsigned term), cable_cal_done(void), cable_cal_discard(void);
static unsigned cable_cal_progress(void);
// 0 invalid, 1 valid, 2 check pending after input dispatch.
static H4_UI_CCM_ZERO uint8_t cable_sd_header;
static H4_UI_CCM_ZERO bool lc_active;
static void lc_enter(uint16_t data);
static bool lc_frame(void);
#endif
static void response_restore_range(void);
static void tune_restore_range(void);
static void multi_leave(void);
#endif

// Icons for UI
#include "icons_menu.c"

static uint16_t get_buttons(void) {
  uint16_t cur_button = READ_BUTTONS();
#ifdef __FLIP_DISPLAY__
  // swap bits in byte (swap leveler left and right bits for rotated display)
  if (VNA_MODE(VNA_MODE_FLIP_DISPLAY) && (((cur_button>>GPIOA_LEVER1)^(cur_button>>GPIOA_LEVER2))&1)) cur_button^= (1<<GPIOA_LEVER1)|(1<<GPIOA_LEVER2);
#endif
  return cur_button;
}

static uint16_t btn_check(void) {
  systime_t ticks;
  // Debounce input
  while(TRUE){
    ticks = chVTGetSystemTimeX();
    if(ticks - last_button_down_ticks > BUTTON_DEBOUNCE_TICKS)
      break;
    chThdSleepMilliseconds(2);
  }
  uint16_t status = 0;
  uint16_t cur_button = get_buttons();
  // Detect only changed and pressed buttons
  uint16_t button_set = (last_button ^ cur_button) & cur_button;
  last_button_down_ticks = ticks;
  last_button = cur_button;

  if (button_set & BUTTON_PUSH)
    status |= EVT_BUTTON_SINGLE_CLICK;
  if (button_set & BUTTON_UP)
    status |= EVT_UP;
  if (button_set & BUTTON_DOWN)
    status |= EVT_DOWN;
  return status;
}

static uint16_t btn_wait_release(void) {
  while (TRUE) {
    systime_t ticks = chVTGetSystemTimeX();
    systime_t dt = ticks - last_button_down_ticks;
    // Debounce input
//    if (dt < BUTTON_DEBOUNCE_TICKS){
//      chThdSleepMilliseconds(10);
//      continue;
//    }
    chThdSleepMilliseconds(10);
    uint16_t cur_button = get_buttons();
    uint16_t changed = last_button ^ cur_button;
    if (dt >= BUTTON_DOWN_LONG_TICKS && (cur_button & BUTTON_PUSH))
      return EVT_BUTTON_DOWN_LONG;
    if (changed & BUTTON_PUSH) // release
      return EVT_BUTTON_SINGLE_CLICK;

    if (changed) {
      // finished
      last_button = cur_button;
      last_button_down_ticks = ticks;
      return 0;
    }

    if (dt > BUTTON_DOWN_LONG_TICKS &&
        ticks > last_button_repeat_ticks) {
      uint16_t status = 0;
      if (cur_button & BUTTON_DOWN)
        status |= EVT_DOWN | EVT_REPEAT;
      if (cur_button & BUTTON_UP)
        status |= EVT_UP | EVT_REPEAT;
      last_button_repeat_ticks = ticks + BUTTON_REPEAT_TICKS;
      return status;
    }
  }
}

#if 0
static void btn_wait(void) {
  while (READ_PORT()) chThdSleepMilliseconds(10);
}
#endif

#if 0
static void bubbleSort(uint16_t *v, int n) {
  bool swapped = true;
  int i = 0, j;
  while (i < n - 1 && swapped) { // keep going while we swap in the unordered part
    swapped = false;
    for (j = n - 1; j > i; j--) { // unordered part
      if (v[j] < v[j - 1]) {
        SWAP(uint16_t, v[j], v[j - 1]);
        swapped = true;
      }
    }
    i++;
  }
}
#endif

#define SOFTWARE_TOUCH
//*******************************************************************************
// Software Touch module
//*******************************************************************************
#ifdef SOFTWARE_TOUCH
static int touch_measure_y(void) {
  // drive low to high on X line (At this state after touch_prepare_sense)
//  palSetPadMode(GPIOB, GPIOB_XN, PAL_MODE_OUTPUT_PUSHPULL); //
//  palSetPadMode(GPIOA, GPIOA_XP, PAL_MODE_OUTPUT_PUSHPULL); //
  // drive low to high on X line (coordinates from top to bottom)
  palClearPad(GPIOB, GPIOB_XN);
//  palSetPad(GPIOA, GPIOA_XP);

  // open Y line (At this state after touch_prepare_sense)
//  palSetPadMode(GPIOB, GPIOB_YN, PAL_MODE_INPUT);        // Hi-z mode
  palSetPadMode(GPIOA, GPIOA_YP, PAL_MODE_INPUT_ANALOG);   // <- ADC_TOUCH_Y channel

//  chThdSleepMilliseconds(3);
  return adc_single_read(ADC_TOUCH_Y);
}

static int touch_measure_x(void) {
  // drive high to low on Y line (coordinates from left to right)
  palSetPad(GPIOB, GPIOB_YN);
  palClearPad(GPIOA, GPIOA_YP);
  // Set Y line as output
  palSetPadMode(GPIOB, GPIOB_YN, PAL_MODE_OUTPUT_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_YP, PAL_MODE_OUTPUT_PUSHPULL);
  // Set X line as input
  palSetPadMode(GPIOB, GPIOB_XN, PAL_MODE_INPUT);        // Hi-z mode
  palSetPadMode(GPIOA, GPIOA_XP, PAL_MODE_INPUT_ANALOG); // <- ADC_TOUCH_X channel
//  chThdSleepMilliseconds(3);
  return adc_single_read(ADC_TOUCH_X);
}
// Manually measure touch event
static inline int
touch_status(void)
{
  return adc_single_read(ADC_TOUCH_Y) > TOUCH_THRESHOLD;
}

static void touch_prepare_sense(void) {
  // Set Y line as input
  palSetPadMode(GPIOB, GPIOB_YN, PAL_MODE_INPUT);          // Hi-z mode
  palSetPadMode(GPIOA, GPIOA_YP, PAL_MODE_INPUT_PULLDOWN); // Use pull
  // drive high on X line (for touch sense on Y)
  palSetPad(GPIOB, GPIOB_XN);
  palSetPad(GPIOA, GPIOA_XP);
  // force high X line
  palSetPadMode(GPIOB, GPIOB_XN, PAL_MODE_OUTPUT_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_XP, PAL_MODE_OUTPUT_PUSHPULL);
//  chThdSleepMilliseconds(10); // Wait 10ms for denounce touch
}

#ifdef __REMOTE_DESKTOP__
static uint8_t touch_remote = REMOTE_NONE;
void remote_touch_set(uint16_t state, int16_t x, int16_t y) {
  touch_remote = state;
  if (x!=-1) last_touch_x = x;
  if (y!=-1) last_touch_y = y;
  handle_touch_interrupt();
}
#endif

static void touch_start_watchdog(void) {
  if (touch_status_flag&TOUCH_INTERRUPT_ENABLED) return;
  touch_status_flag^=TOUCH_INTERRUPT_ENABLED;
  adc_start_analog_watchdog();
#ifdef __REMOTE_DESKTOP__
  touch_remote = REMOTE_NONE;
#endif
}

static void touch_stop_watchdog(void) {
  if (!(touch_status_flag&TOUCH_INTERRUPT_ENABLED)) return;
  touch_status_flag^=TOUCH_INTERRUPT_ENABLED;
  adc_stop_analog_watchdog();
}

// Touch panel timer check (check press frequency 20Hz)
#if HAL_USE_GPT == TRUE
static const GPTConfig gpt3cfg = {
  1000,   // 1kHz timer clock.
  NULL,   // Timer callback.
  0x0020, // CR2:MMS=02 to output TRGO
  0
};

static void init_Timers(void) {
  gptStart(&GPTD3, &gpt3cfg);         // Init timer 3
  gptStartContinuous(&GPTD3, 10);     // Start timer 10ms period (use 1kHz clock)
}
#else
static void init_Timers(void) {
  initTimers();
  startTimer(TIM3, 10);               // Start timer 10ms period (use 1kHz clock)
}
#endif

//
// Touch init function init timer 3 trigger adc for check touch interrupt, and run measure
//
static void touch_init(void){
  // Prepare pin for measure touch event
  touch_prepare_sense();
  // Start touch interrupt, used timer_3 ADC check threshold:
  init_Timers();
  touch_start_watchdog();             // Start ADC watchdog (measure by timer 3 interval and trigger interrupt if touch pressed)
}

// Main software touch function, should:
// set last_touch_x and last_touch_x
// return touch status
static int touch_check_raw(void) {
  touch_stop_watchdog();

  int stat = touch_status();
  if (stat) {
    int y = touch_measure_y();
    int x = touch_measure_x();
    touch_prepare_sense();
    if (touch_status())
    {
      last_touch_x = x;
      last_touch_y = y;
    }
#ifdef __REMOTE_DESKTOP__
    touch_remote = REMOTE_NONE;
  } else {
    stat = touch_remote == REMOTE_PRESS;
#endif
  }

  if (stat != last_touch_status) {
    last_touch_status = stat;
    return stat ? EVT_TOUCH_PRESSED : EVT_TOUCH_RELEASED;
  }
  return stat ? EVT_TOUCH_DOWN : EVT_TOUCH_NONE;
}
//*******************************************************************************
// End Software Touch module
//*******************************************************************************
#endif // end SOFTWARE_TOUCH

//*******************************************************************************
//                           UI functions
//*******************************************************************************
#ifdef H4_DEBUG_SCREENSHOT
static void touch_position(int *x, int *y);
static void h4_save_numbered(bool s2p);
static void h4_write_warning(void);
static void h4_capture_screen(void) {h4_save_numbered(false);}
#endif

// Intercept only a new press, before dispatch to plot/menu/keypad/browser.
// Raw release waits and touch calibration deliberately bypass the shortcut.
static int touch_check(void) {
  int status = touch_check_raw();
#ifdef H4_DEBUG_SCREENSHOT
  if (!profi_active && status == EVT_TOUCH_PRESSED) {
    int x, y;
    touch_position(&x, &y);
    if (x >= LCD_WIDTH/2-24 && x < LCD_WIDTH/2+24 && y < 28) {
      do {
        chThdSleepMilliseconds(10);
        status = touch_check_raw();
      } while (status == EVT_TOUCH_PRESSED || status == EVT_TOUCH_DOWN);
      h4_capture_screen();
      return EVT_TOUCH_NONE;  // never forward this tap to the active screen
    }
  }
#endif
  return status;
}

static inline void touch_wait_release(void) {
  while (touch_check_raw() != EVT_TOUCH_RELEASED)
    ;
}

// Draw button function
static void ui_draw_button(uint16_t x, uint16_t y, uint16_t w, uint16_t h, button_t *b) {
  uint16_t type = b->border;
  uint16_t bw = type & BUTTON_BORDER_WIDTH_MASK;
  // Draw border if width > 0
  if (bw) {
    uint16_t br = LCD_RISE_EDGE_COLOR;
    uint16_t bd = LCD_FALLEN_EDGE_COLOR;
    lcd_set_background(type&BUTTON_BORDER_TOP    ? br : bd);lcd_fill(x,          y,           w, bw); // top
    lcd_set_background(type&BUTTON_BORDER_LEFT   ? br : bd);lcd_fill(x,          y,          bw,  h); // left
    lcd_set_background(type&BUTTON_BORDER_RIGHT  ? br : bd);lcd_fill(x + w - bw, y,          bw,  h); // right
    lcd_set_background(type&BUTTON_BORDER_BOTTOM ? br : bd);lcd_fill(x,          y + h - bw,  w, bw); // bottom
}
  // Set colors for button and text
  lcd_set_colors(b->fg, b->bg);
  if (type & BUTTON_BORDER_NO_FILL) return;
  lcd_fill(x + bw, y + bw, w - (bw * 2), h - (bw * 2));
}

// Draw message box function
void ui_message_box(const char *header, const char *text, uint32_t delay) {
#ifdef H4_GRID_MENU
  if (!profi_active && grid_menu_visible) menu_invalidate_display();
#endif
#ifdef H4_GRID_MENU
  if (!breeze_message_draw(header,text))
#endif
  {
  button_t b;
  int x , y;
  b.bg = LCD_MENU_COLOR;
  b.fg = LCD_MENU_TEXT_COLOR;
  b.border = BUTTON_BORDER_FLAT;
  if (header) {// Draw header
    ui_draw_button((LCD_WIDTH-MESSAGE_BOX_WIDTH)/2, LCD_HEIGHT/2-40, MESSAGE_BOX_WIDTH, 60, &b);
    x = (LCD_WIDTH-MESSAGE_BOX_WIDTH)/2 + 10;
    y = LCD_HEIGHT/2-40 + 5;
    lcd_drawstring(x, y, header);
    request_to_redraw(REDRAW_AREA);
  }
  if (text) {  // Draw window
    lcd_set_colors(LCD_MENU_TEXT_COLOR, LCD_FG_COLOR);
    lcd_fill((LCD_WIDTH-MESSAGE_BOX_WIDTH)/2+3, LCD_HEIGHT/2-40+FONT_STR_HEIGHT+8, MESSAGE_BOX_WIDTH-6, 60-FONT_STR_HEIGHT-8-3);
    x = (LCD_WIDTH-MESSAGE_BOX_WIDTH)/2 + 20;
    y = LCD_HEIGHT/2-40 + FONT_STR_HEIGHT + 8 + 14;
    lcd_drawstring(x, y, text);
    request_to_redraw(REDRAW_AREA);
  }
  }

#ifdef H4_DEBUG_SCREENSHOT
  // Keep the shortcut active in timed notifications as well.
  if (delay != 0) {
    while (delay) {
      uint32_t slice = delay > 50 ? 50 : delay;
      chThdSleepMilliseconds(slice);
      (void)touch_check();
      delay -= slice;
    }
    return;
  }
#endif
  do {
    chThdSleepMilliseconds(delay == 0 ? 50 : delay);
  } while (delay == 0 && btn_check() != EVT_BUTTON_SINGLE_CLICK && touch_check() != EVT_TOUCH_PRESSED);
}

static void getTouchPoint(uint16_t x, uint16_t y, const char *name, int16_t *data) {
  // Clear screen and ask for press
#ifdef H4_GRID_MENU
  breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#else
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#endif
  lcd_clear_screen();
#ifdef H4_GRID_MENU
  if (!profi_active) breeze_header_begin("",30);
  breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#endif
  lcd_blitBitmap(x, y, TOUCH_MARK_W, TOUCH_MARK_H, (const uint8_t*)touch_bitmap);
  lcd_printf((LCD_WIDTH-FONT_STR_WIDTH(18))/2, (LCD_HEIGHT-FONT_GET_HEIGHT)/2, "TOUCH %s *", name);
  // Wait release, and fill data
  touch_wait_release();
  data[0] = last_touch_x;
  data[1] = last_touch_y;
}

void ui_touch_cal_exec(void) {
  const uint16_t x1 = CALIBRATION_OFFSET - TOUCH_MARK_X;
  const uint16_t y1 = CALIBRATION_OFFSET - TOUCH_MARK_Y;
  const uint16_t x2 = LCD_WIDTH  - 1 - CALIBRATION_OFFSET - TOUCH_MARK_X;
  const uint16_t y2 = LCD_HEIGHT - 1 - CALIBRATION_OFFSET - TOUCH_MARK_Y;
  uint16_t p1 = 0, p2 = 2;
#ifdef __FLIP_DISPLAY__
  if (VNA_MODE(VNA_MODE_FLIP_DISPLAY)) {p1 = 2, p2 = 0;}
#endif
  getTouchPoint(x1, y1, "UPPER LEFT", &config._touch_cal[p1]);
  getTouchPoint(x2, y2, "LOWER RIGHT", &config._touch_cal[p2]);
}

static void touch_position(int *x, int *y) {
#ifdef __REMOTE_DESKTOP__
  if (touch_remote != REMOTE_NONE) {
    *x = last_touch_x;
    *y = last_touch_y;
    return;
  }
#endif
  int tx, ty;
  tx = (LCD_WIDTH - 1 - 2 * CALIBRATION_OFFSET)*(last_touch_x - config._touch_cal[0]) / (config._touch_cal[2] - config._touch_cal[0]) + CALIBRATION_OFFSET;
  if (tx<0) tx = 0; else if (tx>=LCD_WIDTH ) tx = LCD_WIDTH -1;
  ty = (LCD_HEIGHT- 1 - 2 * CALIBRATION_OFFSET)*(last_touch_y - config._touch_cal[1]) / (config._touch_cal[3] - config._touch_cal[1]) + CALIBRATION_OFFSET;
  if (ty<0) ty = 0; else if (ty>=LCD_HEIGHT) ty = LCD_HEIGHT-1;
#ifdef __FLIP_DISPLAY__
  if (VNA_MODE(VNA_MODE_FLIP_DISPLAY)) {
    tx = LCD_WIDTH - 1 - tx;
    ty = LCD_HEIGHT - 1 - ty;
  }
#endif
  *x = tx;
  *y = ty;
}

void ui_touch_draw_test(void) {
  int x0, y0;
  int x1, y1;
#ifdef H4_GRID_MENU
  breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#else
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#endif
  lcd_clear_screen();
#ifdef H4_GRID_MENU
  if (!profi_active) breeze_header_begin("Touch test",30);
  breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#endif
  lcd_drawstring(OFFSETX, LCD_HEIGHT - FONT_GET_HEIGHT, "TOUCH TEST: DRAG PANEL, PRESS BUTTON TO FINISH");

  while (1) {
    if (btn_check() & EVT_BUTTON_SINGLE_CLICK) break;
    if (touch_check() == EVT_TOUCH_PRESSED) {
      touch_position(&x0, &y0);
      do {
        lcd_printf(10, 30, "%3d %3d ", x0, y0);
        chThdSleepMilliseconds(50);
        touch_position(&x1, &y1);
        lcd_line(x0, y0, x1, y1);
        x0 = x1;
        y0 = y1;
      } while (touch_check_raw() != EVT_TOUCH_RELEASED);
#ifdef H4_GRID_MENU
      if (!profi_active) breeze_header_begin("Touch test",30);
      breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#endif
    }
  }
}

#ifdef QR_CODE_DRAW
// 31x31 QR code image
// https://github.com/DiSlord/NanoVNA-D
static const uint8_t qr_code_map[] = {
  0xff, 0xff, 0xff, 0xfe,
  0x80, 0xa2, 0x2e, 0x02,
  0xbe, 0xe8, 0xea, 0xfa,
  0xa2, 0xaa, 0x4a, 0x8a,
  0xa2, 0xce, 0xca, 0x8a,
  0xa2, 0xe8, 0x66, 0x8a,
  0xbe, 0x93, 0x8a, 0xfa,
  0x80, 0xaa, 0xaa, 0x02,
  0xff, 0xea, 0xaf, 0xfe,
  0xae, 0x58, 0xbb, 0x6a,
  0xab, 0x00, 0x60, 0x72,
  0xca, 0x63, 0x62, 0x0a,
  0xe1, 0xbd, 0xf9, 0x9e,
  0x8a, 0xa5, 0x32, 0x7a,
  0xbd, 0x8b, 0xba, 0x72,
  0xae, 0x40, 0x14, 0x3a,
  0xb3, 0xfe, 0x32, 0x7e,
  0x98, 0x58, 0xa8, 0xfa,
  0xe9, 0x30, 0x96, 0x62,
  0x8c, 0x27, 0x37, 0x9a,
  0xfb, 0xfd, 0x2a, 0xbe,
  0x96, 0xb1, 0x58, 0x16,
  0xff, 0xab, 0x9b, 0x8a,
  0x80, 0xac, 0x7a, 0xba,
  0xbe, 0xf6, 0x33, 0xbe,
  0xa2, 0xdc, 0xb0, 0x1a,
  0xa2, 0xd4, 0x31, 0x8a,
  0xa2, 0x87, 0x0d, 0xb2,
  0xbe, 0xc1, 0x2b, 0x1e,
  0x80, 0xbf, 0xbb, 0x9a,
  0xff, 0xff, 0xff, 0xfe,
};
#endif

#ifdef H4_GRID_MENU
static void breeze_about(void);
#endif
static void ui_show_version(void) {
#ifdef H4_GRID_MENU
  if(!profi_active){breeze_about();return;}
#endif
  int x = 5, y = 5, i = 1;
  int str_height = FONT_STR_HEIGHT + 2;
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
  lcd_clear_screen();
  uint16_t shift = 0b00010010000;
#ifdef H4_GRID_MENU
  breeze_legacy_colors(LCD_TRACE_2_COLOR,LCD_BG_COLOR);
#else
  lcd_set_colors(LCD_TRACE_2_COLOR,LCD_BG_COLOR);
#endif
  lcd_drawstring_size(BOARD_NAME, x , y, 3);
  y+=FONT_GET_HEIGHT*3+3-5;
#ifdef H4_GRID_MENU
  breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#else
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#endif
  while (info_about[i]) {
    do {shift>>=1; y+=5;} while (shift&1);
    lcd_drawstring(x, y+=str_height-5, info_about[i++]);
  }
  lcd_printf(x, y+= str_height, "TCXO = %q" S_Hz, config._xtal_freq);

  y+=str_height*2;
  // Update battery and time
  uint16_t cnt = 0;
  while (true) {
    if (touch_check() == EVT_TOUCH_PRESSED)
      break;
    if (btn_check() & EVT_BUTTON_SINGLE_CLICK)
      break;
    chThdSleepMilliseconds(40);
    if ((cnt++)&0x07) continue; // Not update time so fast

#ifdef __USE_RTC__
    uint32_t tr = rtc_get_tr_bin(); // TR read first
    uint32_t dr = rtc_get_dr_bin(); // DR read second
    lcd_printf(x, y, "Time: 20%02d/%02d/%02d %02d:%02d:%02d" " (LS%c)",
      RTC_DR_YEAR(dr),
      RTC_DR_MONTH(dr),
      RTC_DR_DAY(dr),
      RTC_TR_HOUR(dr),
      RTC_TR_MIN(dr),
      RTC_TR_SEC(dr),
      (RCC->BDCR & STM32_RTCSEL_MASK) == STM32_RTCSEL_LSE ? 'E' : 'I');
#endif
#if 1
    uint32_t vbat=adc_vbat_read();
    lcd_printf(x, y + str_height, "Batt: %d.%03d" S_VOLT, vbat/1000, vbat%1000);
#endif
  }
}

#ifdef __DFU_SOFTWARE_MODE__
void ui_enter_dfu(void) {
  touch_stop_watchdog();
  int x = 5, y = 20;
#ifdef H4_GRID_MENU
  breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#else
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
#endif
  // leave a last message 
  lcd_clear_screen();
#ifdef H4_GRID_MENU
  if (!profi_active) {breeze_header_begin("Firmware update",36);y=45;
    breeze_legacy_colors(LCD_FG_COLOR,LCD_BG_COLOR);}
#endif
  lcd_drawstring(x, y, "DFU: Device Firmware Update Mode\n"
                       "To exit DFU mode, please reset device yourself.");
  boardDFUEnter();
}
#endif

static bool select_lever_mode(int mode) {
  if (lever_mode == mode) return false;
  lever_mode = mode;
  request_to_redraw(REDRAW_BACKUP | REDRAW_FREQUENCY | REDRAW_MARKER);
  return true;
}

#ifdef H4_GRID_MENU
#include "breeze_cal_steps.h"
static const menuitem_t menu_calop[];
// Previously saved coefficients must not count as measurements in a new session.
static uint8_t solt_progress;
#endif
static UI_FUNCTION_ADV_CALLBACK(menu_calop_acb) {
  static const struct {uint8_t mask, next;} c_list[5]={
     [CAL_LOAD] = {CALSTAT_LOAD,  3},
     [CAL_OPEN] = {CALSTAT_OPEN,  1},
     [CAL_SHORT]= {CALSTAT_SHORT, 2},
     [CAL_THRU] = {CALSTAT_THRU,  5},  //to cal done
     [CAL_ISOLN]= {CALSTAT_ISOLN, 4},
  };
  if (b){
#ifdef H4_GRID_MENU
    if (!profi_active) return;
#endif
    if (cal_status & c_list[data].mask) b->icon = BUTTON_ICON_CHECK;
    return;
  }
  // TODO: Hack! reset button state
  last_button = 0;
#ifdef H4_GRID_MENU
  breeze_cal_prepare();
  // Never mix a new Breeze session with old THRU/ISOLN or reflection terms.
  if(!profi_active && !solt_progress)cal_status=0;
#endif
  cal_collect(data);
#ifdef H4_GRID_MENU
  if (!profi_active) {
    breeze_apply_global_enhanced();
    solt_progress |= 1u<<data;
    selection=cal_next_index(menu_calop,solt_progress,breeze_osl()?3:CAL_TYPE_COUNT);
    return;
  }
#endif
  selection = c_list[data].next;
}

static UI_FUNCTION_ADV_CALLBACK(menu_cal_enh_acb) {
  (void)data;
#ifdef H4_GRID_MENU
  if (!profi_active) {
    breeze_sweep_settings g=breeze_sweep_read(config._reserved);
    if (b) {
      plot_printf(b->label,sizeof(b->label),"Enhanced Response\n%s",g.enhanced?"ON":"OFF");
      return;
    }
    g.enhanced=!g.enhanced;
    breeze_sweep_write(config._reserved,g);
    breeze_apply_global_enhanced();
    sweep_mode|=SWEEP_ONCE;
    request_to_redraw(REDRAW_CAL_STATUS | REDRAW_PLOT);
    return;
  }
#endif
  if (b) {
    b->icon = (cal_status&CALSTAT_ENHANCED_RESPONSE) ? BUTTON_ICON_CHECK : BUTTON_ICON_NOCHECK;
    return;
  }
  // toggle applying correction
  cal_status ^= CALSTAT_ENHANCED_RESPONSE;
  request_to_redraw(REDRAW_CAL_STATUS);
}

extern const menuitem_t menu_save[];
static UI_FUNCTION_CALLBACK(menu_caldone_cb) {
  cal_done();
#ifdef H4_GRID_MENU
  if (!profi_active) breeze_apply_global_enhanced();
#endif
  menu_move_back(false);
#ifdef H4_GRID_MENU
  // Done already committed coefficients in RAM. No storage is required.
  if (!profi_active && (disk_status(0)&STA_NOINIT)) return;
#endif
  if (data == 0)
    menu_push_submenu(menu_save);
}

static UI_FUNCTION_CALLBACK(menu_cal_reset_cb) {
  (void)data;
  // RESET
  cal_status&= CALSTAT_ENHANCED_RESPONSE; // leave ER state
  lastsaveid = NO_SAVE_SLOT;
#ifdef H4_GRID_MENU
  ui_calibration_source_clear();
#endif
  //set_power(SI5351_CLK_DRIVE_STRENGTH_AUTO);
  request_to_redraw(REDRAW_CAL_STATUS);
}

extern const menuitem_t menu_recall[];
#ifdef H4_GRID_MENU
static void cal_pick_open(void);
#endif
static UI_FUNCTION_ADV_CALLBACK(menu_cal_range_acb) {
  (void)data;
  bool calibrated = cal_status & (CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_ED|CALSTAT_EX|CALSTAT_OPEN|CALSTAT_SHORT|CALSTAT_THRU);
#ifdef H4_GRID_MENU
  if (!profi_active) {
    if (!b) { cal_pick_open(); return; }
    if (!calibrated) { strcpy(b->label,"Calibration\nNot set"); return; }
  }
#endif
  if (!calibrated) return;
  if (b){
      b->bg = (cal_status&CALSTAT_INTERPOLATED) ? LCD_INTERP_CAL_COLOR : LCD_MENU_COLOR;
      plot_printf(b->label, sizeof(b->label), "CAL: %dp\n %.6F" S_Hz "\n %.6F" S_Hz, cal_sweep_points, (float)cal_frequency0, (float)cal_frequency1);
    return;
  }
  // Reset range to calibration
  if (cal_status & CALSTAT_INTERPOLATED){
    reset_sweep_frequency();
#ifdef H4_GRID_MENU
    if (!profi_active) return; // the Breeze global output power is authoritative
#endif
    set_power(cal_power);
  }
}

static UI_FUNCTION_ADV_CALLBACK(menu_cal_apply_acb) {
  (void)data;
  if (b){
    b->icon = (cal_status&CALSTAT_APPLY) ? BUTTON_ICON_CHECK : BUTTON_ICON_NOCHECK;
    return;
  }
  // toggle applying correction
  cal_status ^= CALSTAT_APPLY;
  request_to_redraw(REDRAW_CAL_STATUS);
}

#ifdef H4_GRID_MENU
static void slot_label(unsigned id,button_t *b) {
  const freq_t *f=slot_bounds[id];
  if (!f[0]) plot_printf(b->label,sizeof b->label,"C%u Empty",id);
  else plot_printf(b->label,sizeof b->label,"C%u %.5F" S_Hz "\n   %.5F" S_Hz,id,(float)f[0],(float)f[1]);
}
#endif
static UI_FUNCTION_ADV_CALLBACK(menu_recall_acb) {
  if (b){
#ifdef H4_GRID_MENU
    slot_label(data,b);
    if (slot_bounds[data][0] && lastsaveid==data) b->icon=BUTTON_ICON_CHECK;
#else
    const properties_t *p=get_properties(data);
    if (p) plot_printf(b->label,sizeof b->label,"%.6F" S_Hz "\n%.6F" S_Hz,(float)p->_frequency0,(float)p->_frequency1);
    else b->p1.u=data;
    if (lastsaveid==data) b->icon=BUTTON_ICON_CHECK;
#endif
    return;
  }
#ifdef H4_GRID_MENU
  if (!slot_bounds[data][0]) return;
  if (!profi_active) { load_calibration_only(data); return; }
#endif
  load_properties(data);
}

enum {
 MENU_CONFIG_TOUCH_CAL = 0,
 MENU_CONFIG_TOUCH_TEST,
 MENU_CONFIG_VERSION,
 MENU_CONFIG_SAVE,
 MENU_CONFIG_RESET,
 MENU_CONFIG_LOAD,
};

static UI_FUNCTION_CALLBACK(menu_config_cb) {
  switch (data) {
  case MENU_CONFIG_TOUCH_CAL:
      ui_touch_cal_exec();
      break;
  case MENU_CONFIG_TOUCH_TEST:
      ui_touch_draw_test();
      break;
  case MENU_CONFIG_VERSION:
      ui_show_version();
      break;
  case MENU_CONFIG_SAVE:
      config_save();
      menu_move_back(true);
      return;
  case MENU_CONFIG_RESET:
      clear_all_config_prop_data();
      NVIC_SystemReset();
      break;
#if defined(__SD_CARD_LOAD__) && !defined(__SD_FILE_BROWSER__)
  case MENU_CONFIG_LOAD:
      if (!sd_card_load_config())
        ui_message_box("Error", "No config.ini", 2000);
      break;
#endif
  }
  ui_mode_normal();
  request_to_redraw(REDRAW_ALL);
}

#ifdef __DFU_SOFTWARE_MODE__
static UI_FUNCTION_CALLBACK(menu_dfu_cb) {
  (void)data;
  ui_enter_dfu();
}
#endif

static UI_FUNCTION_ADV_CALLBACK(menu_save_acb) {
  if (b){
#ifdef H4_GRID_MENU
    slot_label(data,b);
#else
    const properties_t *p=get_properties(data);
    if (p) plot_printf(b->label,sizeof b->label,"%.6F" S_Hz "\n%.6F" S_Hz,(float)p->_frequency0,(float)p->_frequency1);
    else b->p1.u=data;
#endif
    return;
  }
#ifdef H4_GRID_MENU
  int result = profi_active ? caldata_save(data) : caldata_save_only(data);
#else
  int result = caldata_save(data);
#endif
#ifdef H4_GRID_MENU
  if (result != 0) {
    ui_message_box("Save failed","Check microSD",1500);
    menu_invalidate_display();
    return;
  }
#endif
  if (result == 0) {
#ifdef H4_GRID_MENU
    menu_move_back(profi_active);
#else
    menu_move_back(true);
#endif
    request_to_redraw(REDRAW_BACKUP | REDRAW_CAL_STATUS);
  }
}

static UI_FUNCTION_ADV_CALLBACK(menu_trace_acb) {
  if (b){
    if (trace[data].enabled){
      b->bg = LCD_TRACE_1_COLOR + data;
      if (data == selection) b->bg = LCD_MENU_ACTIVE_COLOR;
      if (current_trace == data)
        b->icon = BUTTON_ICON_CHECK;
    }
    b->p1.u = data;
    return;
  }

  if (trace[data].enabled && data != current_trace) // for enabled trace and not current trace
    set_active_trace(data);                         // make active
  else                                              //
    set_trace_enable(data, !trace[data].enabled);   // toggle trace enable
}

extern const menuitem_t menu_trace[];
static UI_FUNCTION_ADV_CALLBACK(menu_traces_acb) {
  (void)data;
  if (b) {
    if (current_trace == TRACE_INVALID) return;
    b->bg = LCD_TRACE_1_COLOR + current_trace;
//    b->p1.u = current_trace;
    return;
  }
  menu_push_submenu(menu_trace);
}

extern const menuitem_t menu_marker_s11smith[];
extern const menuitem_t menu_marker_s21smith[];
static uint8_t get_smith_format(void) {return (current_trace != TRACE_INVALID) ? trace[current_trace].smith_format : 0;}

static UI_FUNCTION_ADV_CALLBACK(menu_marker_smith_acb) {
  if (b) {
    b->icon = get_smith_format() == data ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    b->p1.text = get_smith_format_names(data);
    return;
  }
  if (current_trace == TRACE_INVALID) return;
  trace[current_trace].smith_format = data;
  request_to_redraw(REDRAW_AREA | REDRAW_MARKER);
}

#define F_S11     0x00
#define F_S21     0x80
static UI_FUNCTION_ADV_CALLBACK(menu_format_acb) {
  if (current_trace == TRACE_INVALID) return; // Not apply any for invalid traces
  uint16_t format = data & (~F_S21);
  uint16_t channel = data & F_S21 ? 1 : 0;
  if (b) {
    if (trace[current_trace].type == format && trace[current_trace].channel == channel)
      b->icon = BUTTON_ICON_CHECK;
    if (format == TRC_SMITH) {
      uint8_t marker_smith_format = get_smith_format();
      if ((channel == 0 && !S11_SMITH_VALUE(marker_smith_format)) ||
          (channel == 1 && !S21_SMITH_VALUE(marker_smith_format))) return;
      plot_printf(b->label, sizeof(b->label), "%s\n" R_LINK_COLOR "%s", get_trace_typename(TRC_SMITH, marker_smith_format), get_smith_format_names(marker_smith_format));
    }
    else
      b->p1.text = get_trace_typename(format, -1);
    return;
  }

  if (format == TRC_SMITH && trace[current_trace].type == TRC_SMITH && trace[current_trace].channel == channel)
    menu_push_submenu(channel == 0 ? menu_marker_s11smith : menu_marker_s21smith);
  else
    set_trace_type(current_trace, format, channel);
}

static UI_FUNCTION_ADV_CALLBACK(menu_channel_acb) {
  (void)data;
  if (current_trace == TRACE_INVALID) {if (b) b->p1.text = ""; return;}
  int ch = trace[current_trace].channel;
  if (b){
    b->p1.text = ch == 0 ? "S11 (REFL)" : "S21 (THRU)";
    return;
  }
  // Change channel only if trace type available for this
  if ((1<<(trace[current_trace].type)) & S11_AND_S21_TYPE_MASK)
  set_trace_channel(current_trace, ch^1);
}

static UI_FUNCTION_ADV_CALLBACK(menu_transform_window_acb) {
  const char *text = "";
  switch(props_mode & TD_WINDOW){
    case TD_WINDOW_MINIMUM: text = "MINIMUM"; data = TD_WINDOW_NORMAL;  break;
    case TD_WINDOW_NORMAL:  text = "NORMAL";  data = TD_WINDOW_MAXIMUM; break;
    case TD_WINDOW_MAXIMUM: text = "MAXIMUM"; data = TD_WINDOW_MINIMUM; break;
  }
  if(b){
    b->p1.text = text;
    return;
  }
  props_mode = (props_mode & ~TD_WINDOW) | data;
}

static UI_FUNCTION_ADV_CALLBACK(menu_transform_acb) {
  (void)data;
  if(b){
    if (props_mode & DOMAIN_TIME) b->icon = BUTTON_ICON_CHECK;
    b->p1.text = (props_mode&DOMAIN_TIME) ? "ON" : "OFF";
    return;
  }
  props_mode ^= DOMAIN_TIME;
  select_lever_mode(LM_MARKER);
  request_to_redraw(REDRAW_FREQUENCY | REDRAW_AREA);
}

static UI_FUNCTION_ADV_CALLBACK(menu_transform_filter_acb) {
  if(b){
    b->icon = (props_mode & TD_FUNC) == data ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    return;
  }
  props_mode = (props_mode & ~TD_FUNC) | data;
}

const menuitem_t menu_bandwidth[];
static UI_FUNCTION_ADV_CALLBACK(menu_bandwidth_sel_acb) {
  (void)data;
  if (b){
#ifdef H4_GRID_MENU
    b->p1.u = get_bandwidth_frequency(settings_session?breeze_sweep_read(config._reserved).bandwidth:config._bandwidth);
#else
    b->p1.u = get_bandwidth_frequency(config._bandwidth);
#endif
    return;
  }
  menu_push_submenu(menu_bandwidth);
}

static UI_FUNCTION_ADV_CALLBACK(menu_bandwidth_acb) {
  if (b){
    uint16_t bw=config._bandwidth;
#ifdef H4_GRID_MENU
    if (settings_session) bw=breeze_sweep_read(config._reserved).bandwidth;
#endif
    b->icon = bw == data ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    b->p1.u = get_bandwidth_frequency(data);
    return;
  }
#ifdef H4_GRID_MENU
  if (settings_session) {
    breeze_sweep_settings g=breeze_sweep_read(config._reserved);
    g.bandwidth=data;breeze_sweep_write(config._reserved,g);
  }
#endif
  set_bandwidth(data);
}

typedef struct {
  const char* text;
  uint16_t update_flag;
} __attribute__((packed)) vna_mode_data_t;

const vna_mode_data_t vna_mode_data[] = {
//                        text (if 0 use checkbox) Redraw flags on change
  [VNA_MODE_AUTO_NAME]   = {0,                     REDRAW_BACKUP},
#ifdef __USE_SMOOTH__
  [VNA_MODE_SMOOTH]      = {"Geom\0Arith",         REDRAW_BACKUP},
#endif
#ifdef __USE_SERIAL_CONSOLE__
  [VNA_MODE_CONNECTION]  = {"USB\0SERIAL",         REDRAW_BACKUP},
#endif
  [VNA_MODE_SEARCH]      = {"MAXIMUM\0MINIMUM",    REDRAW_BACKUP},
  [VNA_MODE_SHOW_GRID]   = {0,                     REDRAW_BACKUP | REDRAW_AREA},
  [VNA_MODE_DOT_GRID]    = {0,                     REDRAW_BACKUP | REDRAW_AREA},
#ifdef __USE_BACKUP__
  [VNA_MODE_BACKUP]      = {0,                     REDRAW_BACKUP},
#endif
#ifdef __FLIP_DISPLAY__
  [VNA_MODE_FLIP_DISPLAY]= {0,                     REDRAW_BACKUP | REDRAW_ALL},
#endif
#ifdef __DIGIT_SEPARATOR__
  [VNA_MODE_SEPARATOR]   = {"DOT '.'\0COMMA ','",  REDRAW_BACKUP | REDRAW_MARKER | REDRAW_FREQUENCY},
#endif
#ifdef __SD_CARD_DUMP_TIFF__
  [VNA_MODE_TIFF]        = {"BMP\0TIFF",           REDRAW_BACKUP},
#endif
#ifdef __USB_UID__
  [VNA_MODE_USB_UID]      = {0,                    REDRAW_BACKUP},
#endif
};

void apply_VNA_mode(uint16_t idx, vna_mode_ops operation) {
  uint32_t m = 1<<idx;
  uint32_t old = config._vna_mode;
       if (operation == VNA_MODE_CLR) config._vna_mode&=~m; // clear
  else if (operation == VNA_MODE_SET) config._vna_mode|= m; // set
  else                            config._vna_mode^= m; // toggle
  if (old == config._vna_mode) return;
  request_to_redraw(vna_mode_data[idx].update_flag);
  // Custom processing after apply
  switch(idx) {
#ifdef __USE_SERIAL_CONSOLE__
    case VNA_MODE_CONNECTION: shell_reset_console(); break;
#endif
    case VNA_MODE_SEARCH:
      marker_search();
#ifdef UI_USE_LEVELER_SEARCH_MODE
      select_lever_mode(LM_SEARCH);
#endif
    break;
#ifdef __FLIP_DISPLAY__
    case VNA_MODE_FLIP_DISPLAY:
      lcd_set_flip(VNA_MODE(VNA_MODE_FLIP_DISPLAY));
#ifdef H4_GRID_MENU
      // The next menu_draw must repaint the header, gaps and every tile.
      menu_invalidate_display();
#endif
      draw_all();
    break;
#endif
  }
}

static UI_FUNCTION_ADV_CALLBACK(menu_vna_mode_acb) {
  if (b) {
    const char *t = vna_mode_data[data].text;
    if (t == 0)
      b->icon = VNA_MODE(data) ? BUTTON_ICON_CHECK : BUTTON_ICON_NOCHECK;
    else
      b->p1.text = VNA_MODE(data) ? t + strlen(t) + 1 : t;
    return;
  }
  apply_VNA_mode(data, VNA_MODE_TOGGLE);
}

#ifdef __USE_SMOOTH__
static UI_FUNCTION_ADV_CALLBACK(menu_smooth_acb) {
  if (b){
    b->icon = get_smooth_factor() == data ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    b->p1.u = data;
    return;
  }
  set_smooth_factor(data);
}
#endif

const menuitem_t menu_sweep_points[];
static UI_FUNCTION_ADV_CALLBACK(menu_points_sel_acb) {
  (void)data;
  if (b){
#ifdef H4_GRID_MENU
    b->p1.u = settings_session?breeze_sweep_read(config._reserved).points:sweep_points;
#else
    b->p1.u = sweep_points;
#endif
    return;
  }
#ifdef H4_GRID_MENU
  // Breeze starts at the first preset, skipping native SET POINTS.
  // Reuse the same table and its Back item without duplicating Flash data.
  menu_push_submenu(profi_active ? menu_sweep_points : menu_sweep_points + 1);
#else
  menu_push_submenu(menu_sweep_points);
#endif
}

static const uint16_t point_counts_set[POINTS_SET_COUNT] = POINTS_SET;
static UI_FUNCTION_ADV_CALLBACK(menu_points_acb) {
  uint16_t p_count = point_counts_set[data];
  if (b){
    uint16_t points=sweep_points;
#ifdef H4_GRID_MENU
    if (settings_session) points=breeze_sweep_read(config._reserved).points;
#endif
    b->icon = points == p_count ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    b->p1.u = p_count;
    return;
  }
#ifdef H4_GRID_MENU
  if (settings_session) {
    breeze_sweep_settings g=breeze_sweep_read(config._reserved);
    g.points=p_count;breeze_sweep_write(config._reserved,g);
  }
#endif
  // An explicit choice also updates the current Breeze mode's point count.
  set_sweep_points(p_count);
}

const menuitem_t menu_power[];
static UI_FUNCTION_ADV_CALLBACK(menu_power_sel_acb) {
  (void)data;
  if (b){
#ifdef H4_GRID_MENU
    if (settings_session) {
      uint8_t power=breeze_sweep_read(config._reserved).power;
      if (power==SI5351_CLK_DRIVE_STRENGTH_AUTO)
        plot_printf(b->label,sizeof(b->label),"Output power\nAuto");
      else plot_printf(b->label,sizeof(b->label),"Output power\n%u m" S_AMPER,2+power*2);
      return;
    }
#endif
    if (current_props._power != SI5351_CLK_DRIVE_STRENGTH_AUTO)
      plot_printf(b->label, sizeof(b->label), "POWER" R_LINK_COLOR "  %um" S_AMPER, 2+current_props._power*2);
    return;
  }
  menu_push_submenu(menu_power);
}

static UI_FUNCTION_ADV_CALLBACK(menu_power_acb) {
  if (b){
    uint8_t power=current_props._power;
#ifdef H4_GRID_MENU
    if (settings_session) power=breeze_sweep_read(config._reserved).power;
#endif
    b->icon = power == data ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    b->p1.u = 2+data*2;
    return;
  }
#ifdef H4_GRID_MENU
  if (settings_session) {
    breeze_sweep_settings g=breeze_sweep_read(config._reserved);
    g.power=data;breeze_sweep_write(config._reserved,g);
  }
#endif
  set_power(data);
}

// Process keyboard button callback, and run keyboard function
static void ui_keyboard_cb(uint16_t data, button_t *b);
static UI_FUNCTION_ADV_CALLBACK(menu_keyboard_acb) {
  if (data == KM_VAR && lever_mode == LM_EDELAY) // JOG STEP button auto set (e-delay or frequency step)
    data = KM_VAR_DELAY;
  if (b) {
    ui_keyboard_cb(data, b);
    return;
  }
  ui_mode_keypad(data);
}

// Custom keyboard menu button callback (depend from current trace)
static UI_FUNCTION_ADV_CALLBACK(menu_scale_keyboard_acb) {
  // Not apply amplitude / scale / ref for invalid or polar graph
  if (current_trace == TRACE_INVALID) return;
  uint32_t type_mask = 1<<trace[current_trace].type;
  if ((type_mask & ROUND_GRID_MASK) && data != KM_SCALE) return;
  // Nano scale values
  uint32_t nano_keyb_type = (1<<KM_TOP) | (1<<KM_BOTTOM) | (1<<KM_SCALE);
  if ((type_mask & NANO_TYPE_MASK) && ((1<<data) & nano_keyb_type)) data++;
  menu_keyboard_acb(data, b);
}

//
// Auto scale active trace
// Calculate reference and scale values depend from max and min trace values (aligning with 'beautiful' borders)
//
static UI_FUNCTION_CALLBACK(menu_auto_scale_cb) {
  (void)data;
  if (current_trace == TRACE_INVALID) return;
  int type = trace[current_trace].type;
  get_value_cb_t c = trace_info_list[type].get_value_cb;          // Get callback for value calculation
  if (c == NULL) return;                                          // No callback, skip                                                   // No callback, skip
  float (*array)[2] = measured[trace[current_trace].channel];
  float min_val, max_val;                                         // search min and max trace values
  int i = 0;
  do {
    float v = c(i, array[i]);                                     // get trace value
    if (vna_isinff(v)) return;                                    // prevent inf scale search
    if (i == 0) {min_val = max_val = v; continue;}                // first point -> init min and max
    if (max_val < v) max_val = v;                                 // set max
    if (min_val > v) min_val = v;                                 // set min
  } while (++i < sweep_points);
  const float N = NGRIDY;                                         // Grid count
  float delta = max_val - min_val;                                // delta
  float mid   = (max_val + min_val) * 0.5f;                       // middle point (align around it)
       if (min_val != max_val) delta*= 1.1f;                      // if max != min use 5% margins
  else if (min_val ==    0.0f) delta = 2.0f;                      // on zero use fixed delta
  else                         delta = vna_fabsf(min_val) * 1.2f; // use 10% margin from value
  float nice_step = 1.0f, temp = delta;                           // Search best step
  while (temp <   1.0f) {temp*= 10.0f; nice_step*=  0.1f;}
  while (temp >= 10.0f) {temp*=  0.1f; nice_step*= 10.0f;}
  delta*= 2.0f / N;
  while (delta < nice_step) nice_step/= 2.0f;                     // Search substep (grid scale)
  if (type == TRC_SWR) mid-= 1.0f;                                // Hack for SWR trace!
  set_trace_scale(current_trace, nice_step);
  set_trace_refpos(current_trace, (N / 2.0f) - ((int32_t)(mid / nice_step + 0.5f)));
  ui_mode_normal();
}

static UI_FUNCTION_ADV_CALLBACK(menu_pause_acb) {
  (void)data;
  if (b){
    b->p1.text = (sweep_mode & SWEEP_ENABLE) ? "PAUSE" : "RESUME";
    b->icon = (sweep_mode & SWEEP_ENABLE) ? BUTTON_ICON_NOCHECK : BUTTON_ICON_CHECK;
    return;
  }
  toggle_sweep();
}

#define UI_MARKER_EDELAY 6
static UI_FUNCTION_CALLBACK(menu_marker_op_cb) {
  freq_t freq = get_marker_frequency(active_marker);
  if (freq == 0)
    return; // no active marker
  switch (data) {
  case ST_START:
  case ST_STOP:
  case ST_CENTER:
    set_sweep_frequency(data, freq);
    break;
  case ST_SPAN:
    if (previous_marker == MARKER_INVALID || active_marker == previous_marker) {
      // if only 1 marker is active, keep center freq and make span the marker comes to the edge
      freq_t center = get_sweep_frequency(ST_CENTER);
      freq_t span = center > freq ? center - freq : freq - center;
      set_sweep_frequency(ST_SPAN, span * 2);
    } else {
      // if 2 or more marker active, set start and stop freq to each marker
      freq_t freq2 = get_marker_frequency(previous_marker);
      if (freq2 == 0)
        return;
      if (freq > freq2) SWAP(freq_t, freq2, freq);
      set_sweep_frequency(ST_START, freq);
      set_sweep_frequency(ST_STOP, freq2);
    }
    break;
  case UI_MARKER_EDELAY:
    if (current_trace != TRACE_INVALID) {
      int ch = trace[current_trace].channel;
      float (*array)[2] = measured[ch];
      int index = markers[active_marker].index;
      float v = groupdelay_from_array(index, array[index]);
      set_electrical_delay(ch, current_props._electrical_delay[ch] + v);
    }
    break;
  }
  ui_mode_normal();
}

static UI_FUNCTION_CALLBACK(menu_marker_search_dir_cb) {
  marker_search_dir(markers[active_marker].index, data == MK_SEARCH_RIGHT ? MK_SEARCH_RIGHT : MK_SEARCH_LEFT);
  props_mode&=~TD_MARKER_TRACK;
#ifdef UI_USE_LEVELER_SEARCH_MODE
  select_lever_mode(LM_SEARCH);
#endif
}

static UI_FUNCTION_ADV_CALLBACK(menu_marker_tracking_acb) {
  (void)data;
  if (b){
    b->icon = (props_mode & TD_MARKER_TRACK) ? BUTTON_ICON_CHECK : BUTTON_ICON_NOCHECK;
    return;
  }
  props_mode^= TD_MARKER_TRACK;
}

#ifdef __VNA_MEASURE_MODULE__
extern const menuitem_t *menu_measure_list[];
static UI_FUNCTION_ADV_CALLBACK(menu_measure_acb) {
  if (b){
    b->icon = current_props._measure == data ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    return;
  }
  plot_set_measure_mode(data);
  menu_set_submenu(menu_measure_list[current_props._measure]);
}

static UI_FUNCTION_CALLBACK(menu_measure_cb) {
  (void)data;
  menu_push_submenu(menu_measure_list[current_props._measure]);
}
#endif

static void active_marker_check(void) {
  int i;
  // Auto select active marker if disabled
  if (active_marker == MARKER_INVALID)
    for (i = 0; i < MARKERS_MAX; i++)
      if (markers[i].enabled) active_marker = i;
  // Auto select previous marker if disabled
  if (previous_marker == active_marker) previous_marker = MARKER_INVALID;
  if (previous_marker == MARKER_INVALID){
    for (i = 0; i < MARKERS_MAX; i++)
      if (markers[i].enabled && i != active_marker) previous_marker = i;
  }
}

static UI_FUNCTION_ADV_CALLBACK(menu_marker_sel_acb) {
  //if (data >= MARKERS_MAX) return;
  int mk = data;
  if (b){
         if (mk == active_marker) b->icon = BUTTON_ICON_CHECK_AUTO;
    else if (markers[mk].enabled) b->icon = BUTTON_ICON_CHECK;
    b->p1.u = mk + 1;
    return;
  }
  // Marker select click
  if (markers[mk].enabled) {            // Marker enabled
    if (mk == active_marker) {          // If active marker:
      markers[mk].enabled = FALSE;      //  disable it
      mk = previous_marker;             //  set select from previous marker
      active_marker = MARKER_INVALID;   //  invalidate active
      request_to_redraw(REDRAW_AREA);
    }
  } else {
    markers[mk].enabled = TRUE;         // Enable marker
  }
  previous_marker = active_marker;      // set previous marker as current active
  active_marker = mk;                   // set new active marker
  active_marker_check();
  request_to_redraw(REDRAW_MARKER);
}

static UI_FUNCTION_CALLBACK(menu_marker_disable_all_cb) {
  (void)data;
  for (int i = 0; i < MARKERS_MAX; i++)
    markers[i].enabled = FALSE;     // all off
  previous_marker = MARKER_INVALID;
  active_marker = MARKER_INVALID;
  request_to_redraw(REDRAW_AREA);
}

static UI_FUNCTION_ADV_CALLBACK(menu_marker_delta_acb) {
  (void)data;
  if (b){
    b->icon = props_mode & TD_MARKER_DELTA ? BUTTON_ICON_CHECK : BUTTON_ICON_NOCHECK;
    return;
  }
  props_mode^= TD_MARKER_DELTA;
  request_to_redraw(REDRAW_MARKER);
}

#ifdef __USE_SERIAL_CONSOLE__
static UI_FUNCTION_ADV_CALLBACK(menu_serial_speed_acb) {
  static const uint32_t usart_speed[] = {19200, 38400, 57600, 115200, 230400, 460800, 921600, 1843200, 2000000, 3000000};
  uint32_t speed = usart_speed[data];
  if (b){
    b->icon = config._serial_speed == speed ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    b->p1.u = speed;
    return;
  }
  shell_update_speed(speed);
}

extern const menuitem_t menu_serial_speed[];
static UI_FUNCTION_ADV_CALLBACK(menu_serial_speed_sel_acb) {
  (void)data;
  if (b){
    b->p1.u = config._serial_speed;
    return;
  }
  menu_push_submenu(menu_serial_speed);
}
#endif

#ifdef USE_VARIABLE_OFFSET_MENU
static UI_FUNCTION_ADV_CALLBACK(menu_offset_acb) {
  int32_t offset = (data+1) * FREQUENCY_OFFSET_STEP;
  if (b){
    b->icon = IF_OFFSET == offset ? BUTTON_ICON_GROUP_CHECKED : BUTTON_ICON_GROUP;
    b->p1.u = offset;
    return;
  }
  si5351_set_frequency_offset(offset);
}

const menuitem_t menu_offset[];
static UI_FUNCTION_ADV_CALLBACK(menu_offset_sel_acb) {
  (void)data;
  if (b){
    b->p1.i = IF_OFFSET;
    return;
  }
  menu_push_submenu(menu_offset);
}
#endif

#ifdef __LCD_BRIGHTNESS__
// Brightness control range 0 - 100
void lcd_setBrightness(uint16_t b) {
  dac_setvalue_ch2(700 + b*(4090-700)/100);
}

static UI_FUNCTION_ADV_CALLBACK(menu_brightness_acb) {
  (void)data;
  if (b){
    b->p1.u = config._brightness;
    return;
  }
  int value = config._brightness;
#ifdef H4_GRID_MENU
  breeze_legacy_colors(LCD_MENU_TEXT_COLOR,LCD_MENU_COLOR);
#else
  lcd_set_colors(LCD_MENU_TEXT_COLOR,LCD_MENU_COLOR);
#endif
  lcd_fill(LCD_WIDTH/2-FONT_STR_WIDTH(12), LCD_HEIGHT/2-20, FONT_STR_WIDTH(23), 40);
  lcd_printf(LCD_WIDTH/2-FONT_STR_WIDTH(8), LCD_HEIGHT/2-13, "BRIGHTNESS %3d%% ", value);
  lcd_printf(LCD_WIDTH/2-FONT_STR_WIDTH(11), LCD_HEIGHT/2+2, S_LARROW " USE LEVELER BUTTON " S_RARROW);
  while (TRUE) {
#ifdef H4_DEBUG_SCREENSHOT
    (void)touch_check();
#endif
    uint16_t status = btn_check();
    if (status & (EVT_UP|EVT_DOWN)) {
      do {
        if (status & EVT_UP  ) value+=5;
        if (status & EVT_DOWN) value-=5;
        if (value <   0) value =   0;
        if (value > 100) value = 100;
        lcd_printf(LCD_WIDTH/2-FONT_STR_WIDTH(8), LCD_HEIGHT/2-13, "BRIGHTNESS %3d%% ", value);
        lcd_setBrightness(value);
        chThdSleepMilliseconds(200);
      } while ((status = btn_wait_release()) != 0);
    }
    if (status == EVT_BUTTON_SINGLE_CLICK)
      break;
  }
  config._brightness = (uint8_t)value;
  request_to_redraw(REDRAW_BACKUP | REDRAW_AREA);
  ui_mode_normal();
}
#endif

//=====================================================================================================
//                                 SD card save / load functions
//=====================================================================================================
#ifdef __USE_SD_CARD__
// Save file callback
typedef FRESULT (*file_save_cb_t)(FIL *f, uint8_t format);
#define FILE_SAVE_CALLBACK(save_function_name) FRESULT save_function_name(FIL *f, uint8_t format)
// Load file callback
typedef const char* (*file_load_cb_t)(FIL *f, FILINFO *fno, uint8_t format);
#define FILE_LOAD_CALLBACK(load_function_name) const char* load_function_name(FIL *f, FILINFO *fno, uint8_t format)

//=====================================================================================================
// S1P and S2P file headers, and data structures
// Save touchstone file for VNA (use rev 1.1 format)
// https://en.wikipedia.org/wiki/Touchstone_file
//=====================================================================================================
static const char snp_header[] =
  "!File created by NanoVNA\r\n"\
  "# Hz S RI R 50\r\n";

static const char s1_file_param[] =
  "%u % f % f\r\n";

static const char s2_file_param[] =
  "%u % f % f % f % f 0 0 0 0\r\n";

#ifdef H4_GRID_MENU
static unsigned graph_s2p_header(char *buf);
static void file_view_begin(void);
static bool file_view_line(char *line);
static bool file_view_finish(void);
static void file_view_open(void);
#endif
static FILE_SAVE_CALLBACK(save_snp) {
  const char *s_file_format = format == FMT_S1P_FILE ? s1_file_param : s2_file_param;
  char *buf_8 = (char *)spi_buffer;
  UINT size;
  const char *header = snp_header;
  UINT length = sizeof(snp_header)-1;
#ifdef H4_GRID_MENU
  if (format == FMT_S2P_FILE && (ui_mode == UI_TUNE || ui_mode == UI_RESPONSE)) {
    length = graph_s2p_header(buf_8);
    if(!length)return FR_INVALID_PARAMETER;
    header = buf_8;
  }
#endif
  FRESULT res = f_write(f, header, length, &size);
  if (res == FR_OK && size != length) return FR_DISK_ERR;
  for (int i = 0; i < sweep_points && res == FR_OK; i++) {
    size = plot_printf(buf_8, 128, s_file_format, getFrequency(i), measured[0][i][0], measured[0][i][1], measured[1][i][0], measured[1][i][1]);
    UINT written;
    res = f_write(f, buf_8, size, &written);
    if (res == FR_OK && written != size) return FR_DISK_ERR;
  }
  return res;
}

// Support only NanoVNA format: Hz S RI R 50
static FILE_LOAD_CALLBACK(load_snp) {
  (void)fno;
  UINT size;
  const int buffer_size = 256;
  const int line_size = 128;
  char *buf_8 = (char *)spi_buffer; // must be greater then buffer_size + line_size
  char *line  = buf_8 + buffer_size;
  uint16_t j = 0, i, count = 0;
  freq_t start = 0, stop = 0, freq;
  FRESULT res;
#ifdef H4_GRID_MENU
  bool viewer=!profi_active && format==FMT_S2P_FILE;
  if(viewer)file_view_begin();
#endif
  while ((res=f_read(f, buf_8, buffer_size, &size)) == FR_OK && size > 0) {
    for (i = 0; i < size; i++) {
      uint8_t c = buf_8[i];
      if (c == '\r'
#ifdef H4_GRID_MENU
          || (viewer && c=='\n')
#endif
         ) { // New line (Enter)
        line[j] = 0; j = 0;
#ifdef H4_GRID_MENU
        if(viewer){if(!file_view_line(line))return "Format err";continue;}
#endif
        char *args[16];
        int nargs = parse_line(line, args, 16);                            // Parse line to 16 args
        if (nargs < 3 || args[0][0] == '#' || args[0][0] == '!') continue; // No data or comment or settings
        freq = my_atoui(args[0]);                                          // Get frequency
        if (count >= SWEEP_POINTS_MAX || freq > FREQUENCY_MAX) return "Format err";
        if (count == 0) start = freq;                                      // For index 0 set as start
        stop  = freq;                                                      // last set as stop
        measured[0][count][0] = my_atof(args[1]);
        measured[0][count][1] = my_atof(args[2]);                          // get S11 data
        if (format == FMT_S2P_FILE && nargs >= 5) {
          measured[1][count][0] = my_atof(args[3]);
          measured[1][count][1] = my_atof(args[4]);                        // get S11 data
        } else {
          measured[1][count][0] = 0.0f;
          measured[1][count][1] = 0.0f;                                    // get S11 data
        }
        count++;
      }
      else if (c < 0x20
#ifdef H4_GRID_MENU
               && !(viewer && c=='\t')
#endif
              ) continue;
      else if (j < line_size-1) line[j++] = (char)c;
#ifdef H4_GRID_MENU
      else if(viewer)return "Format err";
#endif
    }
  }
#ifdef H4_GRID_MENU
  if(viewer){
    if(res!=FR_OK)return "Read error";
    line[j]=0;
    return (!j || file_view_line(line)) && file_view_finish()?NULL:"Format err";
  }
#endif
  if (count != 0) { // Points count not zero, so apply data to traces
    pause_sweep();
    current_props._electrical_delay[0] = 0.0f; // Reset delays
    current_props._electrical_delay[1] = 0.0f; // Reset delays
    current_props._sweep_points = count;
    set_sweep_frequency(ST_START, start);
    set_sweep_frequency(ST_STOP, stop);
    request_to_redraw(REDRAW_PLOT);
  }
  return NULL;
}

//=====================================================================================================
// Bitmap file header for LCD_WIDTH x LCD_HEIGHT image 16bpp (v4 format allow set RGB mask)
//=====================================================================================================
#define BMP_UINT32(val)  ((val)>>0)&0xFF, ((val)>>8)&0xFF, ((val)>>16)&0xFF, ((val)>>24)&0xFF
#define BMP_UINT16(val)  ((val)>>0)&0xFF, ((val)>>8)&0xFF
#define BMP_H1_SIZE      (14)                        // BMP header 14 bytes
#define BMP_V4_SIZE      (108)                       // v4  header 108 bytes
#define BMP_HEAD_SIZE    (BMP_H1_SIZE + BMP_V4_SIZE) // Size of all headers
#define BMP_SIZE         (2*LCD_WIDTH*LCD_HEIGHT)    // Bitmap size = 2*w*h
#define BMP_FILE_SIZE    (BMP_SIZE + BMP_HEAD_SIZE)  // File size = headers + bitmap
static const uint8_t bmp_header_v4[BMP_H1_SIZE + BMP_V4_SIZE] = {
// BITMAPFILEHEADER (14 byte size)
  0x42, 0x4D,                // BM signature
  BMP_UINT32(BMP_FILE_SIZE), // File size (h + v4 + bitmap)
  BMP_UINT16(0),             // reserved
  BMP_UINT16(0),             // reserved
  BMP_UINT32(BMP_HEAD_SIZE), // Size of all headers (h + v4)
// BITMAPINFOv4 (108 byte size)
  BMP_UINT32(BMP_V4_SIZE),   // Data offset after this point (v4 size)
  BMP_UINT32(LCD_WIDTH),     // Width
  BMP_UINT32(LCD_HEIGHT),    // Height
  BMP_UINT16(1),             // Planes
  BMP_UINT16(16),            // 16bpp
  BMP_UINT32(3),             // Compression (BI_BITFIELDS)
  BMP_UINT32(BMP_SIZE),      // Bitmap size (w*h*2)
  BMP_UINT32(0x0EC4),        // x Resolution (96 DPI = 96 * 39.3701 inches per meter = 0x0EC4)
  BMP_UINT32(0x0EC4),        // y Resolution (96 DPI = 96 * 39.3701 inches per meter = 0x0EC4)
  BMP_UINT32(0),             // Palette size
  BMP_UINT32(0),             // Palette used
// Extend v4 header data (color mask for RGB565)
  BMP_UINT32(0b1111100000000000),// R mask = 0b11111000 00000000
  BMP_UINT32(0b0000011111100000),// G mask = 0b00000111 11100000
  BMP_UINT32(0b0000000000011111),// B mask = 0b00000000 00011111
  BMP_UINT32(0b0000000000000000),// A mask = 0b00000000 00000000
  'B','G','R','s',           // CSType = 'sRGB'
  BMP_UINT32(0),             // ciexyzRed.ciexyzX    Endpoints
  BMP_UINT32(0),             // ciexyzRed.ciexyzY
  BMP_UINT32(0),             // ciexyzRed.ciexyzZ
  BMP_UINT32(0),             // ciexyzGreen.ciexyzX
  BMP_UINT32(0),             // ciexyzGreen.ciexyzY
  BMP_UINT32(0),             // ciexyzGreen.ciexyzZ
  BMP_UINT32(0),             // ciexyzBlue.ciexyzX
  BMP_UINT32(0),             // ciexyzBlue.ciexyzY
  BMP_UINT32(0),             // ciexyzBlue.ciexyzZ
  BMP_UINT32(0),             // GammaRed
  BMP_UINT32(0),             // GammaGreen
  BMP_UINT32(0),             // GammaBlue
};

// Save bitmap file (use v4 format allow set RGB mask)
static FILE_SAVE_CALLBACK(save_bmp) {
  (void)format;
  UINT size;
  uint16_t *buf_16 = (uint16_t *)spi_buffer;
  FRESULT res = f_write(f, bmp_header_v4, sizeof(bmp_header_v4), &size); // Write header struct
  if (res==FR_OK && size!=sizeof(bmp_header_v4)) return FR_DISK_ERR;
  lcd_set_background(LCD_SWEEP_LINE_COLOR);
  for (int y = LCD_HEIGHT-1; y >= 0 && res == FR_OK; y--) {
    lcd_read_memory(0, y, LCD_WIDTH, 1, buf_16);
    swap_bytes(buf_16, LCD_WIDTH);
    res = f_write(f, buf_16, LCD_WIDTH*sizeof(uint16_t), &size);
    if (res==FR_OK && size!=LCD_WIDTH*sizeof(uint16_t)) return FR_DISK_ERR;
    lcd_fill(LCD_WIDTH-1, y, 1, 1);
  }
  return res;
}

#ifdef H4_DEBUG_SCREENSHOT
// Save the LCD exactly as displayed. Unlike ui_save_file(), this must not
// leave the active UI mode, draw a progress line, or change sweep state.
// FatFs objects share the end of spi_buffer; LCD readback uses its beginning.
_Static_assert(LCD_WIDTH * 3 + sizeof(FATFS) + sizeof(FIL) <= sizeof(spi_buffer),
               "Screenshot row overlaps FatFs work area");

static FRESULT h4_write_screen_bmp(void) {
  UINT written;
  FRESULT res = f_write(fs_file, bmp_header_v4, sizeof(bmp_header_v4), &written);
  if (res == FR_OK && written != sizeof(bmp_header_v4)) res = FR_DISK_ERR;
  for (int y = LCD_HEIGHT - 1; y >= 0 && res == FR_OK; --y) {
    lcd_read_memory(0, y, LCD_WIDTH, 1, (uint16_t *)spi_buffer);
    swap_bytes((uint16_t *)spi_buffer, LCD_WIDTH);
    res = f_write(fs_file, spi_buffer, LCD_WIDTH * sizeof(uint16_t), &written);
    if (res == FR_OK && written != LCD_WIDTH * sizeof(uint16_t)) res = FR_DISK_ERR;
  }
  return res;
}

static void h4_save_numbered(bool s2p) {
  // 8.3-compatible names, case-insensitive FAT collision protection.
  // Find the first unused name even after a power cycle or card replacement.
  char name[14];  // /img99999.bmp + NUL
  unsigned number;
  lcd_bulk_finish();
  FRESULT res = f_mount(fs_volume, "", 1);
  if (res == FR_OK) {
    for (number = 1; number <= 99999u; ++number) {
      plot_printf(name, sizeof(name), s2p?"/vna%02u.s2p":"/img%02u.bmp", number);
      res = f_open(fs_file, name, FA_CREATE_NEW | FA_WRITE);
      if (res != FR_EXIST) break;
    }
    if (res == FR_OK) {
      res = s2p ? save_snp(fs_file,FMT_S2P_FILE) : h4_write_screen_bmp();
      FRESULT closed = f_close(fs_file);
      if (res == FR_OK) res = closed;
      if (res != FR_OK) (void)f_unlink(name);  // discard incomplete file only
    }
  }
  f_mount(NULL,"",0);
  if (res!=FR_OK) {h4_write_warning();return;}
  // Brief success feedback AFTER the capture. Restore the exact old pixels.
  // There is no open file now, and the same SPI buffer is available again.
  pixel_t old_bg = background_color;
  int x = LCD_WIDTH/2-5, y = 3;
  lcd_read_memory(x, y, 10, 10, (uint16_t *)spi_buffer);
  background_color = breeze_capture_feedback(res == FR_OK);
  lcd_fill(x, y, 10, 10);
  chThdSleepMilliseconds(180);
  lcd_bulk(x, y, 10, 10);
  background_color = old_bg;
}
#endif

static FILE_LOAD_CALLBACK(load_bmp) {
  (void)format;
  UINT size;
  uint16_t *buf_16 = (uint16_t *)spi_buffer; // prepare buffer
  FRESULT res = f_read(f, (void *)buf_16, sizeof(bmp_header_v4), &size); // read header
  if (res != FR_OK || buf_16[9] != LCD_WIDTH || buf_16[11] != LCD_HEIGHT || buf_16[14] != 16) return "Format err";
  for (int y = LCD_HEIGHT-1; y >=0 && res == FR_OK; y--) {
    res = f_read(f, (void *)buf_16, LCD_WIDTH * sizeof(uint16_t), &size);
    swap_bytes(buf_16, LCD_WIDTH);
    lcd_bulk(0, y, LCD_WIDTH, 1);
  }
  lcd_printf(0, LCD_HEIGHT - 3*FONT_STR_HEIGHT, fno->fname);
  return NULL;
}

//=====================================================================================================
// TIFF header for LCD_WIDTH x LCD_HEIGHT image 24bpp and RLE compression (packbits)
//=====================================================================================================
#ifdef __SD_CARD_DUMP_TIFF__
#define IFD_ENTRY(type, val_t, count, value) \
           BMP_UINT16(type), \
           BMP_UINT16(val_t), \
           BMP_UINT32(count), \
           BMP_UINT32(value)

#define IFD_BYTE     1  // 8-bit unsigned integer.
#define IFD_ASCII    2  // 8-bit byte that contains a 7-bit ASCII code; the last byte must be NUL (binary zero).
#define IFD_SHORT    3  // 16-bit (2-byte) unsigned integer.
#define IFD_LONG     4  // 32-bit (4-byte) unsigned integer.
#define IFD_RATIONAL 5  // Two LONGs: the first represents the numerator of a fraction; the second, the denominator.

// TIFF Compression
#define TIFF_UNCOMPRESSED  1
#define TIFF_CCITT_1D      2
#define TIFF_CCITT_Group3  3
#define TIFF_CCITT_Group4  4
#define TIFF_LZW           5
#define TIFF_JPEG          6
#define TIFF_UNCOMPR       0x8003
#define TIFF_PACKBITS      0x8005

#define TIFF_PHOTOMETRIC_MINISWHITE  0
#define TIFF_PHOTOMETRIC_MINISBLACK  1
#define TIFF_PHOTOMETRIC_RGB         2
#define TIFF_PHOTOMETRIC_PALETTE     3
#define TIFF_PHOTOMETRIC_MASK        4
#define TIFF_PHOTOMETRIC_SEPARATED   5
#define TIFF_PHOTOMETRIC_YCBCR       6
#define TIFF_PHOTOMETRIC_CIELAB      8
#define TIFF_PHOTOMETRIC_ICCLAB      9
#define TIFF_PHOTOMETRIC_ITULAB     10
#define TIFF_PHOTOMETRIC_LOGL    32844
#define TIFF_PHOTOMETRIC_LOGLUV  32845

#define TIFF_RESUNIT_NONE           1
#define TIFF_RESUNIT_INCH           2
#define TIFF_RESUNIT_CENTIMETER     3

// TIFF file header data
#define IFD_ENTRIES_COUNT    7
#define IFD_DATA_OFFSET      (10 + 12 * IFD_ENTRIES_COUNT + 4)

#define IFD_BPS_OFFSET       IFD_DATA_OFFSET
//#define IFD_XR_OFFSET        IFD_DATA_OFFSET + 6
//#define IFD_YR_OFFSET        IFD_DATA_OFFSET + 6 + 8
#define IFD_STRIP_OFFSET     IFD_DATA_OFFSET + 6 // + 8 + 8

static const uint8_t tif_header[] = {
  0x49, 0x49,                                             // Byte order 'II' (0x4949) - little indian or 'MM' (0x4D4D) - big indian
  BMP_UINT16(0x002A),                                     // TIFF version number (always 2Ah)
  BMP_UINT32(0x0008),                                     // IFD offset
  BMP_UINT16(IFD_ENTRIES_COUNT),                          // IFD entries NUM
  IFD_ENTRY(0x0100, IFD_SHORT,   1, LCD_WIDTH),           // Image Width
  IFD_ENTRY(0x0101, IFD_SHORT,   1, LCD_HEIGHT),          // Image Height
  IFD_ENTRY(0x0102, IFD_SHORT,   3, IFD_BPS_OFFSET),      // BitsPerSample  = 0x0008 0x0008 0x0008
  IFD_ENTRY(0x0103, IFD_SHORT,   1, TIFF_PACKBITS),       // Compression
  IFD_ENTRY(0x0106, IFD_SHORT,   1, TIFF_PHOTOMETRIC_RGB),// PhotometricInterpretation = RGB
  IFD_ENTRY(0x0111, IFD_LONG,    1, IFD_STRIP_OFFSET),    // StripOffsets    = Offset to image data
  IFD_ENTRY(0x0115, IFD_SHORT,   1, 0x03),                // SamplesPerPixel = 3
//IFD_ENTRY(0x0116, IFD_SHORT,   1, LCD_HEIGHT),          // RowsPerStrip    = LCD_HEIGHT
//IFD_ENTRY(0x0117, IFD_LONG,    1, 0x00000000),          // StripByteCounts = Image Width * Image Height * SamplesPerPixel (if set to 0, possible open any size image)
//IFD_ENTRY(0x011A, IFD_RATIONAL,1, IFD_XR_OFFSET),       // XResolution
//IFD_ENTRY(0x011B, IFD_RATIONAL,1, IFD_YR_OFFSET),       // YResolution
//IFD_ENTRY(0x0128, IFD_SHORT,   1, TIFF_RESUNIT_INCH),   // ResolutionUnit = Inch
  0x00, 0x00, 0x00, 0x00,
                                                          // IDF data
  BMP_UINT16(8),                                          //   BitsPerSample
  BMP_UINT16(8),
  BMP_UINT16(8),
//BMP_UINT32(72), BMP_UINT32(1),                          //   XResolution 72 / 1
//BMP_UINT32(72), BMP_UINT32(1),                          //   YResolution 72 / 1
                                                          //   After Image data
};

static FILE_SAVE_CALLBACK(save_tiff) {
  (void)format;
  UINT size;
  uint16_t *buf_16 = (uint16_t *)spi_buffer;
  char *buf_8;
  FRESULT res = f_write(f, tif_header, sizeof(tif_header), &size); // Write header struct
  if (res==FR_OK && size!=sizeof(tif_header)) return FR_DISK_ERR;
  lcd_set_background(LCD_SWEEP_LINE_COLOR);
  for (int y = 0; y < LCD_HEIGHT && res == FR_OK; y++) {
    // Use 128 bytes offset for RGB888 data
    // Use 0 offset for compressed RLE (maximum need WIDTH * 4 + 128 bytes in spi_buffer)
    buf_8 = (char *)buf_16 + 128;
    // Read LCD line in RGB565 format (swapped bytes)
    lcd_read_memory(0, y, LCD_WIDTH, 1, buf_16);
    // Convert to RGB888
    for (int x = LCD_WIDTH - 1; x >= 0; x--) {
      uint16_t color = (buf_16[x] << 8) | (buf_16[x] >> 8);
      buf_8[3*x + 0] = (color>>8) & 0xF8;// if (buf_8[3*x + 0] < 0) buf_8[3*x + 0]+= 7;
      buf_8[3*x + 1] = (color>>3) & 0xFC;// if (buf_8[3*x + 1] < 0) buf_8[3*x + 1]+= 3;
      buf_8[3*x + 2] = (color<<3) & 0xF8;// if (buf_8[3*x + 2] < 0) buf_8[3*x + 2]+= 7;
  }
    size = packbits(buf_8, (char *)buf_16, LCD_WIDTH * 3);
    UINT written;
    res = f_write(f, buf_16, size, &written);
    if (res==FR_OK && written!=size) return FR_DISK_ERR;
    lcd_fill(LCD_WIDTH-1, y, 1, 1);
}
  return res;
}

static FILE_LOAD_CALLBACK(load_tiff) {
  (void)format;
  UINT size;
  uint8_t *buf_8 = (uint8_t *)spi_buffer; // prepare buffer
  uint16_t *buf_16 = (uint16_t *)spi_buffer;
  FRESULT res = f_read(f, (void *)buf_16, sizeof(tif_header), &size); // read header
  // Quick check for valid (not parse TIFF, use hardcoded values, for less code size)
  // Check header id, width, height, compression (pass only self saved images)
  if (res != FR_OK ||
        buf_16[0] != 0x4949 ||       // Check header ID
        buf_16[9] != LCD_WIDTH ||    // Check Width
        buf_16[15] != LCD_HEIGHT ||  // Check Height
        buf_16[27] != TIFF_PACKBITS) return "Format err";
  for (int y = 0; y < LCD_HEIGHT && res == FR_OK; y++) {
    // Unpack RLE compression sequence
    for (int x = 0; x < LCD_WIDTH * 3;) {
      int8_t data[2]; res = f_read(f, data, 2, &size);  // Read count and value
      int count = data[0];                                    // count
      buf_8[x++] = data[1];                                   // copy first value
      if (count > 0) {                                        // if count > 0 need read additional values
        res = f_read(f, &buf_8[x], count, &size);
        x+= count;
      } else while (count++ < 0) buf_8[x++] = data[1];        // if count < 0 need repeat value -count times
    }
    // Convert from RGB888 to RGB565 and copy to screen
    for (int x = 0; x < LCD_WIDTH; x++)
      buf_16[x] = RGB565(buf_8[3 * x + 0], buf_8[3 * x + 1], buf_8[3 * x + 2]);
    lcd_bulk(0, y, LCD_WIDTH, 1);
  }
  lcd_printf(0, LCD_HEIGHT - 3 * FONT_STR_HEIGHT,  fno->fname);
  return NULL;
}
#endif

//=====================================================================================================
// Calibration save / load
//=====================================================================================================
static FILE_SAVE_CALLBACK(save_cal) {
  (void)format;
  UINT size;
  const char *src = (char*)&current_props;
  const uint32_t total = sizeof(current_props);
#ifdef H4_GRID_MENU
  // Original .cal layout and rotate/add checksum; no internal Flash tag.
  current_props.magic=PROPERTIES_MAGIC;
  current_props.checksum=caldata_checksum_update(0,&current_props,offsetof(properties_t,checksum));
#endif
  FRESULT res=f_write(f, src, total, &size);
  return res==FR_OK && size!=total?FR_DISK_ERR:res;
}

static FILE_LOAD_CALLBACK(load_cal) {
  (void)format;
#ifdef H4_GRID_MENU
  uint16_t mode_points=sweep_points;
#endif
  UINT size;
  uint32_t magic;
  char *src = (char*)&current_props + sizeof(magic);
  uint32_t total = sizeof(current_props) - sizeof(magic);
  // Compare file size and try read magic header, if all OK load it
  if (fno->fsize != sizeof(current_props) || f_read(f, &magic, sizeof(magic), &size) != FR_OK ||
      magic != PROPERTIES_MAGIC || f_read(f, src, total, &size) != FR_OK)
	  return "Format err";
#ifdef H4_GRID_MENU
  // A legacy full-record SD recall must not override Breeze's global power
  // or its independent profile point count. Keep the existing file format.
  if (!profi_active) {
    sweep_points=mode_points;
    breeze_apply_global_sweep();
    breeze_cal_sync(true);
  }
#endif
  load_properties(NO_SAVE_SLOT);
#ifdef H4_GRID_MENU
  if (!profi_active) strcpy(cal_source_name,fno->fname);
#endif
  return NULL;
}

//=====================================================================================================
// Dump firmware to SD card as bin file image
//=====================================================================================================
#ifdef __SD_CARD_DUMP_FIRMWARE__
static FILE_SAVE_CALLBACK(save_bin) {
  (void)format;
  UINT size;
//  START_PROFILE
  const char *src = (const char*)FLASH_START_ADDRESS;
  const uint32_t total = FLASH_TOTAL_SIZE;
  FRESULT res=f_write(f, src, total, &size);
  return res==FR_OK && size!=total?FR_DISK_ERR:res;
//  STOP_PROFILE
}
#endif

//=====================================================================================================
//                                 SD card save / load file options
//=====================================================================================================
#ifdef __SD_FILE_BROWSER__
 #define FILE_OPTIONS(e, s, l, o) {e, s, l, o}
#else
 #define FILE_OPTIONS(e, s, l, o) {e, s, o}
#endif

#define FILE_OPT_REDRAW   (1<<0)       // need full screen update before save
#define FILE_OPT_CONTINUE (1<<1)       // in browser mode use leveler left/right for see next/prev file

// Save / Load file options
const struct {
  const char *ext;            // file extension
  file_save_cb_t save;        // file save function
#ifdef __SD_FILE_BROWSER__
  file_load_cb_t load;        // file load function (use in browser)
#endif
  uint32_t opt;
} file_opt[] = {
  [FMT_S1P_FILE] = FILE_OPTIONS("s1p",  save_snp,  load_snp,                                   0),
  [FMT_S2P_FILE] = FILE_OPTIONS("s2p",  save_snp,  load_snp,                                   0),
  [FMT_BMP_FILE] = FILE_OPTIONS("bmp",  save_bmp,  load_bmp, FILE_OPT_REDRAW | FILE_OPT_CONTINUE),
#ifdef __SD_CARD_DUMP_TIFF__
  [FMT_TIF_FILE] = FILE_OPTIONS("tif", save_tiff, load_tiff, FILE_OPT_REDRAW | FILE_OPT_CONTINUE),
#endif
  [FMT_CAL_FILE] = FILE_OPTIONS("cal",  save_cal,  load_cal,                                   0),
#ifdef __SD_CARD_DUMP_FIRMWARE__
  [FMT_BIN_FILE] = FILE_OPTIONS("bin",  save_bin,      NULL,                                   0),
#endif
};

// Create file name from current time
#include "breeze_cal_path.h"
static FRESULT ui_create_file(char *fs_filename,uint8_t format) {
//  shell_printf("S file\r\n");
  FRESULT res = f_mount(fs_volume, "", 1);
//  shell_printf("Mount = %d\r\n", res);
  if (res != FR_OK)
    return res;
  char path[BREEZE_CAL_PATH_SIZE];
  if (format==FMT_CAL_FILE) {
    if ((fs_filename[0]=='C' || fs_filename[0]=='c') && fs_filename[1]>='0' &&
        fs_filename[1]<='6' && fs_filename[2]=='.' && strlen(fs_filename)==6) return FR_INVALID_NAME;
    if (!breeze_cal_path(path,fs_filename)) return FR_INVALID_NAME;
    res=f_mkdir(BREEZE_CAL_DIR);
    if(res!=FR_OK && res!=FR_EXIST)return res;
    fs_filename=path;
  }
  res = f_open(fs_file, fs_filename, FA_CREATE_ALWAYS | FA_READ | FA_WRITE);
//  shell_printf("Open %s, = %d\r\n", fs_filename, res);
  return res;
}

static void ui_save_file(char *name, uint8_t format) {
  char fs_filename[FF_LFN_BUF];
  file_save_cb_t save = file_opt[format].save;
  if (save == NULL) return;
  // For screenshot need back to normal mode and redraw screen before capture!!
  // Redraw use spi_buffer so need do it before any file ops
  if (ui_mode != UI_NORMAL && (file_opt[format].opt & FILE_OPT_REDRAW)) {
    ui_mode_normal();
    draw_all();
  }

  // Prepare filename and open for write
  if (name == NULL) {   // Auto name, use date / time
#if FF_USE_LFN >= 1
    uint32_t tr = rtc_get_tr_bcd(); // TR read first
    uint32_t dr = rtc_get_dr_bcd(); // DR read second
    plot_printf(fs_filename, FF_LFN_BUF, "VNA_%06x_%06x.%s", dr, tr, file_opt[format].ext);
#else
    plot_printf(fs_filename, FF_LFN_BUF, "%08x.%s", rtc_get_FAT(), file_opt[format].ext);
#endif
  }
  else
    plot_printf(fs_filename, FF_LFN_BUF, "%s.%s", name, file_opt[format].ext);
  // Create file
//  systime_t time = chVTGetSystemTimeX();
  FRESULT res = ui_create_file(fs_filename,format);
  if (res == FR_OK) {
//    systime_t t = chVTGetSystemTimeX();
    res = save(fs_file, format);
//    lcd_printfV(1, 1, "%d\n", chVTGetSystemTimeX() - t);
    FRESULT closed=f_close(fs_file);
    if(res==FR_OK)res=closed;
//    time = chVTGetSystemTimeX() - time;
//    shell_printf("Total time: %dms (write %d byte/sec)\r\n", time/10, total_size*10000/time);
  }
#ifdef H4_GRID_MENU
  // A successful SD save gives an unslotted calibration its file name.
  // A numbered slot retains its identity when saved under another name.
  if (res==FR_OK && format==FMT_CAL_FILE && !profi_active && lastsaveid==NO_SAVE_SLOT)
    strcpy(cal_source_name,fs_filename);
#endif
  if (keyboard_temp == 1) toggle_sweep();
  ui_message_box("SD CARD SAVE", res == FR_OK ? fs_filename : "  Fail write  ", 2000);
  request_to_redraw(REDRAW_AREA|REDRAW_FREQUENCY);
#ifdef H4_GRID_MENU
  if (!profi_active && format==FMT_CAL_FILE &&
      (ui_mode==UI_MENU || (ui_mode==UI_KEYPAD && keypad_from_menu))) {
    // menu_invoke or keypad_finish redraws the current level after the dialog.
    if (res==FR_OK) menu_move_back(false);
    return;
  }
#endif
  ui_mode_normal();
}

static uint16_t fixScreenshotFormat(uint16_t data) {
#ifdef __SD_CARD_DUMP_TIFF__
  if (data == FMT_BMP_FILE && VNA_MODE(VNA_MODE_TIFF)) return FMT_TIF_FILE;
#endif
  return data;
}

#ifdef __SD_FILE_BROWSER__
#include "vna_modules/vna_browser.c"

static UI_FUNCTION_CALLBACK(menu_sdcard_browse_cb) {
  data = fixScreenshotFormat(data);
  ui_mode_browser(data);
}
#endif

static UI_FUNCTION_CALLBACK(menu_sdcard_cb) {
#ifdef H4_GRID_MENU
  if (data==FMT_CAL_FILE && (disk_status(0)&STA_NOINIT)) return;
#endif
  keyboard_temp = (sweep_mode & SWEEP_ENABLE) ? 1 : 0;
  if (keyboard_temp) toggle_sweep();
  data = fixScreenshotFormat(data);
  if (VNA_MODE(VNA_MODE_AUTO_NAME))
    ui_save_file(NULL, data);
  else
    ui_mode_keypad(data + KM_S1P_NAME); // If no auto name, call text keyboard input
}
#endif // __USE_SD_CARD__

static UI_FUNCTION_ADV_CALLBACK(menu_band_sel_acb) {
  (void)data;
  static const char* gen_names[] = {
    "Si5351",
    "MS5351",
    "ZEETK"
  };
  if (b){
    b->p1.text = gen_names[config._band_mode];
    return;
  }
  if (++config._band_mode >= ARRAY_COUNT(gen_names)) config._band_mode = 0;
  si5351_set_band_mode(config._band_mode);
}

#if STORED_TRACES > 0
static UI_FUNCTION_ADV_CALLBACK(menu_stored_trace_acb) {
  if (b){
    b->p1.text = getStoredTraces() & (1<<data) ? "CLEAR" : "STORE";
    return;
  }
  toogleStoredTrace(data);
}
#endif

//=====================================================================================================
//                                 UI menus
//=====================================================================================================
static UI_FUNCTION_CALLBACK(menu_back_cb) {
  (void)data;
#ifdef H4_GRID_MENU
  if (!band_back_apply()) return;
#endif
  menu_move_back(false);
}

// Back button submenu list
static const menuitem_t menu_back[] = {
  { MT_CALLBACK,   0, S_LARROW " BACK", menu_back_cb },
  { MT_NEXT,       0, NULL,             NULL } // sentinel
};

#ifdef __USE_SD_CARD__
#ifdef __SD_FILE_BROWSER__
static const menuitem_t menu_sdcard_browse[] = {
  { MT_CALLBACK, FMT_BMP_FILE, "LOAD\nSCREENSHOT", menu_sdcard_browse_cb },
  { MT_CALLBACK, FMT_S1P_FILE, "LOAD S1P", menu_sdcard_browse_cb },
  { MT_CALLBACK, FMT_S2P_FILE, "LOAD S2P", menu_sdcard_browse_cb },
  { MT_CALLBACK, FMT_CAL_FILE, "LOAD CAL", menu_sdcard_browse_cb },
  { MT_NEXT,     0, NULL, menu_back } // next-> menu_back
};
#endif

static const menuitem_t menu_sdcard[] = {
#ifdef __SD_FILE_BROWSER__
  { MT_SUBMENU,              0, "LOAD",       menu_sdcard_browse },
#endif
  { MT_CALLBACK, FMT_S1P_FILE, "SAVE S1P",   menu_sdcard_cb },
  { MT_CALLBACK, FMT_S2P_FILE, "SAVE S2P",   menu_sdcard_cb },
  { MT_CALLBACK, FMT_BMP_FILE, "SCREENSHOT", menu_sdcard_cb },
  { MT_CALLBACK, FMT_CAL_FILE, "SAVE\nCALIBRATION", menu_sdcard_cb },
  { MT_ADV_CALLBACK, VNA_MODE_AUTO_NAME, "AUTO NAME", menu_vna_mode_acb},
#ifdef __SD_CARD_DUMP_TIFF__
  { MT_ADV_CALLBACK, VNA_MODE_TIFF, "IMAGE FORMAT\n " R_LINK_COLOR "%s", menu_vna_mode_acb },
#endif
  { MT_NEXT,     0, NULL, menu_back } // next-> menu_back
};
#endif

static const menuitem_t menu_calop[] = {
  { MT_ADV_CALLBACK, CAL_OPEN,  "OPEN",  menu_calop_acb },
  { MT_ADV_CALLBACK, CAL_SHORT, "SHORT", menu_calop_acb },
  { MT_ADV_CALLBACK, CAL_LOAD,  "LOAD",  menu_calop_acb },
  { MT_ADV_CALLBACK, CAL_ISOLN, "ISOLN", menu_calop_acb },
  { MT_ADV_CALLBACK, CAL_THRU,  "THRU",  menu_calop_acb },
//{ MT_ADV_CALLBACK, KM_EDELAY, "E-DELAY", menu_keyboard_acb },
  { MT_CALLBACK, 0,             "DONE",  menu_caldone_cb },
  { MT_CALLBACK, 1,             "DONE IN RAM",  menu_caldone_cb },
  { MT_NEXT,     0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_save[] = {
#if SAVEAREA_MAX > 0
  { MT_ADV_CALLBACK, 0, "C%d", menu_save_acb },
#endif
#if SAVEAREA_MAX > 1
  { MT_ADV_CALLBACK, 1, "C%d", menu_save_acb },
#endif
#if SAVEAREA_MAX > 2
  { MT_ADV_CALLBACK, 2, "C%d", menu_save_acb },
#endif
#if SAVEAREA_MAX > 3
  { MT_ADV_CALLBACK, 3, "C%d", menu_save_acb },
#endif
#if SAVEAREA_MAX > 4
  { MT_ADV_CALLBACK, 4, "C%d", menu_save_acb },
#endif
#if SAVEAREA_MAX > 5
  { MT_ADV_CALLBACK, 5, "C%d", menu_save_acb },
#endif
#if SAVEAREA_MAX > 6
  { MT_ADV_CALLBACK, 6, "C%d", menu_save_acb },
#endif
#ifdef __SD_FILE_BROWSER__
  { MT_CALLBACK, FMT_CAL_FILE, "SAVE TO\n SD CARD", menu_sdcard_cb },
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_recall[] = {
#if SAVEAREA_MAX > 0
  { MT_ADV_CALLBACK, 0, "C%d", menu_recall_acb },
#endif
#if SAVEAREA_MAX > 1
  { MT_ADV_CALLBACK, 1, "C%d", menu_recall_acb },
#endif
#if SAVEAREA_MAX > 2
  { MT_ADV_CALLBACK, 2, "C%d", menu_recall_acb },
#endif
#if SAVEAREA_MAX > 3
  { MT_ADV_CALLBACK, 3, "C%d", menu_recall_acb },
#endif
#if SAVEAREA_MAX > 4
  { MT_ADV_CALLBACK, 4, "C%d", menu_recall_acb },
#endif
#if SAVEAREA_MAX > 5
  { MT_ADV_CALLBACK, 5, "C%d", menu_recall_acb },
#endif
#if SAVEAREA_MAX > 6
  { MT_ADV_CALLBACK, 6, "C%d", menu_recall_acb },
#endif
#ifdef __SD_FILE_BROWSER__
  { MT_CALLBACK, FMT_CAL_FILE, "LOAD FROM\n SD CARD", menu_sdcard_browse_cb },
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

#ifdef H4_GRID_MENU
#include "breeze_calibration_picker.inc"
static UI_FUNCTION_CALLBACK(cal_pick_action_cb) {
  if(data<CAL_PICK_PAGE) {
    if(data<cal_pick.count && cal_pick.row[data].start) {
      const char *name=cal_pick.row[data].name;
      if(cal_pick_load(name)) {
        if (cal_pick_numbered(name)) cal_slot_bind(name[1]-'0');
        menu_move_back(false);
        breeze_cal_sync(true);
        menu_invalidate_display();
      }
      else {ui_message_box("Calibration", "Invalid / unreadable file", 1500);menu_invalidate_display();}
    }
    return;
  }
  if(data==CAL_PICK_PAGE && cal_pick.page) --cal_pick.page;
  else if(data==CAL_PICK_PAGE+1 && cal_pick.more) ++cal_pick.page;
  else return;
  cal_pick_scan();
  if(!cal_pick.count && cal_pick.page) {cal_pick.page=0;cal_pick_scan();}
  if ((selection==8 && !cal_pick.more) || (selection==7 && !cal_pick.page)) {
    selection=0;
    while(selection<cal_pick.count && !cal_pick.row[selection].start) ++selection;
    if(selection==cal_pick.count) selection=6;
  }
}
static const menuitem_t menu_load_calibration[]={
  {MT_CALLBACK,0,"",cal_pick_action_cb},
  {MT_CALLBACK,1,"",cal_pick_action_cb},
  {MT_CALLBACK,2,"",cal_pick_action_cb},
  {MT_CALLBACK,3,"",cal_pick_action_cb},
  {MT_CALLBACK,4,"",cal_pick_action_cb},
  {MT_CALLBACK,5,"",cal_pick_action_cb},
  {MT_CALLBACK,0,"Back",menu_back_cb},
  {MT_CALLBACK,CAL_PICK_PAGE,"Prev",cal_pick_action_cb},
  {MT_CALLBACK,CAL_PICK_PAGE+1,"Next",cal_pick_action_cb},
  {MT_NEXT,0,NULL,NULL}
};
static void cal_pick_open(void) {
  cal_pick.page=0;cal_pick_scan();menu_push_submenu(menu_load_calibration);
  selection=0;
  while((unsigned)selection<CAL_PICK_PAGE && !cal_pick.row[selection].start) ++selection;
}
static bool cal_pick_disabled(const menuitem_t *m) {
  if(m && m->reference==(const void *)cal_pick_action_cb) {
    unsigned i=m->data;
    return i<CAL_PICK_PAGE?(i>=cal_pick.count || !cal_pick.row[i].start):i==CAL_PICK_PAGE?!cal_pick.page:!cal_pick.more;
  }
  return false;
}
#endif

const menuitem_t menu_power[] = {
  { MT_ADV_CALLBACK, SI5351_CLK_DRIVE_STRENGTH_AUTO, "AUTO",  menu_power_acb },
  { MT_ADV_CALLBACK, SI5351_CLK_DRIVE_STRENGTH_2MA, "%u m" S_AMPER, menu_power_acb },
  { MT_ADV_CALLBACK, SI5351_CLK_DRIVE_STRENGTH_4MA, "%u m" S_AMPER, menu_power_acb },
  { MT_ADV_CALLBACK, SI5351_CLK_DRIVE_STRENGTH_6MA, "%u m" S_AMPER, menu_power_acb },
  { MT_ADV_CALLBACK, SI5351_CLK_DRIVE_STRENGTH_8MA, "%u m" S_AMPER, menu_power_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

#ifdef H4_GRID_MENU
static const menuitem_t menu_grid_sweep[] = {
  { MT_ADV_CALLBACK, 0, "Sweep Points\n%u", menu_points_sel_acb },
  { MT_ADV_CALLBACK, 0, "Bandwidth\n%u " S_Hz, menu_bandwidth_sel_acb },
  { MT_ADV_CALLBACK, 0, "Output Power", menu_power_sel_acb },
  { MT_ADV_CALLBACK, 0, "Enhanced Response", menu_cal_enh_acb },
  { MT_NEXT, 0, NULL, menu_back }
};
#endif

const menuitem_t menu_cal[] = {
  { MT_SUBMENU,      0, "CALIBRATE",     menu_calop },
#ifndef H4_GRID_MENU
  { MT_ADV_CALLBACK, 0, "POWER  AUTO",   menu_power_sel_acb },
#endif
  { MT_SUBMENU,      0, "SAVE",          menu_save },
#ifdef H4_GRID_MENU
  { MT_CALLBACK,     0, "RESET",         menu_cal_reset_cb },
  { MT_ADV_CALLBACK, 0, "Calibration",   menu_cal_range_acb },
#else
  { MT_ADV_CALLBACK, 0, "RANGE",         menu_cal_range_acb },
  { MT_CALLBACK,     0, "RESET",         menu_cal_reset_cb },
  { MT_ADV_CALLBACK, 0, "APPLY",         menu_cal_apply_acb },
  { MT_ADV_CALLBACK, 0, "ENHANCED\nRESPONSE", menu_cal_enh_acb},
#endif
#ifdef __VNA_Z_RENORMALIZATION__
  { MT_ADV_CALLBACK, KM_CAL_LOAD_R, "STANDARD\nLOAD R " R_LINK_COLOR "%bF" S_OHM, menu_keyboard_acb},
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_trace[] = {
  { MT_ADV_CALLBACK, 0, "TRACE %d", menu_trace_acb },
  { MT_ADV_CALLBACK, 1, "TRACE %d", menu_trace_acb },
  { MT_ADV_CALLBACK, 2, "TRACE %d", menu_trace_acb },
  { MT_ADV_CALLBACK, 3, "TRACE %d", menu_trace_acb },
#if STORED_TRACES == 1
  { MT_ADV_CALLBACK, 0, "%s TRACE", menu_stored_trace_acb},
#elif STORED_TRACES > 1
  { MT_ADV_CALLBACK, 0, "%s TRACE A", menu_stored_trace_acb},
  { MT_ADV_CALLBACK, 1, "%s TRACE B", menu_stored_trace_acb},
#if STORED_TRACES > 2
  { MT_ADV_CALLBACK, 2, "%s TRACE C", menu_stored_trace_acb},
#endif
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_format4[] = {
  { MT_ADV_CALLBACK, F_S21|TRC_Rser,   "SERIES R",   menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_Xser,   "SERIES X",   menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_Zser,   "SERIES |Z|", menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_Rsh,    "SHUNT R",    menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_Xsh,    "SHUNT X",    menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_Zsh,    "SHUNT |Z|",  menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_Qs21,   "Q FACTOR",   menu_format_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_formatS21[] = {
  { MT_ADV_CALLBACK, F_S21|TRC_LOGMAG, "LOGMAG",      menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_PHASE,  "PHASE",       menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_DELAY,  "DELAY",       menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_SMITH,  "SMITH",       menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_POLAR,  "POLAR",       menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_LINEAR, "LINEAR",      menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_REAL,   "REAL",        menu_format_acb },
  { MT_ADV_CALLBACK, F_S21|TRC_IMAG,   "IMAG",        menu_format_acb },
  { MT_SUBMENU,          0, S_RARROW " MORE",     menu_format4 },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_format3[] = {
  { MT_ADV_CALLBACK, F_S11|TRC_ZPHASE, "Z PHASE",    menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Cs,     "SERIES C",   menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Ls,     "SERIES L",   menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Rp,     "PARALLEL R", menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Xp,     "PARALLEL X", menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Cp,     "PARALLEL C", menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Lp,     "PARALLEL L", menu_format_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_format2[] = {
  { MT_ADV_CALLBACK, F_S11|TRC_POLAR,  "POLAR",       menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_LINEAR, "LINEAR",      menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_REAL,   "REAL",        menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_IMAG,   "IMAG",        menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Q,      "Q FACTOR",    menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_G,      "CONDUCTANCE", menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_B,      "SUSCEPTANCE", menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Y,      "|Y|",         menu_format_acb },
  { MT_SUBMENU,         0, S_RARROW " MORE",     menu_format3 },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_formatS11[] = {
  { MT_ADV_CALLBACK, F_S11|TRC_LOGMAG, "LOGMAG",       menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_PHASE,  "PHASE",        menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_DELAY,  "DELAY",        menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_SMITH,  "SMITH",        menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_SWR,    "SWR",          menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_R,      "RESISTANCE",   menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_X,      "REACTANCE",    menu_format_acb },
  { MT_ADV_CALLBACK, F_S11|TRC_Z,      "|Z|",          menu_format_acb },
  { MT_SUBMENU,          0, S_RARROW " MORE",     menu_format2 },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_scale[] = {
  { MT_CALLBACK,     0,            "AUTO SCALE",          menu_auto_scale_cb },
  { MT_ADV_CALLBACK, KM_TOP,       "TOP",                 menu_scale_keyboard_acb },
  { MT_ADV_CALLBACK, KM_BOTTOM,    "BOTTOM",              menu_scale_keyboard_acb },
  { MT_ADV_CALLBACK, KM_SCALE,     "SCALE/DIV",           menu_scale_keyboard_acb },
  { MT_ADV_CALLBACK, KM_REFPOS,    "REFERENCE\nPOSITION", menu_scale_keyboard_acb },
  { MT_ADV_CALLBACK, KM_EDELAY,    "E-DELAY",             menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_S21OFFSET, "S21 OFFSET\n " R_LINK_COLOR "%b.3F" S_dB, menu_keyboard_acb },
#ifdef __USE_GRID_VALUES__
  { MT_ADV_CALLBACK, VNA_MODE_SHOW_GRID, "SHOW GRID\nVALUES", menu_vna_mode_acb },
  { MT_ADV_CALLBACK, VNA_MODE_DOT_GRID , "DOT GRID",          menu_vna_mode_acb },
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_transform[] = {
  { MT_ADV_CALLBACK, 0,                       "TRANSFORM\n%s",      menu_transform_acb },
  { MT_ADV_CALLBACK, TD_FUNC_LOWPASS_IMPULSE, "LOW PASS\nIMPULSE",  menu_transform_filter_acb },
  { MT_ADV_CALLBACK, TD_FUNC_LOWPASS_STEP,    "LOW PASS\nSTEP",     menu_transform_filter_acb },
  { MT_ADV_CALLBACK, TD_FUNC_BANDPASS,        "BANDPASS",           menu_transform_filter_acb },
  { MT_ADV_CALLBACK, 0,                       "WINDOW\n " R_LINK_COLOR "%s", menu_transform_window_acb },
  { MT_ADV_CALLBACK, KM_VELOCITY_FACTOR,      "VELOCITY F.\n " R_LINK_COLOR "%d%%%%", menu_keyboard_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_bandwidth[] = {
#ifdef BANDWIDTH_8000
  { MT_ADV_CALLBACK, BANDWIDTH_8000, "%u " S_Hz, menu_bandwidth_acb },
#endif
#ifdef BANDWIDTH_4000
  { MT_ADV_CALLBACK, BANDWIDTH_4000, "%u " S_Hz, menu_bandwidth_acb },
#endif
#ifdef BANDWIDTH_2000
  { MT_ADV_CALLBACK, BANDWIDTH_2000, "%u " S_Hz, menu_bandwidth_acb },
#endif
#ifdef BANDWIDTH_1000
  { MT_ADV_CALLBACK, BANDWIDTH_1000, "%u " S_Hz, menu_bandwidth_acb },
#endif
#ifdef BANDWIDTH_333
  { MT_ADV_CALLBACK, BANDWIDTH_333,  "%u " S_Hz, menu_bandwidth_acb },
#endif
#ifdef BANDWIDTH_100
  { MT_ADV_CALLBACK, BANDWIDTH_100,  "%u " S_Hz, menu_bandwidth_acb },
#endif
#ifdef BANDWIDTH_30
  { MT_ADV_CALLBACK, BANDWIDTH_30,   "%u " S_Hz, menu_bandwidth_acb },
#endif
#ifdef BANDWIDTH_10
  { MT_ADV_CALLBACK, BANDWIDTH_10,   "%u " S_Hz, menu_bandwidth_acb },
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

#ifdef __USE_SMOOTH__
const menuitem_t menu_smooth_count[] = {
  { MT_ADV_CALLBACK, VNA_MODE_SMOOTH, "SMOOTH\n " R_LINK_COLOR "%s avg",menu_vna_mode_acb },
  { MT_ADV_CALLBACK, 0, "SMOOTH\nOFF",menu_smooth_acb },
  { MT_ADV_CALLBACK, 1, "x%d", menu_smooth_acb },
  { MT_ADV_CALLBACK, 2, "x%d", menu_smooth_acb },
  { MT_ADV_CALLBACK, 4, "x%d", menu_smooth_acb },
  { MT_ADV_CALLBACK, 5, "x%d", menu_smooth_acb },
  { MT_ADV_CALLBACK, 6, "x%d", menu_smooth_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

const menuitem_t menu_display[] = {
  { MT_ADV_CALLBACK, 0, "TRACE",                               menu_traces_acb },
  { MT_SUBMENU,      0, "FORMAT\n S11 (REFL)",                 menu_formatS11 },
  { MT_SUBMENU,      0, "FORMAT\n S21 (THRU)",                 menu_formatS21 },
  { MT_ADV_CALLBACK, 0, "CHANNEL\n " R_LINK_COLOR "%s",        menu_channel_acb },
  { MT_SUBMENU,      0, "SCALE",                               menu_scale },
  { MT_SUBMENU,      0, "TRANSFORM",                           menu_transform },
  { MT_ADV_CALLBACK, 0, "IF BANDWIDTH\n " R_LINK_COLOR "%u" S_Hz, menu_bandwidth_sel_acb },
#ifdef __USE_SMOOTH__
  { MT_SUBMENU,      0, "DATA SMOOTH",                         menu_smooth_count },
#endif
#ifdef __VNA_Z_RENORMALIZATION__
  { MT_ADV_CALLBACK, KM_Z_PORT, "PORT-Z\n " R_LINK_COLOR "50 " S_RARROW "%bF" S_OHM, menu_keyboard_acb},
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_sweep_points[] = {
  { MT_ADV_CALLBACK, KM_POINTS, "SET POINTS\n " R_LINK_COLOR "%d", (const void *)menu_keyboard_acb },
  { MT_ADV_CALLBACK, 0, "%d point", menu_points_acb },
#if POINTS_SET_COUNT > 1
  { MT_ADV_CALLBACK, 1, "%d point", menu_points_acb },
#endif
#if POINTS_SET_COUNT > 2
  { MT_ADV_CALLBACK, 2, "%d point", menu_points_acb },
#endif
#if POINTS_SET_COUNT > 3
  { MT_ADV_CALLBACK, 3, "%d point", menu_points_acb },
#endif
#if POINTS_SET_COUNT > 4
  { MT_ADV_CALLBACK, 4, "%d point", menu_points_acb },
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

#ifdef H4_GRID_MENU
// Band range editor. All changes remain in the draft until Apply.
static H4_UI_CCM_ZERO h4_band_t band_sd[H4_BAND_MAX];
static H4_UI_CCM_INIT const h4_band_t *band_table=h4_default_bands;
static H4_UI_CCM_ZERO unsigned band_count;
static H4_UI_CCM_ZERO enum { BAND_DEFAULT, BAND_SD, BAND_INVALID } band_source;
static H4_UI_CCM_ZERO uint32_t band_mask;
static H4_UI_CCM_ZERO h4_range_t band_draft;
static H4_UI_CCM_INIT unsigned band_expansion=30;
static H4_UI_CCM_INIT bool band_manual=true, band_quick=true;
static H4_UI_CCM_ZERO bool band_applied, band_input_error, band_from_swr_plot;
static H4_UI_CCM_ZERO h4_range_t band_last;
static H4_UI_CCM_ZERO uint32_t band_last_mask;
static H4_UI_CCM_INIT unsigned band_last_expansion=30;
static H4_UI_CCM_INIT bool band_last_manual=true;
static H4_UI_CCM_INIT struct { bool draft, applied; } band_visibility={true,true};
static H4_UI_CCM_ZERO unsigned band_page;
static H4_UI_CCM_ZERO menuitem_t band_picker[13];
static const menuitem_t menu_band_range[];

// Use the original FatFs workspace; do not draw LCD pixels while it is open.
static bool band_create_defaults(void) {
  FRESULT res=f_open(fs_file,"/Settings/bands.ini",FA_CREATE_NEW|FA_WRITE);
  if (res!=FR_OK) return false;
  char line[H4_BAND_LINE];
  UINT n=0;
  const char header[]=H4_BAND_HEADER "\r\n";
  bool ok=f_write(fs_file,header,sizeof(header)-1,&n)==FR_OK && n==sizeof(header)-1;
  for (unsigned i=0;ok && i<h4_default_band_count;++i) {
    const h4_band_t *r=&h4_default_bands[i];
    unsigned len=plot_printf(line,sizeof(line),"\"%s\",%u,%u,%s\r\n",r->name,
      (unsigned)r->start,(unsigned)r->stop,r->quick?"true":"false");
    ok=f_write(fs_file,line,len,&n)==FR_OK && n==len;
  }
  if (f_close(fs_file)!=FR_OK) ok=false;
  if (!ok) (void)f_unlink("/Settings/bands.ini"); // Only our incomplete new file.
  return ok;
}
static bool band_read_line(const char *line,bool *header,unsigned *count) {
  if (!*header) return *header=h4_band_header(line);
  h4_band_t row;
  int r=h4_band_parse(line,&row);
  return r==0 || (r>0 && row.start>=FREQUENCY_MIN && row.stop<=FREQUENCY_MAX &&
                  h4_band_append(band_sd,count,&row));
}
static void band_reload(void) {
  band_table=h4_default_bands;
  band_count=h4_default_band_count;
  band_source=BAND_DEFAULT;
  unsigned count=0, len=0;
  bool ok=true, io_ok=true, header=false;
  char line[H4_BAND_LINE];
  lcd_bulk_finish();
  if (f_mount(fs_volume,"",1)!=FR_OK) {f_mount(NULL,"",0); return;}
  FRESULT res=f_open(fs_file,"/Settings/bands.ini",FA_OPEN_EXISTING|FA_READ);
  if (res!=FR_OK) {
    if (res==FR_NO_FILE) {
      band_source=band_create_defaults()?BAND_DEFAULT:BAND_INVALID;
    } else band_source=BAND_INVALID;
    f_mount(NULL,"",0);
    if (res==FR_NO_FILE && band_source==BAND_INVALID) ui_message_box("SD write error","bands.ini",1500);
    return;
  }
  // Read small chunks into the beginning of spi_buffer, away from FIL/FATFS.
  char *buf=(char *)spi_buffer;
  while (ok) {
    UINT nr=0;
    res=f_read(fs_file,buf,128,&nr);
    if (res!=FR_OK) {io_ok=false; break;}
    for (unsigned i=0;i<nr && ok;++i) {
      unsigned char c=(unsigned char)buf[i];
      if (c=='\n') {
        line[len]=0;
        ok=band_read_line(line,&header,&count);
        len=0;
      } else if (!c || len>=sizeof(line)-1) ok=false;
      else line[len++]=(char)c;
    }
    if (!nr) break;
  }
  if (ok && io_ok && len) {
    line[len]=0;
    ok=band_read_line(line,&header,&count);
  }
  if (f_close(fs_file)!=FR_OK) io_ok=false;
  if (io_ok && ok && header && count) {
    band_table=band_sd; band_count=count; band_source=BAND_SD;
  } else {
    band_source=BAND_INVALID;
    // Never delete a file after an I/O failure. Only replace confirmed bad format.
    if (io_ok && f_unlink("/Settings/bands.ini")==FR_OK && band_create_defaults())
      band_source=BAND_DEFAULT;
  }
  f_mount(NULL,"",0);
  if (io_ok && band_source==BAND_INVALID) ui_message_box("SD write error","bands.ini",1500);
}

static bool band_auto_range(void) {
  h4_range_t r;
  if (!h4_band_range(band_table,band_count,band_mask,band_expansion,
                     FREQUENCY_MIN,FREQUENCY_MAX,&r)) return false;
  band_draft=r; band_manual=false; return true;
}
static bool band_valid_range(void) {
  return band_draft.start>=FREQUENCY_MIN && band_draft.stop<=FREQUENCY_MAX &&
         band_draft.start<band_draft.stop;
}
static bool band_outside_cal(void) {
  return (cal_status&CALSTAT_APPLY) &&
         (band_draft.start<cal_frequency0 || band_draft.stop>cal_frequency1);
}
static unsigned band_selected_count(void) {
  unsigned n=0;
  for (uint32_t m=band_mask;m;m&=m-1) ++n;
  return n;
}
static void band_sync_plot(void) {
  band_draft=(h4_range_t){get_sweep_frequency(ST_START),get_sweep_frequency(ST_STOP)};
  band_mask=0; band_manual=true;
  // Prefer an exact preset if the plot has not already been set by the editor.
  for (unsigned i=0;i<band_count;++i) {
    if (band_draft.start==band_table[i].start && band_draft.stop==band_table[i].stop) {
      band_mask=UINT32_C(1)<<i; break;
    }
  }
}
static bool band_matches_plot(void) {
  return band_applied && band_last.start==get_sweep_frequency(ST_START) &&
                         band_last.stop==get_sweep_frequency(ST_STOP);
}
static UI_FUNCTION_ADV_CALLBACK(menu_band_open_cb) {
  if (b) {
    unsigned n=0;
    if (band_matches_plot()) {
      for (unsigned i=0;i<band_count;++i) {
        if (!(band_last_mask&(UINT32_C(1)<<i))) continue;
        ++n;
        if (n==1) plot_printf(b->label,sizeof(b->label),"Bands / range\n%s",band_table[i].name);
      }
    }
    if (n>1) plot_printf(b->label,sizeof(b->label),"Bands / range\n%u selected",n);
    else if (!n) plot_printf(b->label,sizeof(b->label),"Bands / range\nCustom");
    return;
  }
  band_from_swr_plot=data!=0;
  if (!band_count) band_reload();
  band_input_error=false;
  band_expansion=band_last_expansion;
  band_visibility.draft=band_visibility.applied;
  if (!band_matches_plot()) band_sync_plot();
  else {
    band_draft=band_last;
    band_mask=band_last_mask;
    band_manual=band_last_manual;
  }
  menu_push_submenu(menu_band_range);
}

static void band_build_picker(void);
static UI_FUNCTION_ADV_CALLBACK(menu_band_item_acb) {
  if (data>=band_count) return;
  uint32_t bit=UINT32_C(1)<<data;
  if (b) {
    b->icon=BUTTON_ICON_NONE;
    // Do not feed user-provided strings to printf as format strings.
    plot_printf(b->label,sizeof(b->label),"%s",band_table[data].name);
    return;
  }
  band_mask^=bit; // one or several bands, no explicit mode switch
  band_input_error=false;
  if (!band_auto_range()) band_manual=true;
}
static UI_FUNCTION_CALLBACK(menu_show_bands_cb) {
  (void)data;
  band_visibility.draft=!band_visibility.draft;
}
// Band choice and joystick focus are independent. Zero denotes a non-band tile.
static unsigned band_tile_state(const menuitem_t *m) {
  if (m->type!=MT_ADV_CALLBACK || m->reference!=(const void *)menu_band_item_acb || m->data>=band_count)
    return 0;
  return (band_mask&(UINT32_C(1)<<m->data))?2:1;
}
static UI_FUNCTION_CALLBACK(menu_band_page_cb) {
  if (data==3) {
    // Clear selection, not the current frequencies or expansion settings.
    band_mask=0; band_manual=true; band_input_error=false;
    return;
  }
  if (data==0 && band_page) --band_page;
  if (data==1) ++band_page;
  if (data==2) {band_quick=!band_quick; band_page=0;}
  band_build_picker();
  menu_set_submenu(band_picker);
}
static void band_build_picker(void) {
  unsigned visible=0, n=0;
  for (unsigned i=0;i<band_count;++i)
    if (!band_quick || band_table[i].quick) ++visible;
  if (!visible) {band_quick=false; visible=band_count;}
  // Keep a second page available for the filter control even on short lists.
  unsigned last_page=visible>9?(visible-1)/9:1;
  if (band_page>last_page) band_page=last_page;
  unsigned skip=band_page*9;
  for (unsigned i=0;i<band_count && n<9;++i) {
    if (band_quick && !band_table[i].quick) continue;
    if (skip) {--skip; continue;}
    band_picker[n++]=(menuitem_t){MT_ADV_CALLBACK,i,"Band",menu_band_item_acb};
  }
  if (band_page<last_page) band_picker[n++]=(menuitem_t){MT_CALLBACK,1,"Next page",menu_band_page_cb};
  if (!band_page) band_picker[n++]=(menuitem_t){MT_CALLBACK,3,"Clean",menu_band_page_cb};
  else band_picker[n++]=(menuitem_t){MT_CALLBACK,2,band_quick?"All bands":"Quick bands",menu_band_page_cb};
  if (band_page) {
    band_picker[n++]=(menuitem_t){MT_CALLBACK,0,S_LARROW " Back",menu_band_page_cb};
    band_picker[n++]=(menuitem_t){MT_NEXT,0,NULL,NULL};
  } else band_picker[n++]=(menuitem_t){MT_NEXT,0,NULL,menu_back};
}
// 9 entries + Next + filter + Back + sentinel = 13 array elements.
static void band_selection_label(char *label, unsigned capacity) {
  unsigned n=band_selected_count(), shown=0;
  if (!n) {
    plot_printf(label,capacity,"Bands\nCustom range");
    return;
  }
  h4_range_t raw;
  if (!h4_band_range(band_table,band_count,band_mask,0,
                     FREQUENCY_MIN,FREQUENCY_MAX,&raw)) {
    plot_printf(label,capacity,"Bands\nInvalid selection");
    return;
  }
  // The actual full-width tile uses a 64-byte label. Reserve its last line
  // before appending names, so raw endpoints never disappear for long lists.
  char bounds[40];
  plot_printf(bounds,sizeof(bounds),"\n%q" S_Hz " - %q" S_Hz,raw.start,raw.stop);
  unsigned suffix=strlen(bounds);
  plot_printf(label,capacity,"Bands\n");
  unsigned len=strlen(label);
  if (capacity<=len+suffix+8) {
    plot_printf(label,capacity,"Bands\n%u selected",n);
    return;
  }
  unsigned names_cap=capacity-suffix;
  for (unsigned i=0;i<band_count;++i) {
    if (!(band_mask&(UINT32_C(1)<<i))) continue;
    unsigned name_len=strlen(band_table[i].name), sep=shown?3:0;
    unsigned reserve=shown+1<n?4:0;
    if (len+sep+name_len+reserve>=names_cap) break;
    if (sep) {memcpy(label+len," + ",sep); len+=sep;}
    memcpy(label+len,band_table[i].name,name_len);
    len+=name_len; label[len]=0; ++shown;
  }
  if (shown<n) {
    if (shown) plot_printf(label+len,names_cap-len," +%u",n-shown);
    else plot_printf(label+len,names_cap-len,"%u bands",n);
  }
  len=strlen(label);
  memcpy(label+len,bounds,suffix+1);
}
static UI_FUNCTION_ADV_CALLBACK(menu_band_select_acb) {
  (void)data;
  if (b) {band_selection_label(b->label,sizeof(b->label)); return;}
  band_page=0; band_build_picker(); menu_push_submenu(band_picker);
}
// Commit a draft only after validation. Implicit exits never turn calibration off.
static bool band_commit(bool allow_cal_off) {
  if (band_input_error || !band_valid_range()) return false;
  bool cal_off=band_outside_cal();
  if (cal_off) {
    if (!allow_cal_off) return false;
    cal_status&=~CALSTAT_APPLY;
  }
  if (cal_off || band_draft.start!=get_sweep_frequency(ST_START) ||
      band_draft.stop!=get_sweep_frequency(ST_STOP))
    set_sweep_range(band_draft.start,band_draft.stop);
  breeze_cal_sync(true);
  band_last=band_draft; band_applied=true;
  band_last_mask=band_mask; band_last_expansion=band_expansion;
  band_last_manual=band_manual;
  band_visibility.applied=band_visibility.draft;
  return true;
}
static UI_FUNCTION_CALLBACK(menu_band_cancel_cb) {
  (void)data;
  if (band_from_swr_plot && tune_band_return()) return;
  menu_move_back(false);
}
static UI_FUNCTION_ADV_CALLBACK(menu_band_apply_acb) {
  (void)data;
  if (b) {
    const char *status=band_input_error?"Invalid input":!band_valid_range()?"Invalid range":band_outside_cal()?"Cal will turn off":
         !breeze_cal_complete()?"Uncalibrated":cal_power!=current_props._power?"Cal power differs":
         band_draft.start==cal_frequency0 && band_draft.stop==cal_frequency1 && sweep_points==cal_sweep_points?"Cal exact":"Cal interpolated";
    plot_printf(b->label,sizeof(b->label),"Apply\n%s",status);
    return;
  }
  if (!band_commit(true)) return;
  mode_disk_save(true); // Only a valid explicit Apply persists the profiles.
  if (!tune_band_return()) ui_mode_normal();
}
// End band editor callbacks. Bands are loaded at startup, not by a menu item.
static const menuitem_t menu_band_range[]={
  {MT_ADV_CALLBACK,0,"Bands",menu_band_select_acb},
  {MT_ADV_CALLBACK,KM_BAND_EXPANSION,"Expansion",menu_keyboard_acb},
  {MT_CALLBACK,0,"Show bands",menu_show_bands_cb},
  {MT_ADV_CALLBACK,KM_BAND_START,"Start",menu_keyboard_acb},
  {MT_ADV_CALLBACK,KM_BAND_STOP,"Stop",menu_keyboard_acb},
  {MT_CALLBACK,0,S_LARROW " BACK",menu_back_cb},
  {MT_CALLBACK,0,"Cancel",menu_band_cancel_cb},
  {MT_ADV_CALLBACK,0,"Apply",menu_band_apply_acb},
  {MT_NEXT,0,NULL,NULL}
};
#endif

const menuitem_t menu_stimulus[] = {
  { MT_ADV_CALLBACK, KM_START,  "START",         menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_STOP,   "STOP",          menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_CENTER, "CENTER",        menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_SPAN,   "SPAN",          menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_CW,     "CW FREQ",       menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_STEP,   "FREQ STEP\n " R_LINK_COLOR "%bF" S_Hz, menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_VAR,    "JOG STEP\n " R_LINK_COLOR "AUTO",      menu_keyboard_acb },
  { MT_ADV_CALLBACK,      0,    "SWEEP POINTS\n " R_LINK_COLOR "%u",  menu_points_sel_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_marker_sel[] = {
  { MT_ADV_CALLBACK, 0, "MARKER %d", menu_marker_sel_acb },
#if MARKERS_MAX >=2
  { MT_ADV_CALLBACK, 1, "MARKER %d", menu_marker_sel_acb },
#endif
#if MARKERS_MAX >=3
  { MT_ADV_CALLBACK, 2, "MARKER %d", menu_marker_sel_acb },
#endif
#if MARKERS_MAX >=4
  { MT_ADV_CALLBACK, 3, "MARKER %d", menu_marker_sel_acb },
#endif
#if MARKERS_MAX >=5
  { MT_ADV_CALLBACK, 4, "MARKER %d", menu_marker_sel_acb },
#endif
#if MARKERS_MAX >=6
  { MT_ADV_CALLBACK, 5, "MARKER %d", menu_marker_sel_acb },
#endif
#if MARKERS_MAX >=7
  { MT_ADV_CALLBACK, 6, "MARKER %d", menu_marker_sel_acb },
#endif
#if MARKERS_MAX >=8
  { MT_ADV_CALLBACK, 7, "MARKER %d", menu_marker_sel_acb },
#endif
  { MT_CALLBACK, 0,     "ALL OFF", menu_marker_disable_all_cb },
  { MT_ADV_CALLBACK, 0,   "DELTA", menu_marker_delta_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_marker_ops[] = {
  { MT_CALLBACK, ST_START,         S_RARROW" START",   menu_marker_op_cb },
  { MT_CALLBACK, ST_STOP,          S_RARROW" STOP",    menu_marker_op_cb },
  { MT_CALLBACK, ST_CENTER,        S_RARROW" CENTER",  menu_marker_op_cb },
  { MT_CALLBACK, ST_SPAN,          S_RARROW" SPAN",    menu_marker_op_cb },
  { MT_CALLBACK, UI_MARKER_EDELAY, S_RARROW" E-DELAY", menu_marker_op_cb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_marker_s21smith[] = {
  { MT_ADV_CALLBACK, MS_LIN,      "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_LOG,      "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_REIM,     "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_SHUNT_RX, "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_SHUNT_RLC, "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_SERIES_RX,"%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_SERIES_RLC,"%s", menu_marker_smith_acb },
  { MT_NEXT, 0, NULL, (const void *)menu_back } // next-> menu_back
};

const menuitem_t menu_marker_s11smith[] = {
  { MT_ADV_CALLBACK, MS_LIN, "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_LOG, "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_REIM,"%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_RX,  "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_RLC, "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_GB,  "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_GLC, "%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_RpXp,"%s", menu_marker_smith_acb },
  { MT_ADV_CALLBACK, MS_RpLC,"%s", menu_marker_smith_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

#ifdef __VNA_MEASURE_MODULE__
// Select menu depend from measure mode
#ifdef __USE_LC_MATCHING__
const menuitem_t menu_measure_lc[] = {
  { MT_ADV_CALLBACK, MEASURE_NONE,        "OFF",                menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_LC_MATH,     "L/C MATCH",          menu_measure_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

#ifdef __S11_CABLE_MEASURE__
const menuitem_t menu_measure_cable[] = {
  { MT_ADV_CALLBACK, MEASURE_NONE,        "OFF",                menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_S11_CABLE,   "CABLE\n (S11)",      menu_measure_acb },
  { MT_ADV_CALLBACK, KM_VELOCITY_FACTOR,  "VELOCITY F.\n " R_LINK_COLOR "%d%%%%", menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_ACTUAL_CABLE_LEN, "CABLE LENGTH",       menu_keyboard_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

#ifdef __S11_RESONANCE_MEASURE__
const menuitem_t menu_measure_resonance[] = {
  { MT_ADV_CALLBACK, MEASURE_NONE,        "OFF",                menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_S11_RESONANCE,"RESONANCE\n (S11)", menu_measure_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

#ifdef __S21_MEASURE__
const menuitem_t menu_measure_s21[] = {
  { MT_ADV_CALLBACK, MEASURE_NONE,        "OFF",                menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_SHUNT_LC,    "SHUNT LC\n (S21)",   menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_SERIES_LC,   "SERIES LC\n (S21)",  menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_SERIES_XTAL, "SERIES\nXTAL (S21)", menu_measure_acb },
  { MT_ADV_CALLBACK, KM_MEASURE_R,        " Rl = " R_LINK_COLOR "%b.4F" S_OHM, menu_keyboard_acb},
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_measure_filter[] = {
  { MT_ADV_CALLBACK, MEASURE_NONE,         "OFF",               menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_FILTER,       "FILTER\n (S21)",    menu_measure_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

const menuitem_t menu_measure[] = {
  { MT_ADV_CALLBACK, MEASURE_NONE,        "OFF",                menu_measure_acb },
#ifdef __USE_LC_MATCHING__
  { MT_ADV_CALLBACK, MEASURE_LC_MATH,     "L/C MATCH",          menu_measure_acb },
#endif
#ifdef __S11_CABLE_MEASURE__
  { MT_ADV_CALLBACK, MEASURE_S11_CABLE,   "CABLE\n (S11)",      menu_measure_acb },
#endif
#ifdef __S11_RESONANCE_MEASURE__
  { MT_ADV_CALLBACK, MEASURE_S11_RESONANCE,"RESONANCE\n (S11)", menu_measure_acb },
#endif
#ifdef __S21_MEASURE__
  { MT_ADV_CALLBACK, MEASURE_SHUNT_LC,    "SHUNT LC\n (S21)",   menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_SERIES_LC,   "SERIES LC\n (S21)",  menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_SERIES_XTAL, "SERIES\nXTAL (S21)", menu_measure_acb },
  { MT_ADV_CALLBACK, MEASURE_FILTER,      "FILTER\n (S21)",     menu_measure_acb },
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

// Dynamic menu selector depend from measure mode
const menuitem_t *menu_measure_list[] = {
  [MEASURE_NONE] = menu_measure,
#ifdef __USE_LC_MATCHING__
  [MEASURE_LC_MATH] = menu_measure_lc,
#endif
#ifdef __S21_MEASURE__
  [MEASURE_SHUNT_LC] = menu_measure_s21,
  [MEASURE_SERIES_LC] = menu_measure_s21,
  [MEASURE_SERIES_XTAL] = menu_measure_s21,
  [MEASURE_FILTER] = menu_measure_filter,
#endif
#ifdef __S11_CABLE_MEASURE__
  [MEASURE_S11_CABLE] = menu_measure_cable,
#endif
#ifdef __S11_RESONANCE_MEASURE__
  [MEASURE_S11_RESONANCE] = menu_measure_resonance,
#endif
};
#endif

const menuitem_t menu_marker[] = {
  { MT_SUBMENU,                0,   "SELECT\nMARKER",              menu_marker_sel    },
  { MT_ADV_CALLBACK,VNA_MODE_SEARCH,"SEARCH\n " R_LINK_COLOR "%s", menu_vna_mode_acb },
  { MT_CALLBACK, MK_SEARCH_LEFT,    "SEARCH\n " S_LARROW "LEFT",   menu_marker_search_dir_cb },
  { MT_CALLBACK, MK_SEARCH_RIGHT,   "SEARCH\n " S_RARROW "RIGHT",  menu_marker_search_dir_cb },
  { MT_SUBMENU,                0,   "OPERATIONS",                  menu_marker_ops    },
  { MT_ADV_CALLBACK,           0,   "TRACKING",                    menu_marker_tracking_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

#ifdef __DFU_SOFTWARE_MODE__
const menuitem_t menu_dfu[] = {
#ifdef __SD_CARD_DUMP_FIRMWARE__
  { MT_CALLBACK, FMT_BIN_FILE, "Dump Firmware", menu_sdcard_cb },
#endif
  { MT_CALLBACK, 0, "Reset and enter DFU", menu_dfu_cb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

#ifdef __USE_SERIAL_CONSOLE__
const menuitem_t menu_serial_speed[] = {
  { MT_ADV_CALLBACK, 0, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 1, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 2, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 3, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 4, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 5, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 6, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 7, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 8, "%u", menu_serial_speed_acb },
  { MT_ADV_CALLBACK, 9, "%u", menu_serial_speed_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

const menuitem_t menu_connection[] = {
  { MT_ADV_CALLBACK, VNA_MODE_CONNECTION, "CONNECTION\n " R_LINK_COLOR "%s", menu_vna_mode_acb },
  { MT_ADV_CALLBACK, 0, "SERIAL SPEED\n " R_LINK_COLOR "%u", menu_serial_speed_sel_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

#ifdef H4_GRID_MENU
static UI_FUNCTION_CALLBACK(menu_reset_execute_cb) {
  lcd_bulk_finish();
  bool sd_ok=true;
  if (data==BREEZE_RESET_PROFILES || data==BREEZE_RESET_FACTORY)
    sd_ok=mode_sd_reset();
  if (data==BREEZE_RESET_CALIBRATION || data==BREEZE_RESET_ADV || data==BREEZE_RESET_FACTORY)
    sd_ok=reset_cal_files((breeze_reset_scope_t)data) && sd_ok;
  bool flash_ok=breeze_reset_storage((breeze_reset_scope_t)data);
  if (!sd_ok || !flash_ok)
    ui_message_box("Reset failed", !sd_ok?"Check microSD":"Check Flash after restart", 2000);
  // Restart without capturing or saving the old RAM profile.
  NVIC_SystemReset();
}
#define RESET_CONFIRM(name, scope, caption) \
static const menuitem_t name[] = { \
  { MT_CALLBACK, 0, S_LARROW " BACK", menu_back_cb }, \
  { MT_CALLBACK, scope, caption, menu_reset_execute_cb }, \
  { MT_NEXT, 0, NULL, NULL } \
}
RESET_CONFIRM(menu_reset_settings, BREEZE_RESET_SETTINGS, "Reset CONFIG\nand restart");
RESET_CONFIRM(menu_reset_cal, BREEZE_RESET_CALIBRATION, "Erase C0-C6\nand restart");
RESET_CONFIRM(menu_reset_adv, BREEZE_RESET_ADV, "Erase Cable + LC\nand adapter zero");
RESET_CONFIRM(menu_reset_profiles, BREEZE_RESET_PROFILES, "Erase SD profiles\nand restart");
RESET_CONFIRM(menu_reset_factory, BREEZE_RESET_FACTORY, "Erase CONFIG + profiles\nC0-C6 + Cable + LC");
#undef RESET_CONFIRM
static UI_FUNCTION_CALLBACK(menu_reset_select_cb) {
  static const menuitem_t *const menus[] = {
    menu_reset_settings, menu_reset_cal, menu_reset_adv, menu_reset_profiles, menu_reset_factory
  };
  if (data >= sizeof(menus)/sizeof(menus[0])) return;
  menu_push_submenu(menus[data]);
  selection = 0; // Default joystick focus is Back, never the destructive action.
}
const menuitem_t menu_clear[] = {
  { MT_CALLBACK, BREEZE_RESET_SETTINGS, "Reset HW CONFIG", menu_reset_select_cb },
  { MT_CALLBACK, BREEZE_RESET_CALIBRATION, "Clear calibration", menu_reset_select_cb },
  { MT_CALLBACK, BREEZE_RESET_ADV, "Clear Adv. Calibration", menu_reset_select_cb },
  { MT_CALLBACK, BREEZE_RESET_PROFILES, "Reset profiles", menu_reset_select_cb },
  { MT_CALLBACK, BREEZE_RESET_FACTORY, "Factory reset", menu_reset_select_cb },
  { MT_NEXT, 0, NULL, menu_back }
};
#else
const menuitem_t menu_clear[] = {
  { MT_CALLBACK, MENU_CONFIG_RESET, "CLEAR ALL\nAND RESET", menu_config_cb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

#ifdef USE_VARIABLE_OFFSET_MENU
const menuitem_t menu_offset[] = {
  { MT_ADV_CALLBACK, 0, "%d" S_Hz, menu_offset_acb },
  { MT_ADV_CALLBACK, 1, "%d" S_Hz, menu_offset_acb },
  { MT_ADV_CALLBACK, 2, "%d" S_Hz, menu_offset_acb },
  { MT_ADV_CALLBACK, 3, "%d" S_Hz, menu_offset_acb },
  { MT_ADV_CALLBACK, 4, "%d" S_Hz, menu_offset_acb },
  { MT_ADV_CALLBACK, 5, "%d" S_Hz, menu_offset_acb },
  { MT_ADV_CALLBACK, 6, "%d" S_Hz, menu_offset_acb },
  { MT_ADV_CALLBACK, 7, "%d" S_Hz, menu_offset_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

#ifdef __USE_RTC__
static UI_FUNCTION_ADV_CALLBACK(menu_rtc_out_acb) {
  (void)data;
  if(b) {
    if (rtc_clock_output_enabled()) {
      b->icon = BUTTON_ICON_CHECK;
      b->p1.text = "ON";
    } else
      b->p1.text = "OFF";
    return;
  }
  rtc_clock_output_toggle();
}

const menuitem_t menu_rtc[] = {
  { MT_ADV_CALLBACK, KM_RTC_DATE,  "SET DATE",                               menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_RTC_TIME,  "SET TIME",                               menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_RTC_CAL,   "RTC CAL\n " R_LINK_COLOR "%+b.3f" S_PPM, menu_keyboard_acb },
  { MT_ADV_CALLBACK, 0,            "RTC 512" S_Hz "\n Led2 %s",              menu_rtc_out_acb },
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};
#endif

const menuitem_t menu_device[] = {
  { MT_ADV_CALLBACK, KM_THRESHOLD, "THRESHOLD\n " R_LINK_COLOR "%.6q",         menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_XTAL,      "TCXO\n " R_LINK_COLOR "%.6q",              menu_keyboard_acb },
  { MT_ADV_CALLBACK, KM_VBAT,      "VBAT OFFSET\n " R_LINK_COLOR "%um" S_VOLT, menu_keyboard_acb },
#ifdef USE_VARIABLE_OFFSET_MENU
  { MT_ADV_CALLBACK, 0,            "IF OFFSET\n " R_LINK_COLOR "%d" S_Hz,      menu_offset_sel_acb },
#endif
#ifdef __USE_BACKUP__
  { MT_ADV_CALLBACK, VNA_MODE_BACKUP,"REMEMBER\nSTATE",                        menu_vna_mode_acb},
#endif
  { MT_ADV_CALLBACK, 0,                  "MODE\n " R_LINK_COLOR "%s",      menu_band_sel_acb },
#ifdef __DIGIT_SEPARATOR__
  { MT_ADV_CALLBACK, VNA_MODE_SEPARATOR, "SEPARATOR\n " R_LINK_COLOR "%s", menu_vna_mode_acb },
#endif
#ifdef __USB_UID__
  { MT_ADV_CALLBACK, VNA_MODE_USB_UID,   "USB DEVICE\nUID",                menu_vna_mode_acb},
#endif
#if defined(__SD_CARD_LOAD__) && !defined(__SD_FILE_BROWSER__)
  { MT_CALLBACK, MENU_CONFIG_LOAD, "LOAD\nCONFIG.INI", menu_config_cb },
#endif
#ifndef H4_GRID_MENU
  { MT_SUBMENU, 0, "CLEAR CONFIG", menu_clear },
#endif
#ifdef H4_GRID_MENU
  // One level higher so every confirmation fits the original five-level stack.
  { MT_SUBMENU, 0, "Reset", menu_clear },
#endif
  { MT_NEXT, 0, NULL, menu_back } // next-> menu_back
};

static const menuitem_t menu_screen[] = {
  { MT_CALLBACK, MENU_CONFIG_TOUCH_CAL, "Touch calibration", menu_config_cb },
  { MT_CALLBACK, MENU_CONFIG_TOUCH_TEST, "Touch test", menu_config_cb },
#ifdef __LCD_BRIGHTNESS__
  { MT_ADV_CALLBACK, 0, "Brightness\n " R_LINK_COLOR "%d%%%%", menu_brightness_acb },
#endif
#ifdef __FLIP_DISPLAY__
  { MT_ADV_CALLBACK, VNA_MODE_FLIP_DISPLAY, "Flip display", menu_vna_mode_acb },
#endif
  { MT_NEXT, 0, NULL, menu_back }
};

const menuitem_t menu_config[] = {
  { MT_CALLBACK, MENU_CONFIG_SAVE, "Save config", menu_config_cb },
  { MT_SUBMENU, 0, "Screen", menu_screen },
#ifdef H4_GRID_MENU
  { MT_SUBMENU, 0, "Sweep", menu_grid_sweep },
  { MT_CALLBACK, 0, "Theme", menu_theme_open_cb },
#endif
#ifdef __USE_RTC__
  { MT_SUBMENU, 0, "Date/time", menu_rtc },
#endif
#ifdef __USE_SERIAL_CONSOLE__
  { MT_SUBMENU, 0, "Connection", menu_connection },
#endif
  { MT_CALLBACK, MENU_CONFIG_VERSION, "Version", menu_config_cb },
  { MT_SUBMENU, 0, "Expert settings", menu_device },
#ifdef __DFU_SOFTWARE_MODE__
  { MT_SUBMENU, 0, "Firmware", menu_dfu },
#endif
  { MT_NEXT, 0, NULL, menu_back }
};

#ifdef H4_GRID_MENU
// Keep the measurement callbacks and calibration data layout unchanged.
static UI_FUNCTION_CALLBACK(menu_grid_exit_cb) {
  (void)data;
  ui_mode_normal();
}
#endif

#ifdef H4_GRID_MENU
#include "breeze_response.h"
// Measurement presets are UI state only. The native sweep, calibration,
// transform and trace APIs are the only paths into the acquisition engine.
static H4_UI_CCM_INIT h4_mode_id mode_active=H4_MODE_NONE;
static H4_UI_CCM_INIT h4_mode_id mode_last_breeze=H4_MODE_NONE;
static const menuitem_t menu_swr[], menu_response[], menu_mode_actions[], menu_mode_cable_actions[], menu_mode_loss_actions[], menu_mode_tdr_actions[], menu_profi[];
extern const menuitem_t menu_top[];
static const char * const mode_names[H4_MODE_COUNT]={
  "Frequency response", "Antenna SWR", "Cable Loss", "Antenna Smith", "Antenna analysis",
  "Multi Band SWR", "Cable Analysis", "Cable TDR", "Components", "Profi"
};
#define H4_VIEW_FLAGS (DOMAIN_MODE|TD_FUNC|TD_WINDOW|TD_MARKER_TRACK|TD_MARKER_DELTA|TD_CENTER_SPAN)
_Static_assert(TRACES_MAX==4 && MARKERS_MAX==8, "H4 mode profile dimensions");

#ifdef __S11_CABLE_MEASURE__
extern float real_cable_len;
#endif
static bool mode_valid_range(h4_mode_id id,h4_range_t r) {
  return r.start>=FREQUENCY_MIN && r.stop<=FREQUENCY_MAX &&
         (r.start<r.stop || (id==H4_MODE_PROFI && r.start==r.stop));
}
// Do not mistake a partially collected or modified RAM calibration for a saved slot.
static uint8_t mode_cal_slot(void) {
  if (missing_slot) return missing_slot-1;
  return cal_slot_matches()?(uint8_t)lastsaveid:H4_PROFILE_NO_CAL;
}
static h4_mode_range mode_current_range(h4_mode_id id) {
  h4_mode_range r; h4_mode_defaults(&r);
  r.range=(h4_range_t){get_sweep_frequency(ST_START),get_sweep_frequency(ST_STOP)};
  r.points=sweep_points; r.vf=velocity_factor;
  if (id==H4_MODE_PROFI) r.bandwidth=config._bandwidth;
  r.expansion=h4_mode_default_expansion(id); r.show_bands=id==H4_MODE_PROFI?true:band_visibility.applied; r.manual=true;
  r.valid=mode_valid_range(id,r.range);
  if (id==H4_MODE_PROFI) r.power=current_props._power;
  r.cal_slot=mode_cal_slot();
  r.cal_options=((cal_status&CALSTAT_APPLY) && r.cal_slot!=H4_PROFILE_NO_CAL?H4_PROFILE_CAL_APPLY:0)|
                ((id==H4_MODE_PROFI && (cal_status&CALSTAT_ENHANCED_RESPONSE))?H4_PROFILE_CAL_ENH:0);
  if (missing_slot && id==H4_MODE_PROFI)
    r.cal_options|=h4_mode_range_for(id)->cal_options&H4_PROFILE_CAL_APPLY;
  r.step=var_freq; r.delay[0]=electrical_delayS11; r.delay[1]=electrical_delayS21;
  r.delay_step=current_props._var_delay; r.offset=s21_offset;
  r.portz=current_props._portz; r.load_r=current_props._cal_load_r; r.measure_r=config._measure_r;
#ifdef __S11_CABLE_MEASURE__
  r.cable_len=real_cable_len;
#endif
  r.running=(sweep_mode&SWEEP_ENABLE)!=0; r.lever=config._lever_mode;
  r.display_options=(VNA_MODE(VNA_MODE_SEARCH)?H4_PROFILE_SEARCH:0)|
    (VNA_MODE(VNA_MODE_SHOW_GRID)?H4_PROFILE_GRID:0)|(VNA_MODE(VNA_MODE_DOT_GRID)?H4_PROFILE_DOT_GRID:0);
#ifdef __USE_SMOOTH__
  r.smooth=get_smooth_factor();
  if (VNA_MODE(VNA_MODE_SMOOTH)) r.display_options|=H4_PROFILE_SMOOTH;
#endif
  if (id==H4_MODE_SWR || id==H4_MODE_MULTI) {
    r.swr_scale=h4_swr_settings[0];r.swr_limit=h4_swr_settings[1];
  } else if (id==H4_MODE_RESPONSE || id==H4_MODE_ANTENNA_ANALYSIS || id==H4_MODE_CABLE || id==H4_MODE_CABLE_LOSS || id==H4_MODE_TDR) {
    const h4_mode_range *saved=h4_mode_range_for(id);
    r.swr_scale=saved->swr_scale; r.swr_limit=saved->swr_limit;
    if(id==H4_MODE_TDR)r.cable_len=saved->cable_len; // display range, not measured cable length
  }
  if (id==H4_MODE_CABLE || id==H4_MODE_CABLE_LOSS || id==H4_MODE_TDR) {
    r.expansion=h4_mode_range_for(id)->expansion; // VF fractional digit, not band expansion
  } else if (id!=H4_MODE_PROFI && band_matches_plot()) {
    r.mask=band_last_mask; r.expansion=band_last_expansion;
    r.manual=band_last_manual;
  }
  return r;
}
static void mode_save(void) {
  h4_mode_range *r=h4_mode_range_for(mode_active);
  h4_mode_view *v=h4_mode_view_for(mode_active);
  if (!r || !v) return;
  h4_mode_range now=mode_current_range(mode_active);
  if (!now.valid) return;
  *r=now;
  for (int i=0;i<TRACES_MAX;++i) {
    v->tr[i]=(h4_mode_trace){trace[i].enabled,trace[i].type,trace[i].channel,trace[i].smith_format,
                             trace[i].scale,trace[i].refpos};
  }
  for (int i=0;i<MARKERS_MAX;++i)
    v->mk[i]=(h4_mode_marker){markers[i].frequency,markers[i].index,markers[i].enabled};
  v->flags=props_mode&H4_VIEW_FLAGS;
  v->active_trace=current_trace; v->marker_active_idx=active_marker; v->marker_previous_idx=previous_marker;
  // Dedicated modes own this otherwise-unused selector; never run native analysis.
  if (mode_active!=H4_MODE_RESPONSE && mode_active!=H4_MODE_ANTENNA_ANALYSIS) v->measure=current_props._measure;
  v->valid=true;
}
static h4_mode_range mode_target_range(h4_mode_id id) {
  h4_mode_range *saved=h4_mode_range_for(id);
  if (saved && saved->valid && mode_valid_range(id,saved->range)) return *saved;
  h4_mode_range r; h4_mode_defaults(&r);
  r.points=id==H4_MODE_PROFI?POINTS_COUNT_DEFAULT:breeze_sweep_read(config._reserved).points;
  r.bandwidth=BANDWIDTH_1000;
  r.expansion=h4_mode_default_expansion(id);
  r.range=(h4_range_t){14000000u,14350000u};
  h4_mode_group g=h4_mode_group_for(id);
  // New modes start from independent defaults, never the previous mode.
  if (id==H4_MODE_PROFI) r.range=(h4_range_t){50000u,900000000u};
  else if (g==H4_GROUP_RESPONSE || g==H4_GROUP_ANTENNA) {
    uint32_t mask=0;
    for (unsigned i=0;i<band_count;++i) if (!strcmp(band_table[i].name,"20m")) {
      mask=UINT32_C(1)<<i; break;
    }
    if (mask && h4_band_range(band_table,band_count,mask,r.expansion,FREQUENCY_MIN,FREQUENCY_MAX,&r.range)) {
      r.mask=mask; r.manual=false;
    }
  } else if (g==H4_GROUP_CABLE) {
    r.range=(h4_range_t){100000u,100000000u};
    if (id==H4_MODE_CABLE || id==H4_MODE_CABLE_LOSS) {r.vf=66; r.show_bands=false;}
    if (id==H4_MODE_TDR) {r.vf=69;r.expansion=5;r.show_bands=false;r.points=201;r.cable_len=20;r.swr_scale=1;}
  }
  r.valid=true;
  return r;
}
// Select a shared calibration without recalling that slot's sweep/trace settings.
// A missing, unsaved or incompatible calibration never leaks across modes.
static void mode_restore_cal(const h4_mode_range *r,bool native) {
  ui_calibration_source_clear();
  cal_status=(r->cal_options&H4_PROFILE_CAL_ENH)?CALSTAT_ENHANCED_RESPONSE:0;
  lastsaveid=NO_SAVE_SLOT;
  if (r->cal_slot<SAVEAREA_MAX && !caldata_recall_only(r->cal_slot)) {
    uint16_t status=cal_status;
    cal_status&=~(CALSTAT_APPLY|CALSTAT_INTERPOLATED);
    const unsigned terms=CALSTAT_ES|CALSTAT_ER|CALSTAT_ET;
    const unsigned full=terms|CALSTAT_ED|CALSTAT_EX;
    // Breeze has no manual Apply toggle. A previously incompatible selected
    // slot must become active again when range and global power match.
    // Keep Profi's independent native Apply preference unchanged.
    bool apply=native?((r->cal_options&H4_PROFILE_CAL_APPLY) &&
                      ((status&CALSTAT_APPLY)||(status&terms)==terms)):
                     (status&full)==full;
    if (apply && r->power==cal_power &&
        r->range.start>=cal_frequency0 && r->range.stop<=cal_frequency1)
      cal_status|=CALSTAT_APPLY;
  } else {
    if (r->cal_slot<SAVEAREA_MAX) missing_slot=r->cal_slot+1;
    memset(cal_data,0,sizeof(cal_data));
    cal_frequency0=r->range.start;cal_frequency1=r->range.stop;
    cal_sweep_points=r->points;cal_power=r->power;current_props._cal_load_r=r->load_r;
  }
}
static uint16_t mode_config_mask(void) {
  return (1u<<VNA_MODE_SEARCH)|(1u<<VNA_MODE_SHOW_GRID)|(1u<<VNA_MODE_DOT_GRID)
#ifdef __USE_SMOOTH__
    |(1u<<VNA_MODE_SMOOTH)
#endif
    ;
}
static uint16_t mode_config_bits(const h4_mode_range *r) {
  uint16_t bits=(r->display_options&H4_PROFILE_SEARCH?1u<<VNA_MODE_SEARCH:0)|
    (r->display_options&H4_PROFILE_GRID?1u<<VNA_MODE_SHOW_GRID:0)|
    (r->display_options&H4_PROFILE_DOT_GRID?1u<<VNA_MODE_DOT_GRID:0);
#ifdef __USE_SMOOTH__
  if (r->display_options&H4_PROFILE_SMOOTH) bits|=1u<<VNA_MODE_SMOOTH;
#endif
  return bits;
}
// Global settings are shared, but CONFIG must not persist Breeze measurement options.
void ui_native_config_for_save(config_t *saved) {
  if (profi_active) return;
  const h4_mode_range *r=h4_mode_range_for(H4_MODE_PROFI);
  if (!r->valid) return;
  saved->_bandwidth=r->bandwidth;
  saved->_lever_mode=r->lever;
  saved->_measure_r=r->measure_r;
  saved->_vna_mode=(saved->_vna_mode&~mode_config_mask())|mode_config_bits(r);
#ifdef __USE_BACKUP__
  update_backup_global_data(mode_config_mask());
#endif
}
static void mode_restore_options(const h4_mode_range *r) {
#ifdef __USE_SMOOTH__
  set_smooth_factor(r->smooth);
#endif
  config._vna_mode=(config._vna_mode&~mode_config_mask())|mode_config_bits(r);
  var_freq=r->step; set_electrical_delay(0,r->delay[0]);set_electrical_delay(1,r->delay[1]);
  current_props._var_delay=r->delay_step; set_s21_offset(r->offset);
  current_props._portz=r->portz; config._measure_r=r->measure_r; velocity_factor=r->vf;
#ifdef __S11_CABLE_MEASURE__
  real_cable_len=r->cable_len;
#endif
  set_power(r->power); set_bandwidth(r->bandwidth);
  if (r->running) sweep_mode|=SWEEP_ENABLE; else sweep_mode&=~SWEEP_ENABLE;
}
static void mode_trace_default(h4_mode_view *v, unsigned i, unsigned type, unsigned channel) {
  v->tr[i]=(h4_mode_trace){1,type,channel,channel?MS_LOG:MS_RX,
                         trace_info_list[type].scale_unit,trace_info_list[type].refpos};
}
static void mode_default_view(h4_mode_id id, h4_mode_view *v) {
  memset(v,0,sizeof(*v));
  v->active_trace=0; v->marker_active_idx=0; v->marker_previous_idx=MARKER_INVALID;
  v->mk[0].enabled=1; v->mk[0].index=sweep_points/2;
  switch(id) {
    case H4_MODE_PROFI:
      mode_trace_default(v,0,TRC_LOGMAG,0); mode_trace_default(v,1,TRC_LOGMAG,1);
      mode_trace_default(v,2,TRC_SMITH,0); mode_trace_default(v,3,TRC_PHASE,1); break;
    case H4_MODE_RESPONSE:
      mode_trace_default(v,0,TRC_LOGMAG,1); mode_trace_default(v,1,TRC_SWR,0);
      v->measure=MEASURE_NONE; break; // independent filter analysis, not native MEASURE_FILTER
    case H4_MODE_SWR: case H4_MODE_MULTI:
      mode_trace_default(v,0,TRC_SWR,0);
      break;
    case H4_MODE_CABLE_LOSS:
      mode_trace_default(v,0,TRC_LOGMAG,0);v->measure=MEASURE_NONE;break;
    case H4_MODE_SMITH:
      mode_trace_default(v,0,TRC_SMITH,0); break;
    case H4_MODE_ANTENNA_ANALYSIS:
      mode_trace_default(v,0,TRC_R,0); mode_trace_default(v,1,TRC_X,0);
      v->measure=H4_ANT_ANALYSIS_BOTH; break; // dedicated analysis; never native resonance search
    case H4_MODE_CABLE:
      mode_trace_default(v,0,TRC_LOGMAG,0); v->measure=MEASURE_NONE; break;
    case H4_MODE_TDR:
      mode_trace_default(v,0,TRC_LINEAR,0);
      v->measure=MEASURE_NONE; break; // independent signed low-pass TDR
    case H4_MODE_COMPONENTS:
      mode_trace_default(v,0,TRC_Ls,0); mode_trace_default(v,1,TRC_Cs,0);
      mode_trace_default(v,2,TRC_Q,0); break;
    default: break;
  }
  v->valid=true;
}
// Antenna Analysis uses the existing trace descriptors, not extra profile bytes.
// TRC_ZPHASE is impedance phase, not the phase of the reflection coefficient.
static unsigned antenna_graph(void) {
  switch (trace[0].type) {
    case TRC_SWR: return 1;
    case TRC_Z: return 2;
    case TRC_SMITH: return 3;
    default: return 0;
  }
}
static void antenna_set_graph(unsigned graph) {
  static const uint8_t first[]={TRC_R,TRC_SWR,TRC_Z,TRC_SMITH};
  static const uint8_t second[]={TRC_X,TRC_X,TRC_ZPHASE,TRC_X};
  if (graph>=sizeof(first)) graph=0;
  set_trace_type(0,first[graph],0);
  set_trace_type(1,second[graph],0);
  set_trace_enable(2,false); set_trace_enable(3,false);
  set_trace_enable(0,true); set_trace_enable(1,graph!=3);
  set_active_trace(0);
}
static unsigned mode_marker_index(const h4_mode_marker *m, bool time) {
  if (time || !m->frequency) return m->index<sweep_points?(unsigned)m->index:(unsigned)sweep_points-1;
  freq_t a=get_sweep_frequency(ST_START), b=get_sweep_frequency(ST_STOP);
  if (m->frequency<=a || a==b) return 0;
  if (m->frequency>=b) return sweep_points-1;
  return (unsigned)(((uint64_t)(m->frequency-a)*(sweep_points-1)+(b-a)/2)/(b-a));
}
static void mode_restore_view(h4_mode_id id) {
  h4_mode_view *v=h4_mode_view_for(id);
  if (!v->valid) mode_default_view(id,v);
  props_mode=(props_mode&~H4_VIEW_FLAGS)|v->flags;
  // Disable unused traces first, then use the existing setters for every enabled trace.
  for (int i=0;i<TRACES_MAX;++i) if (!v->tr[i].enabled) {
    h4_mode_trace *t=&v->tr[i];
    // Restore disabled trace configuration too, without inheriting the last mode.
    set_trace_type(i,t->type,t->channel); trace[i].smith_format=t->smith;
    set_trace_scale(i,t->scale>0?t->scale:trace_info_list[t->type].scale_unit);
    set_trace_refpos(i,t->refpos); set_trace_enable(i,false);
  }
  for (int i=0;i<TRACES_MAX;++i) if (v->tr[i].enabled) {
    h4_mode_trace *t=&v->tr[i];
    set_trace_type(i,t->type,t->channel); trace[i].smith_format=t->smith;
    set_trace_scale(i,t->scale); set_trace_refpos(i,t->refpos); set_trace_enable(i,true);
  }
  if (v->active_trace>=0 && v->active_trace<TRACES_MAX && trace[v->active_trace].enabled)
    set_active_trace(v->active_trace);
  else current_trace=TRACE_INVALID;
  for (int i=0;i<MARKERS_MAX;++i) {
    markers[i].enabled=v->mk[i].enabled;
    set_marker_index(i,mode_marker_index(&v->mk[i],(v->flags&DOMAIN_TIME)!=0));
  }
  active_marker=v->marker_active_idx; previous_marker=v->marker_previous_idx;
  if (id==H4_MODE_ANTENNA_ANALYSIS) antenna_set_graph(antenna_graph());
  plot_set_measure_mode(id==H4_MODE_RESPONSE || id==H4_MODE_ANTENNA_ANALYSIS || id==H4_MODE_CABLE || id==H4_MODE_CABLE_LOSS || id==H4_MODE_TDR?MEASURE_NONE:v->measure);
  select_lever_mode(h4_mode_range_for(id)->lever);
  request_to_redraw(REDRAW_ALL|REDRAW_PLOT|REDRAW_MARKER|REDRAW_BACKUP);
}
// Dedicated renderers and the Antenna Analysis setup (0046).
static bool mode_available(h4_mode_id id) {
  return id==H4_MODE_SWR || id==H4_MODE_MULTI || id==H4_MODE_RESPONSE || id==H4_MODE_ANTENNA_ANALYSIS || id==H4_MODE_CABLE || id==H4_MODE_CABLE_LOSS || id==H4_MODE_TDR;
}
static bool mode_apply(h4_mode_id id) {
  if (!mode_available(id) && id!=H4_MODE_PROFI) return false;
  h4_mode_range r=mode_target_range(id);
  if (id!=H4_MODE_PROFI) {
    breeze_sweep_settings g=breeze_sweep_read(config._reserved);
    r.bandwidth=g.bandwidth;r.power=g.power;
    r.cal_options=(r.cal_options&~H4_PROFILE_CAL_ENH)|(g.enhanced?H4_PROFILE_CAL_ENH:0);
  }
  if (r.cal_slot>=SAVEAREA_MAX) r.cal_slot=H4_PROFILE_NO_CAL;
  mode_restore_cal(&r,id==H4_MODE_PROFI);
  mode_restore_options(&r);
  // Rebuild the native sweep with the target profile (including Profi CW).
  if (r.range.start==r.range.stop) set_sweep_frequency(ST_CW,r.range.start);
  else set_sweep_range(r.range.start,r.range.stop);
  if (r.points!=sweep_points) set_sweep_points(r.points);
  band_last=r.range; band_last_mask=r.mask; band_last_expansion=(id==H4_MODE_CABLE || id==H4_MODE_CABLE_LOSS || id==H4_MODE_TDR)?0:r.expansion;
  band_last_manual=r.manual; band_applied=id!=H4_MODE_PROFI;
  band_visibility.applied=band_visibility.draft=r.show_bands;
  if (id!=H4_MODE_PROFI) {r.bandwidth=0;r.power=H4_PROFILE_POWER_AUTO;r.cal_options&=~H4_PROFILE_CAL_ENH;}
  *h4_mode_range_for(id)=r;
  if (id==H4_MODE_SWR || id==H4_MODE_MULTI) {
    h4_swr_settings[0]=r.swr_scale; h4_swr_settings[1]=r.swr_limit;
  }
  mode_restore_view(id); mode_active=id;
  if (id!=H4_MODE_PROFI && lastsaveid<SAVEAREA_MAX) breeze_cal_sync(true);
  if (mode_available(id)) props_mode&=~(TD_MARKER_TRACK|DOMAIN_MODE);
  sweep_mode|=SWEEP_ONCE;
  return true;
}
static void mode_open_actions(void) {
  if (!mode_available(mode_active)) return;
  plot_cache_set_native(false);
#ifdef BREEZE_ADAPTIVE_SD
  if(mode_active==H4_MODE_CABLE || mode_active==H4_MODE_TDR)
    cable_sd_header=2;
#endif
  // Always keep mode actions one level below the launcher: original menu
  // stack size remains unchanged, even for nested Display and Band menus.
  menu_current_level=0;
  menu_set_submenu(menu_top);
  menu_push_submenu((mode_active==H4_MODE_SWR || mode_active==H4_MODE_MULTI)?menu_swr:
                    (mode_active==H4_MODE_RESPONSE || mode_active==H4_MODE_ANTENNA_ANALYSIS)?menu_response:
                    mode_active==H4_MODE_CABLE?menu_mode_cable_actions:
                    mode_active==H4_MODE_CABLE_LOSS?menu_mode_loss_actions:
                    mode_active==H4_MODE_TDR?menu_mode_tdr_actions:menu_mode_actions);
}
static UI_FUNCTION_CALLBACK(menu_mode_open_cb) {
  h4_mode_id id=(h4_mode_id)data;
  if (!mode_available(id)) return;
  if (mode_active!=id || missing_slot) {
    mode_disk_save(false);
    if (!mode_apply(id)) return;
  }
  breeze_cal_sync(lastsaveid<SAVEAREA_MAX || cal_source_name[0]);
  props_mode&=~TD_MARKER_TRACK;
  sweep_mode|=SWEEP_ONCE;
  mode_open_actions();
}
static UI_FUNCTION_CALLBACK(menu_settings_open_cb) {
  (void)data;
  settings_session=true;
  menu_push_submenu(menu_config);
}
static UI_FUNCTION_CALLBACK(menu_profi_open_cb) {
  (void)data;
  mode_disk_save(false);
  mode_last_breeze=mode_available(mode_active)?mode_active:H4_MODE_NONE;
  mode_apply(H4_MODE_PROFI);
  profi_active=true;
  settings_session=false;
  menu_current_level=0;
  menu_set_submenu(menu_profi);
  ui_mode_normal();
  sweep_mode|=SWEEP_ONCE;
}
static UI_FUNCTION_CALLBACK(menu_profi_back_cb) {
  (void)data;
#ifdef __USE_BACKUP__
  // Flush the actual native state before restoring any Breeze parameters.
  update_backup_data();
#endif
  mode_save();
  profi_active=false;
  mode_active=H4_MODE_NONE;
  breeze_show_launcher();
  if (mode_available(mode_last_breeze)) mode_apply(mode_last_breeze);
  else breeze_apply_global_sweep();
  menu_invalidate_display();
}
// UI-only limits in tenths. A zero ceiling selects automatic scaling.
static const uint8_t tune_scales[]={0,20,30,50,100};
static const uint8_t tune_limits[]={20,25,30,15};
_Static_assert(sizeof(tune_scales)==H4_SWR_SCALE_COUNT && sizeof(tune_limits)==H4_SWR_LIMIT_COUNT, "SWR profile indices");
#define tune_scale h4_swr_settings[0]
#define tune_limit h4_swr_settings[1]
// Profile point count is independent of Setup's calibration point count.
static UI_FUNCTION_ADV_CALLBACK(profile_points_acb) {
  (void)data;
  if (b) {plot_printf(b->label,sizeof(b->label),"Sweep Points\n%u",(unsigned)sweep_points);return;}
  unsigned i=0;
  while (i<POINTS_SET_COUNT && point_counts_set[i]<=sweep_points) ++i;
  set_sweep_points(point_counts_set[i==POINTS_SET_COUNT?0:i]);
  h4_mode_range_for(mode_active)->points=sweep_points;
}
static UI_FUNCTION_ADV_CALLBACK(tune_setting) {
  uint8_t *idx=data?&tune_limit:&tune_scale;
  if (!b) {
    *idx=(*idx+1)%(data?sizeof(tune_limits):sizeof(tune_scales));
    return;
  }
  unsigned v=data?tune_limits[*idx]:tune_scales[*idx];
  if (!v) strcpy(b->label,"SWR scale\nAuto");
  else plot_printf(b->label,sizeof(b->label),data?"SWR limit\n%u.%u":"SWR scale\n1.0 - %u.%u",v/10,v%10);
}
static UI_FUNCTION_CALLBACK(menu_swr_plot_cb) {
  // Persist the configured aggregate range before Tune or cyclic sweeps.
  mode_disk_save(true);
  tune_open(data);
}
static const menuitem_t menu_swr[]={
  {MT_ADV_CALLBACK,0,"Bands / range",menu_band_open_cb},
  {MT_ADV_CALLBACK,0,"SWR scale",tune_setting},
  {MT_ADV_CALLBACK,1,"SWR limit",tune_setting},
  {MT_ADV_CALLBACK,0,"Sweep Points",profile_points_acb},
  {MT_SUBMENU,0,"Calibration",menu_cal},
  {MT_CALLBACK,0,"Back",menu_back_cb},
  {MT_CALLBACK,0,"Plot",menu_swr_plot_cb},
  {MT_NEXT,0,NULL,NULL}
};
static const menuitem_t menu_mode_actions[]={
  {MT_ADV_CALLBACK,0,"Bands / range",menu_band_open_cb},
  {MT_SUBMENU,0,"Markers",menu_marker},
  {MT_SUBMENU,0,"Display",menu_display},
  {MT_SUBMENU,0,"Calibration",menu_cal},
  {MT_CALLBACK,0,"Plot",menu_grid_exit_cb},
  {MT_NEXT,0,NULL,menu_back}
};
// Only the dedicated response renderer reads these selections. Existing
// trace descriptors persist the graph; the dormant Response measure byte
// persists its filter selector without growing the record or touching Profi.
static unsigned response_graph(void) {
  if (!trace[1].enabled) return BR_GRAPH_S21_ONLY;
  return trace[1].type==TRC_PHASE && trace[1].channel==1?BR_GRAPH_S21_PHASE:
         trace[1].type==TRC_LOGMAG && trace[1].channel==0?BR_GRAPH_S21_S11:BR_GRAPH_S21_SWR;
}
static const char *const response_second_names[]={"S11 SWR","S11 LogMag","S21 Phase",""};
// A single geometry and table for both dedicated two-trace setups.
static const char *const antenna_graph_names[]={"R + X","SWR + X","|Z| + Phase","Smith chart"};
static const char *const antenna_analysis_names[]={"OFF","Resonance","Min SWR","RES + MIN"};
static unsigned antenna_analysis(void) {
  unsigned a=h4_mode_view_for(H4_MODE_ANTENNA_ANALYSIS)->measure;
  return a<H4_ANT_ANALYSIS_COUNT?a:H4_ANT_ANALYSIS_OFF;
}
static UI_FUNCTION_ADV_CALLBACK(response_graph_acb) {
  (void)data;
  if (mode_active==H4_MODE_ANTENNA_ANALYSIS) {
    unsigned g=antenna_graph();
    if (b) plot_printf(b->label,sizeof(b->label),"Graph\n%s",antenna_graph_names[g]);
    else antenna_set_graph((g+1)%4);
    return;
  }
  unsigned g=response_graph();
  if (b && g==BR_GRAPH_S21_ONLY) {strcpy(b->label,"Graph\nS21 LogMag");return;}
  if (b) {plot_printf(b->label,sizeof(b->label),"Graph\nS21 LogMag +\n%s",response_second_names[g]);return;}
  g=(g+1)%BR_GRAPH_COUNT;
  if (g==BR_GRAPH_S21_ONLY) {set_trace_enable(1,false);return;}
  set_trace_type(1,g==BR_GRAPH_S21_SWR?TRC_SWR:g==BR_GRAPH_S21_S11?TRC_LOGMAG:TRC_PHASE,g==BR_GRAPH_S21_PHASE);
  set_trace_enable(1,true);
}
static UI_FUNCTION_ADV_CALLBACK(response_analysis_acb) {
  (void)data;
  if (mode_active==H4_MODE_ANTENNA_ANALYSIS) {
    if (antenna_graph()==3) {
      if(b) strcpy(b->label,"Analysis"); // visible, disabled in Smith
      return;
    }
    unsigned a=antenna_analysis();
    if (b) plot_printf(b->label,sizeof(b->label),"Analysis\n%s",antenna_analysis_names[a]);
    else h4_mode_view_for(H4_MODE_ANTENNA_ANALYSIS)->measure=(a+1)%H4_ANT_ANALYSIS_COUNT;
    return;
  }
  static const char *const names[]={"OFF","BPF","LPF","HPF","BSF"};
  h4_mode_view *v=h4_mode_view_for(H4_MODE_RESPONSE);
  unsigned a=v->measure<BR_ANALYSIS_COUNT?v->measure:BR_ANALYSIS_OFF;
  if (b) {plot_printf(b->label,sizeof(b->label),"Filter analysis\n%s",names[a]);return;}
  v->measure=(a+1)%BR_ANALYSIS_COUNT;
}
static UI_FUNCTION_CALLBACK(response_plot_cb) {
  (void)data;
  if(reflection_only() && !breeze_osl()) cal_status&=~CALSTAT_APPLY;
  mode_disk_save(true);
  if (mode_active==H4_MODE_RESPONSE || mode_active==H4_MODE_ANTENNA_ANALYSIS || mode_active==H4_MODE_CABLE_LOSS) response_open();
}
static const menuitem_t menu_response[]={
  {MT_ADV_CALLBACK,0,"Bands / range",menu_band_open_cb},
  {MT_ADV_CALLBACK,0,"Graph",response_graph_acb},
  {MT_ADV_CALLBACK,0,"Filter analysis",response_analysis_acb},
  {MT_ADV_CALLBACK,0,"Sweep Points",profile_points_acb},
  {MT_SUBMENU,0,"Calibration",menu_cal},
  {MT_CALLBACK,0,"Back",menu_back_cb},
  {MT_CALLBACK,0,"Plot",response_plot_cb},
  {MT_NEXT,0,NULL,NULL}
};
// Keep Cable Analysis setup at the same stack depth as the other modes.
// Cable-specific selectors reuse the dormant profile's scale/limit bytes.
static const menuitem_t menu_mode_cable[];
static UI_FUNCTION_ADV_CALLBACK(cable_selector_acb) {
  h4_mode_range *r=h4_mode_range_for(H4_MODE_CABLE);
  (void)data;
  if (!b) {r->swr_scale=!r->swr_scale;return;}
  plot_printf(b->label,sizeof(b->label),"Measure\n%s",r->swr_scale?"Velocity factor":"Cable length");
}
static UI_FUNCTION_ADV_CALLBACK(cable_value_acb) {
  (void)data;
  bool known=h4_mode_range_for(H4_MODE_CABLE)->swr_scale!=0;
  if (!b) {menu_keyboard_acb(known?KM_CABLE_LEN:KM_CABLE_VF,NULL);return;}
  if (!known) plot_printf(b->label,sizeof(b->label),"Velocity factor\n%.1f%%",h4_cable_vf_percent(velocity_factor,h4_mode_range_for(H4_MODE_CABLE)));
  else if (real_cable_len>0) plot_printf(b->label,sizeof(b->label),"Known length\n%.4F" S_METRE,real_cable_len);
  else strcpy(b->label,"Known length\nNot set");
}
static UI_FUNCTION_ADV_CALLBACK(cable_range_acb) {
  if (!b) {menu_keyboard_acb(data,NULL);return;}
  plot_printf(b->label,sizeof(b->label),"%s\n%q" S_Hz,data==KM_START?"Start":"Stop",
              get_sweep_frequency(data==KM_START?ST_START:ST_STOP));
}
static const menuitem_t menu_cable_range[]={
  {MT_ADV_CALLBACK,KM_START,"Start",cable_range_acb},
  {MT_ADV_CALLBACK,KM_STOP,"Stop",cable_range_acb},
  {MT_CALLBACK,0,"Back",menu_back_cb},
  {MT_NEXT,0,NULL,NULL}
};
static UI_FUNCTION_CALLBACK(cable_back_cb) {
  (void)data;
  mode_disk_save(true);
  menu_set_submenu(menu_mode_cable);
}
static void cal_bar_error(void);
#define BREEZE_CAL_PROGRESS
#include "cable_calibration_menu.inc"
static UI_FUNCTION_ADV_CALLBACK(cable_measure_acb) {
  (void)data;
  if (!b) {mode_disk_save(true);cable_open();return;}
  strcpy(b->label,"Measure cable\nOPEN / SHORT");
}
static const menuitem_t menu_mode_cable_actions[]={
  {MT_ADV_CALLBACK,0,"Measure",cable_selector_acb},
  {MT_ADV_CALLBACK,0,"Velocity factor",cable_value_acb},
  {MT_CALLBACK,0,"Calibration",cable_cal_open_cb},
  {MT_CALLBACK,0,"Back",cable_back_cb},
  {MT_ADV_CALLBACK,0,"Measure cable",cable_measure_acb},
  {MT_NEXT,0,NULL,NULL}
};
// Cable Loss shares the existing keypads, cable picker and response renderer.
static UI_FUNCTION_ADV_CALLBACK(loss_method_acb) {
  (void)data;h4_mode_range *r=h4_mode_range_for(H4_MODE_CABLE_LOSS);
  if(b){plot_printf(b->label,sizeof(b->label),"Method\n%s",r->swr_limit?"S21 Transmission":"S11 Reflection");return;}
  r->swr_limit=!r->swr_limit;
  breeze_cal_sync(true);
  set_trace_type(0,TRC_LOGMAG,r->swr_limit);set_trace_enable(0,true);
}
static UI_FUNCTION_ADV_CALLBACK(loss_length_acb) {
  h4_mode_range *r=h4_mode_range_for(H4_MODE_CABLE_LOSS);
  if(data==0){
    if(!b){r->swr_scale=(r->swr_scale+1)%3;return;}
    static const char *const names[]={"Not set","Manual","Auto"};
    plot_printf(b->label,sizeof(b->label),"Length mode\n%s",names[r->swr_scale%3]);return;
  }
  if(!b){if(r->swr_scale==data)menu_keyboard_acb(data==H4_LENGTH_MANUAL?KM_CABLE_LEN:KM_CABLE_VF,NULL);return;}
  if(data==H4_LENGTH_MANUAL) {
    if(r->swr_scale==data && real_cable_len>0)plot_printf(b->label,sizeof(b->label),"Cable length\n%.4F" S_METRE,real_cable_len);
    else strcpy(b->label,"Cable length\nNot set");
  } else plot_printf(b->label,sizeof(b->label),"Velocity factor\n%.1f%%",h4_cable_vf_percent(velocity_factor,r));
}
static const menuitem_t menu_loss_length[]={
  {MT_ADV_CALLBACK,0,"Length mode",loss_length_acb},
  {MT_ADV_CALLBACK,H4_LENGTH_MANUAL,"Cable length",loss_length_acb},
  {MT_ADV_CALLBACK,H4_LENGTH_AUTO,"Velocity factor",loss_length_acb},
  {MT_CALLBACK,0,"Back",menu_back_cb},
  {MT_NEXT,0,NULL,NULL}
};
static UI_FUNCTION_ADV_CALLBACK(loss_length_menu_acb) {
  (void)data;
  if(!b){menu_push_submenu(menu_loss_length);return;}
  const h4_mode_range *r=h4_mode_range_for(H4_MODE_CABLE_LOSS);
  if(r->swr_scale==H4_LENGTH_MANUAL && real_cable_len>0)plot_printf(b->label,sizeof(b->label),"Cable length\n%.4F" S_METRE,real_cable_len);
  else plot_printf(b->label,sizeof(b->label),"Cable length\n%s",r->swr_scale==H4_LENGTH_AUTO?"Auto":"Not set");
}
static UI_FUNCTION_ADV_CALLBACK(loss_plot_acb) {
  (void)data;
  if(!b){response_plot_cb(0);return;}
  strcpy(b->label,h4_mode_range_for(H4_MODE_CABLE_LOSS)->swr_limit?"Plot\nCH0 - Cable - CH1":"Plot\nOPEN / SHORT");
}
static const menuitem_t menu_mode_loss_actions[]={
  {MT_SUBMENU,0,"Frequency range",menu_cable_range},
  {MT_ADV_CALLBACK,0,"Method",loss_method_acb},
  {MT_ADV_CALLBACK,0,"Cable length",loss_length_menu_acb},
  {MT_ADV_CALLBACK,0,"Sweep Points",profile_points_acb},
  {MT_SUBMENU,0,"Calibration",menu_cal},
  {MT_CALLBACK,0,"Back",cable_back_cb},
  {MT_ADV_CALLBACK,0,"Plot",loss_plot_acb},
  {MT_NEXT,0,NULL,NULL}
};
static bool loss_menu_disabled(const menuitem_t *m) {
  return (m==&menu_loss_length[1] || m==&menu_loss_length[2]) && m->data!=h4_mode_range_for(H4_MODE_CABLE_LOSS)->swr_scale;
}
// TDR display range and window are independent of all other profiles.
static UI_FUNCTION_ADV_CALLBACK(tdr_range_acb) {
  (void)data;h4_mode_range *r=h4_mode_range_for(H4_MODE_TDR);
  if(b){plot_printf(b->label,sizeof(b->label),"Distance range\n%u m",(unsigned)r->cable_len);return;}
  static const uint8_t ranges[]={5,10,20,50,100,120};
  unsigned i=0;while(i<sizeof(ranges) && r->cable_len!=ranges[i])++i;
  r->cable_len=ranges[(i+1)%sizeof(ranges)];
}
static UI_FUNCTION_ADV_CALLBACK(tdr_vf_acb) {
  (void)data;
  if(!b){menu_keyboard_acb(KM_CABLE_VF,NULL);return;}
  plot_printf(b->label,sizeof(b->label),"Velocity factor\n%.1f%%",h4_cable_vf_percent(velocity_factor,h4_mode_range_for(H4_MODE_TDR)));
}
static UI_FUNCTION_ADV_CALLBACK(tdr_window_acb) {
  (void)data;h4_mode_range *r=h4_mode_range_for(H4_MODE_TDR);
  static const char *const names[]={"Minimum","Normal","Maximum"};
  if(b){plot_printf(b->label,sizeof(b->label),"Window\n%s",names[r->swr_scale%3]);return;}
  r->swr_scale=(r->swr_scale+1)%3;
}
static const menuitem_t menu_mode_tdr_actions[]={
  {MT_ADV_CALLBACK,0,"Distance range",tdr_range_acb},
  {MT_ADV_CALLBACK,0,"Velocity factor",tdr_vf_acb},
  {MT_ADV_CALLBACK,0,"Window",tdr_window_acb},
  {MT_CALLBACK,0,"Calibration",cable_cal_open_cb},
  {MT_CALLBACK,0,"Back",cable_back_cb},
  {MT_CALLBACK,0,"Plot",tdr_open},
  {MT_NEXT,0,NULL,NULL}
};
static const menuitem_t menu_mode_cable[]={
  {MT_CALLBACK,H4_MODE_CABLE,"Cable Analysis\nLength / VF / Z0",menu_mode_open_cb},
  {MT_CALLBACK,H4_MODE_TDR,"Cable TDR\nS11 / Distance",menu_mode_open_cb},
  {MT_CALLBACK,H4_MODE_CABLE_LOSS,"Cable Loss\nS11 / S21",menu_mode_open_cb},
  {MT_CALLBACK,0,"Back",menu_back_cb},
  {MT_NEXT,0,NULL,NULL}
};
// SD-only profiles. Stage in CCM, transfer via DMA-capable spi_buffer.
static H4_UI_CCM_ZERO h4_store_record mode_scratch;
static const h4_store_limits mode_disk_limits={FREQUENCY_MIN,FREQUENCY_MAX,
  SWEEP_POINTS_MIN,SWEEP_POINTS_MAX,H4_VIEW_FLAGS,MAX_TRACE_TYPE,MS_END,MEASURE_END,SAVEAREA_MAX};
static uint32_t mode_band_hash(void) {return h4_store_band_hash(band_table,band_count);}
// Use only the front of spi_buffer, leaving the FatFs objects at its end.
// CCM is not DMA-accessible. No LCD drawing while the filesystem is mounted.
#define MODE_SD_FILE "/Settings/profiles.bin"
#define MODE_SD_TMP "/Settings/profiles.tmp"
#define MODE_SD_BAK "/Settings/profiles.bak"
_Static_assert(sizeof(spi_buffer)>=sizeof(h4_store_record)+3+sizeof(FATFS)+sizeof(FIL),
               "SD profile buffer overlaps FatFs workspace");
static h4_store_record *mode_sd_buffer(void) {
  return (h4_store_record *)(((uintptr_t)spi_buffer+3u)&~(uintptr_t)3u);
}
typedef enum { MODE_SD_OK, MODE_SD_MISSING, MODE_SD_INVALID, MODE_SD_IO } mode_sd_result;
static mode_sd_result mode_sd_read_file(const char *path) {
  FRESULT res=f_open(fs_file,path,FA_OPEN_EXISTING|FA_READ);
  if (res==FR_NO_PATH && f_mkdir("/Settings")==FR_OK) return MODE_SD_MISSING;
  if (res!=FR_OK) return res==FR_NO_FILE?MODE_SD_MISSING:MODE_SD_IO;
  h4_store_record *buf=mode_sd_buffer();
  bool size_ok=f_size(fs_file)==sizeof(*buf);
  UINT n=0;
  if (size_ok) res=f_read(fs_file,buf,sizeof(*buf),&n);
  FRESULT closed=f_close(fs_file);
  if (res!=FR_OK || closed!=FR_OK || (size_ok && n!=sizeof(*buf))) return MODE_SD_IO;
  return size_ok && n==sizeof(*buf) && h4_store_valid(buf,&mode_disk_limits)?MODE_SD_OK:MODE_SD_INVALID;
}
static bool mode_remove(const char *path) {
  FRESULT r=f_unlink(path);
  return r==FR_OK || r==FR_NO_FILE || r==FR_NO_PATH;
}
static mode_sd_result mode_sd_read(void) {
  mode_sd_result state=mode_sd_read_file(MODE_SD_FILE);
  if (state!=MODE_SD_MISSING) return state;
  // Recover a power interruption between the two renames.
  state=mode_sd_read_file(MODE_SD_BAK);
  if (state==MODE_SD_MISSING) return state;
  if (state!=MODE_SD_OK || f_rename(MODE_SD_BAK,MODE_SD_FILE)!=FR_OK) return MODE_SD_IO;
  return MODE_SD_OK;
}
static bool mode_sd_write(const h4_store_record *next,mode_sd_result state) {
  if (state==MODE_SD_IO || !mode_remove(MODE_SD_TMP)) return false;
  h4_store_record *buf=mode_sd_buffer();
  memcpy(buf,next,sizeof(*buf));
  if (f_open(fs_file,MODE_SD_TMP,FA_CREATE_NEW|FA_WRITE)!=FR_OK) return false;
  UINT n=0;
  bool ok=f_write(fs_file,buf,sizeof(*buf),&n)==FR_OK && n==sizeof(*buf);
  if (f_close(fs_file)!=FR_OK) ok=false;
  if (!ok || mode_sd_read_file(MODE_SD_TMP)!=MODE_SD_OK || memcmp(buf,next,sizeof(*buf))) {
    (void)mode_remove(MODE_SD_TMP);
    return false;
  }
  bool replace=state!=MODE_SD_MISSING;
  if (replace && (!mode_remove(MODE_SD_BAK) || f_rename(MODE_SD_FILE,MODE_SD_BAK)!=FR_OK)) return false;
  if (f_rename(MODE_SD_TMP,MODE_SD_FILE)!=FR_OK) {
    if (replace) (void)f_rename(MODE_SD_BAK,MODE_SD_FILE);
    return false;
  }
  return !replace || mode_remove(MODE_SD_BAK);
}
static bool mode_sd_reset(void) {
  if (breeze_usb_storage_active()) return false;
  lcd_bulk_finish();
  bool ok=f_mount(fs_volume,"",1)==FR_OK && mode_remove(MODE_SD_TMP) &&
          mode_remove(MODE_SD_BAK) && mode_remove(MODE_SD_FILE);
  f_mount(NULL,"",0);
  return ok;
}
static void mode_disk_load(void) {
  if (profi_active || breeze_usb_storage_active()) return;
  lcd_bulk_finish();
  bool failed=false;
  if (f_mount(fs_volume,"",1)==FR_OK) {
    mode_sd_result state=mode_sd_read();
    if (state==MODE_SD_OK) {
      (void)h4_store_install(mode_sd_buffer(),mode_band_hash());
      mode_active=H4_MODE_NONE;
    } else if (state==MODE_SD_IO) failed=true;
    else {
      h4_store_pack(&mode_scratch,1,mode_band_hash(),H4_MODE_NONE);
      failed=!h4_store_valid(&mode_scratch,&mode_disk_limits) || !mode_sd_write(&mode_scratch,state);
    }
  }
  f_mount(NULL,"",0);
  if (failed) ui_message_box("SD profile error","Check profiles.bin",1500);
}
static void mode_disk_save(bool force) {
  if(file_view)return;
  mode_save(); // capture live RAM state on every existing mode transition
  mode_disk_write(force);
}
// Explicit in-plot scale Apply writes the already captured base profile;
// do not capture temporary Zoom sweep parameters.
static void mode_disk_write(bool force) {
  if (!force || profi_active || !mode_available(mode_active) || breeze_usb_storage_active()) return;
  lcd_bulk_finish();
  bool ok=false;
  if (f_mount(fs_volume,"",1)==FR_OK) {
    mode_sd_result state=mode_sd_read();
    if (state!=MODE_SD_IO) {
      const h4_store_record *sd=state==MODE_SD_OK?mode_sd_buffer():NULL;
      h4_store_pack(&mode_scratch,sd?sd->sequence+1:1,mode_band_hash(),H4_MODE_NONE);
      ok=h4_store_valid(&mode_scratch,&mode_disk_limits) &&
         (h4_store_same(sd,&mode_scratch) || mode_sd_write(&mode_scratch,state));
    }
  }
  f_mount(NULL,"",0);
  if (!ok) ui_message_box("SD profile error","Check microSD",1500);
}

// The native root uses existing firmware callbacks.
static const menuitem_t menu_profi_cal[]={
  {MT_SUBMENU,0,"CALIBRATE",menu_calop},
  {MT_ADV_CALLBACK,0,"POWER  AUTO",menu_power_sel_acb},
  {MT_SUBMENU,0,"SAVE",menu_save},
  {MT_ADV_CALLBACK,0,"RANGE",menu_cal_range_acb},
  {MT_CALLBACK,0,"RESET",menu_cal_reset_cb},
  {MT_ADV_CALLBACK,0,"APPLY",menu_cal_apply_acb},
  {MT_ADV_CALLBACK,0,"ENHANCED\nRESPONSE",menu_cal_enh_acb},
#ifdef __VNA_Z_RENORMALIZATION__
  {MT_ADV_CALLBACK,KM_CAL_LOAD_R,"STANDARD\nLOAD R " R_LINK_COLOR "%bF" S_OHM,menu_keyboard_acb},
#endif
  {MT_NEXT,0,NULL,menu_back}
};
static const menuitem_t menu_profi[]={
  {MT_SUBMENU,0,"DISPLAY",menu_display},
  {MT_SUBMENU,0,"MARKER",menu_marker},
  {MT_SUBMENU,0,"STIMULUS",menu_stimulus},
  {MT_SUBMENU,0,"CALIBRATE",menu_profi_cal},
  {MT_SUBMENU,0,"RECALL",menu_recall},
  {MT_CALLBACK,0,"MEASURE",menu_measure_cb},
  {MT_SUBMENU,0,"SD CARD",menu_sdcard},
  {MT_CALLBACK,0,S_LARROW " BACK",menu_profi_back_cb},
  {MT_ADV_CALLBACK,0,"%s\nSWEEP",menu_pause_acb},
  {MT_NEXT,0,NULL,NULL}
};
#endif

#ifdef H4_GRID_MENU
static const menuitem_t menu_files[]={
  {MT_CALLBACK,FMT_BMP_FILE,"BMP",menu_sdcard_browse_cb},
  {MT_CALLBACK,FMT_S2P_FILE,"S2P",menu_sdcard_browse_cb},
  {MT_CALLBACK,0,S_LARROW " Back",menu_back_cb},
  {MT_NEXT,0,NULL,NULL}
};
#endif

const menuitem_t menu_top[] = {
#ifdef H4_GRID_MENU
  {MT_CALLBACK,H4_MODE_RESPONSE,"Frequency response",menu_mode_open_cb},
  {MT_CALLBACK,H4_MODE_SWR,"Antenna SWR",menu_mode_open_cb},
  {MT_CALLBACK,H4_MODE_ANTENNA_ANALYSIS,"Antenna analysis",menu_mode_open_cb},
  {MT_CALLBACK,H4_MODE_MULTI,"Multi Band SWR",menu_mode_open_cb},
  {MT_SUBMENU,0,"Cable tools",menu_mode_cable},
  {MT_CALLBACK,H4_MODE_COMPONENTS,"LC Meter",lc_enter},
  {MT_CALLBACK,0,"Settings",menu_settings_open_cb},
  {MT_SUBMENU,0,"Files",menu_files},
  {MT_CALLBACK,0,"Profi",menu_profi_open_cb},
#else
  { MT_SUBMENU, 0, "DISPLAY",   menu_display },
  { MT_SUBMENU, 0, "MARKER",    menu_marker },
  { MT_SUBMENU, 0, "STIMULUS",  menu_stimulus },
  { MT_SUBMENU, 0, "CALIBRATE", menu_cal },
  { MT_SUBMENU, 0, "RECALL",    menu_recall },
#ifdef __VNA_MEASURE_MODULE__
  { MT_CALLBACK,0, "MEASURE",   menu_measure_cb },
#endif
#ifdef __USE_SD_CARD__
  { MT_SUBMENU, 0, "SD CARD",   menu_sdcard },
#endif
  { MT_SUBMENU, 0, "CONFIG",    menu_config },
  { MT_ADV_CALLBACK, 0, "%s\nSWEEP", menu_pause_acb },
#endif
  { MT_NEXT, 0, NULL, NULL } // sentinel
};

#define MENU_STACK_DEPTH_MAX 5
const menuitem_t *menu_stack[MENU_STACK_DEPTH_MAX] = {
  menu_top, NULL, NULL, NULL, NULL
};

static const menuitem_t *menu_next_item(const menuitem_t *m){
  if (m == NULL) return NULL;
  m++; // Next item
#ifdef H4_GRID_MENU
  if (!profi_active && m==&menu_calop[3] && breeze_osl()) m+=2;
  // Breeze skips Done in RAM; the chained Back takes its place.
  if (!profi_active && m==&menu_calop[6]) ++m;
#endif
  return m->type == MT_NEXT ? (menuitem_t *)m->reference : m;
}

static const menuitem_t *current_menu_item(int i) {
  const menuitem_t *m = menu_stack[menu_current_level];
  while (i--) m = menu_next_item(m);
  return m;
}

#ifdef H4_GRID_MENU
static bool band_back_apply(void) {
  if (menu_stack[menu_current_level]!=menu_band_range) return true;
  // Plot shortcut: consume Back here so the caller cannot pop a second level.
  if (band_from_swr_plot) return !tune_band_return();
  return band_commit(false);
}

#endif

static int current_menu_get_count(void) {
  int i = 0;
  const menuitem_t *m = menu_stack[menu_current_level];
  while (m){m = menu_next_item(m); i++;}
  return i;
}

static int get_lines_count(const char *label) {
  int n = 1;
  while (*label)
    if (*label++ == '\n')
      n++;
  return n;
}

#ifdef H4_GRID_MENU
// Session-only focus. Submenus, the browser and LC reuse selection.
static int8_t launcher_focus=1; // Antenna SWR at power-on
#endif

static void ensure_selection(void) {
  int i = current_menu_get_count();
  if (selection < 0)
    selection = -1;
  else if (selection >= i)
    selection = i-1;
  if      (i < MENU_BUTTON_MIN) i = MENU_BUTTON_MIN;
  else if (i >=MENU_BUTTON_MAX) i = MENU_BUTTON_MAX;
  menu_button_height = MENU_BUTTON_HEIGHT(i);
}

static void menu_move_back(bool leave_ui) {
  if (menu_current_level == 0)
    return;
#ifdef H4_GRID_MENU
  if (!profi_active && menu_stack[menu_current_level]==menu_calop) breeze_cal_restore();
#endif
  menu_current_level--;
#ifdef H4_GRID_MENU
  if (!profi_active && menu_current_level==0 && menu_stack[0]==menu_top)
    selection=launcher_focus;
  if (settings_session && menu_current_level==0) {
    settings_session=false;
    leave_ui=false;
  } else if (!profi_active && menu_current_level==0) mode_disk_save(false);
#endif
  ensure_selection();
  if (leave_ui)
    ui_mode_normal();
}

static void menu_set_submenu(const menuitem_t *submenu) {
#ifdef H4_GRID_MENU
  if (submenu==menu_save || submenu==menu_recall) cal_slot_scan(slot_bounds,profi_active,profi_active?NULL:slot_terms);
#endif
  menu_stack[menu_current_level] = submenu;
  ensure_selection();
}

static void menu_push_submenu(const menuitem_t *submenu) {
  if (menu_current_level < MENU_STACK_DEPTH_MAX-1)
    menu_current_level++;
  menu_set_submenu(submenu);
}

/*
static void
menu_move_top(void)
{
  if (menu_current_level == 0)
    return;
  menu_current_level = 0;
  ensure_selection();
}
*/

#ifdef H4_GRID_MENU
static void cal_bar_menu(int item,const menuitem_t *m);
#endif
#ifdef H4_GRID_MENU
static bool launcher_available(int i) {
  return i>=0 && i<9;
}
static bool calibration_disabled(const menuitem_t *m) {
  return (m==&menu_calop[CAL_TYPE_COUNT] && solt_progress!=(breeze_osl()?7u:31u)) ||
         cable_cal_menu_disabled(m);
}
#endif
static void menu_invoke(int item) {
#ifdef H4_GRID_MENU
  if (!profi_active && menu_current_level==0 && menu_stack[0]==menu_top) {
    if (!launcher_available(item)) return;
    launcher_focus=item;
  }
#endif
  const menuitem_t *menu = current_menu_item(item);
  if (menu == NULL) return;
#ifdef H4_GRID_MENU
  if (!profi_active && (cal_pick_disabled(menu) || loss_menu_disabled(menu) || calibration_disabled(menu))) return;
#endif
  switch (menu->type) {
  case MT_CALLBACK:
    if (menu->reference) ((menuaction_cb_t)menu->reference)(menu->data);
    break;

  case MT_ADV_CALLBACK:
#ifdef H4_GRID_MENU
    if (!profi_active) cal_bar_menu(item,menu);
#endif
    if (menu->reference) ((menuaction_acb_t)menu->reference)(menu->data, NULL);
#ifdef H4_GRID_MENU
    if (!profi_active) cal_bar_menu(item,NULL);
#endif
    break;

  case MT_SUBMENU:
    menu_push_submenu((const menuitem_t*)menu->reference);
#ifdef H4_GRID_MENU
    if (!profi_active && menu->reference==menu_calop) {
      solt_progress=0;
      selection=0;
    } else if(!profi_active && menu->reference==menu_files)selection=0;
#endif
    break;
  }
  // Redraw menu after if UI in menu mode
  if (ui_mode == UI_MENU)
    menu_draw(-1);
}

//=====================================================================================================
//                                      UI Menu processing
//=====================================================================================================
static void menu_draw_buttons(const menuitem_t *m, uint32_t mask) {
  int i;
  int y = MENU_BUTTON_Y_OFFSET;
  for (i = 0; i < MENU_BUTTON_MAX && m; i++, m = menu_next_item(m), y+=menu_button_height) {
    if ((mask&(1<<i)) == 0) continue;
    button_t button;
    button.fg = LCD_MENU_TEXT_COLOR;
    button.icon = BUTTON_ICON_NONE;
    // focus only in MENU mode but not in KEYPAD mode
    if (ui_mode == UI_MENU && i == selection){
      button.bg = LCD_MENU_ACTIVE_COLOR;
      button.border = MENU_BUTTON_BORDER|BUTTON_BORDER_FALLING;
    } else{
      button.bg = LCD_MENU_COLOR;
      button.border = MENU_BUTTON_BORDER|BUTTON_BORDER_RISE;
  }
    // Custom button, apply custom settings/label from callback
    const char *text;
    uint16_t text_offs;
    if (m->type == MT_ADV_CALLBACK) {
      button.label[0] = 0;
      if (m->reference) ((menuaction_acb_t)m->reference)(m->data, &button);
      // Apply custom text, from button label and
      if (button.label[0] == 0)
        plot_printf(button.label, sizeof(button.label), m->label, button.p1.u);
      text = button.label;
}
    else
      text = m->label;
    // Draw button
    ui_draw_button(LCD_WIDTH-MENU_BUTTON_WIDTH, y, MENU_BUTTON_WIDTH, menu_button_height, &button);
    // Draw icon if need (and add extra shift for text)
    if (button.icon >= 0) {
      lcd_blitBitmap(LCD_WIDTH-MENU_BUTTON_WIDTH+MENU_BUTTON_BORDER + MENU_ICON_OFFSET, y+(menu_button_height-ICON_HEIGHT)/2, ICON_WIDTH, ICON_HEIGHT, ICON_GET_DATA(button.icon));
      text_offs = LCD_WIDTH-MENU_BUTTON_WIDTH+MENU_BUTTON_BORDER + MENU_ICON_OFFSET + ICON_SIZE;
    } else
      text_offs = LCD_WIDTH-MENU_BUTTON_WIDTH+MENU_BUTTON_BORDER + MENU_TEXT_OFFSET;
    // Draw button text
    int lines = get_lines_count(text);
#if _USE_FONT_ != _USE_SMALL_FONT_
    if (menu_button_height < lines * FONT_GET_HEIGHT + 2) {
      lcd_set_font(FONT_SMALL);
      lcd_drawstring(text_offs, y+(menu_button_height - lines * sFONT_STR_HEIGHT - 1)/2, text);
  }
    else {
      lcd_set_font(FONT_NORMAL);
      lcd_printf(text_offs, y+(menu_button_height - lines * FONT_STR_HEIGHT + (FONT_STR_HEIGHT - FONT_GET_HEIGHT))/2, text);
  }
#else
    lcd_printf(text_offs, y+(menu_button_height - lines * FONT_STR_HEIGHT + (FONT_STR_HEIGHT - FONT_GET_HEIGHT))/2, text);
#endif
  }
  // Erase empty buttons
  if (AREA_HEIGHT_NORMAL + OFFSETY > y) {
    lcd_set_background(LCD_BG_COLOR);
    lcd_fill(LCD_WIDTH-MENU_BUTTON_WIDTH, y, MENU_BUTTON_WIDTH, AREA_HEIGHT_NORMAL + OFFSETY - y);
  }
  lcd_set_font(FONT_NORMAL);
}

#ifdef H4_GRID_MENU
// Full-screen launcher: fixed layout for 480x320, no extra framebuffer.
// Row 0 is reserved for the existing sweep progress indicator.
#include "breeze_theme.h"
static H4_UI_CCM_INIT breeze_theme_t breeze_theme = BREEZE_THEME_DEFAULT;
#define GRID_BG (breeze_theme.menu_background)
#define GRID_HEADER (breeze_theme.header)
#define GRID_TILE (breeze_theme.button)
#define GRID_EXIT (breeze_theme.button_action)
#define GRID_SELECTED (breeze_theme.button_selected)
#define GRID_BORDER (breeze_theme.border)
#define GRID_HIGHLIGHT (breeze_theme.accent)
#define GRID_TEXT (breeze_theme.text)
#define GRID_SECONDARY (breeze_theme.text_secondary)
#define GRID_GREEN (breeze_theme.active)
// Band selection colors are independent of joystick focus.
#define GRID_BAND_SELECTED_BG (breeze_theme.band_selected_bg)
#define GRID_BAND_SELECTED_TEXT (breeze_theme.band_selected_text)
#define GRID_BAND_UNSELECTED_BG (breeze_theme.band_unselected_bg)
#define GRID_BAND_UNSELECTED_TEXT (breeze_theme.band_unselected_text)

static bool menu_is_grid(void) {
  return menu_current_level==0 && menu_stack[0]==menu_top;
}

// Group menus have no applicable measurement calibration.
static bool breeze_header_cal_visible(void) {
  if (settings_session) return false;
#ifdef __SD_FILE_BROWSER__
  if (ui_mode==UI_BROWSER) return false;
#endif
  if (ui_mode!=UI_MENU) return true;
  const menuitem_t *m=menu_stack[menu_current_level];
  return !menu_is_grid() && m!=menu_mode_cable && m!=menu_files;
}

// Shared service screens retain their geometry and bitmap fonts.
// This helper is not used by the native plot, menus, or keypad.
static void breeze_legacy_colors(uint16_t fg, uint16_t bg) {
  if (profi_active) {lcd_set_colors(fg,bg);return;}
  foreground_color=fg==LCD_TRACE_2_COLOR?breeze_theme.accent:breeze_theme.text;
  background_color=bg==LCD_MENU_COLOR?breeze_theme.button:breeze_theme.menu_background;
}
static pixel_t breeze_tile_stripe(uint16_t index) {
  return index==LCD_INTERP_CAL_COLOR?breeze_theme.cal_int:GET_PALTETTE_COLOR(index);
}
static bool breeze_message_draw(const char *header,const char *text) {
  if (profi_active) return false;
  const int x=(LCD_WIDTH-MESSAGE_BOX_WIDTH)/2,y=LCD_HEIGHT/2-40;
  if (header) {
    background_color=breeze_theme.border;
    lcd_fill(x,y,MESSAGE_BOX_WIDTH,60);
    foreground_color=breeze_theme.text; background_color=breeze_theme.button;
    lcd_fill(x+1,y+1,MESSAGE_BOX_WIDTH-2,58);
    lcd_drawstring(x+10,y+5,header);
  }
  if (text) {
    foreground_color=breeze_theme.text; background_color=breeze_theme.menu_background;
    lcd_fill(x+3,y+FONT_STR_HEIGHT+8,MESSAGE_BOX_WIDTH-6,60-FONT_STR_HEIGHT-11);
    lcd_drawstring(x+20,y+FONT_STR_HEIGHT+22,text);
  }
  if (header || text) request_to_redraw(REDRAW_AREA);
  return true;
}
// Shared file browser is also reachable through Breeze calibration. Keep
// native browser positions, but use theme colors only in the Breeze family.
static bool breeze_browser_button(int x,int y,int w,int h,unsigned border,bool focused,bool deleting,bool fill) {
  if (profi_active) return false;
  pixel_t edge=focused?breeze_theme.accent:breeze_theme.border;
  pixel_t bg=deleting?breeze_theme.cal_off:focused?breeze_theme.button_selected:breeze_theme.button;
  if (border) {
    background_color=edge;
    lcd_fill(x,y,w,border);lcd_fill(x,y,border,h);
    lcd_fill(x+w-border,y,border,h);lcd_fill(x,y+h-border,w,border);
  }
  foreground_color=deleting?breeze_theme_marker_ink(bg):breeze_theme.text;
  background_color=bg;
  if (fill) lcd_fill(x+border,y+border,w-2*border,h-2*border);
  return true;
}
static pixel_t breeze_capture_feedback(bool ok) {
  if (profi_active) return ok?RGB565(70,210,110):RGB565(240,55,55);
  return ok?breeze_theme.swr_good:breeze_theme.swr_bad;
}
pixel_t ui_sweep_progress_color(bool clear) {
  if (profi_active) return GET_PALTETTE_COLOR(clear?LCD_GRID_COLOR:LCD_SWEEP_LINE_COLOR);
  return clear?breeze_theme.header:breeze_theme.accent;
}

static uint32_t menu_selection_mask(int index) {
  return (unsigned)index < 32u ? (1u << index) : 0u;
}

static void grid_fill(int x, int y, int w, int h, pixel_t color) {
  background_color = color;
  lcd_fill(x, y, w, h);
}

// Standard Breeze tile: shared by menus and dedicated modal screens.
static void grid_tile_frame(int x,int y,int w,int h,pixel_t bg,bool focused) {
  int border=focused?2:1;
  grid_fill(x,y,w,h,focused?GRID_HIGHLIGHT:GRID_BORDER);
  grid_fill(x+border,y+border,w-2*border,h-2*border,bg);
}

// UI 0.2.1: proportional 4-bit antialiased glyphs, generated offline.
#include "fonts/h4_smooth_generated.h"

static const aa_glyph_t *aa_glyph(const aa_font_t *font, unsigned ch) {
  if (ch < 22 || ch > 126) ch = '?';
  return &font->glyph[ch-22];
}

// RGB565 is byte-swapped in the original LCD driver; blend in native RGB565.
static pixel_t aa_mix(pixel_t fg, pixel_t bg, unsigned a) {
  unsigned f = ((fg & 255u)<<8) | (fg>>8);
  unsigned b = ((bg & 255u)<<8) | (bg>>8);
  unsigned r = (((f>>11)*a + (b>>11)*(15-a) + 7)/15)<<11;
  unsigned g = ((((f>>5)&63)*a + ((b>>5)&63)*(15-a) + 7)/15)<<5;
  unsigned v = r | g | (((f&31)*a + (b&31)*(15-a) + 7)/15);
  return (pixel_t)((v>>8) | ((v&255u)<<8));
}

static void aa_palette(pixel_t *palette, pixel_t fg, pixel_t bg) {
  for (unsigned i=0; i<16; ++i) palette[i]=aa_mix(fg,bg,i);
}

_Static_assert(AA_NO_RUN==35u, "Repack icon and logo dictionaries if the pair sentinel changes");
// Low byte first. The high byte can be zero (one transparent pixel).
static inline unsigned pair_next_run(const uint8_t **src, unsigned *pending, const uint16_t *pairs) {
  unsigned code=*pending;
  if (code==AA_NO_RUN) code=pairs[*(*src)++];
  else { *pending=AA_NO_RUN; return code; }
  *pending=code>>8;
  return code&255u;
}

static inline unsigned aa_next_run(const uint8_t **src, unsigned *pending) {
  return pair_next_run(src,pending,aa_pairs);
}

static int aa_draw_glyph(const aa_font_t *font, unsigned ch, int x, int y,
                         const pixel_t *palette) {
  const aa_glyph_t *g=aa_glyph(font,ch);
  unsigned w=g->width, h=font->height, count=w*h;
  if (x<0 || y<0 || x+(int)w>LCD_WIDTH || y+(int)h>LCD_HEIGHT ||
      count>SPI_BUFFER_SIZE || !count) return w;
  const uint8_t *src=font->data+g->offset;
  lcd_bulk_finish();
  unsigned n=0,pending=AA_NO_RUN;
  while (n<count) {
    unsigned code=aa_next_run(&src,&pending), run=(code>>4)+1;
    if (run>count-n) return w;
    pixel_t color=palette[code&15];
    while (run--) spi_buffer[n++]=color;
  }
  lcd_bulk(x,y,w,h);
  return w;
}

static int aa_line_width(const aa_font_t *font, const unsigned char *p,
                         const unsigned char *end) {
  int w=0;
  while (p<end) {
    unsigned ch=*p++;
    if (ch<9) { if (p<end) ++p; continue; }
    w+=aa_glyph(font,ch)->width;
  }
  return w;
}

static int aa_width(const aa_font_t *font, const char *text) {
  const unsigned char *p=(const unsigned char *)text;
  const unsigned char *end=p;
  while (*end) ++end;
  return aa_line_width(font,p,end);
}

static void aa_line(const aa_font_t *font, const unsigned char *p,
                    const unsigned char *end, int x, int y, int right,
                    pixel_t *fg, pixel_t bg) {
  pixel_t palette[16];
  aa_palette(palette,*fg,bg);
  while (p<end) {
    unsigned ch=*p++;
    if (ch<9) {
      if (p<end) {
        unsigned color=*p++;
        if (ch==2) {
          *fg=color==LCD_LINK_COLOR ? GRID_HIGHLIGHT : GRID_TEXT;
          aa_palette(palette,*fg,bg);
        }
      }
      continue;
    }
    if (x+aa_glyph(font,ch)->width>right) break;
    x+=aa_draw_glyph(font,ch,x,y,palette);
  }
}

static void grid_text(int center, int mid_y, const char *text,
                      const aa_font_t *font, int width, pixel_t fg, pixel_t bg) {
  if (aa_width(font,text)>width)
    font=font==&aa_font_22 && aa_width(&aa_font_17,text)<=width?&aa_font_17:&aa_font_13;
  const unsigned char *p=(const unsigned char *)text, *end=p;
  while (*end) ++end;
  int w=aa_line_width(font,p,end);
  if (w>width) w=width;
  aa_line(font,p,end,center-w/2,mid_y-font->height/2,center-width/2+width,&fg,bg);
}

#ifdef H4_DEBUG_SCREENSHOT
// Preserve the screen even when the shortcut is used over a modal dialog.
static void h4_write_warning(void) {
  pixel_t bg=background_color;
  _Static_assert(256*sizeof(pixel_t)+76*15*3<=sizeof spi_buffer,"SD warning scratch");
  pixel_t *saved=spi_buffer+256;
  lcd_bulk_finish();
  lcd_read_memory(202,2,76,15,saved);
  grid_fill(202,2,76,15,RGB565(180,0,0));
  grid_text(240,9,"Write failed",&aa_font_13,76,RGB565(255,255,255),RGB565(180,0,0));
  chThdSleepMilliseconds(1500);
  lcd_bulk_finish();
  memmove(spi_buffer,saved,76*15*sizeof(pixel_t));
  lcd_bulk(202,2,76,15);
  lcd_bulk_finish();
  background_color=bg;
}
#endif

// Band names are single-line labels. Prefer the largest existing AA font
// that fits the tile, including user-defined names from bands.ini.
static const aa_font_t *band_tile_font(const char *text, int width, int height) {
  if (aa_font_22.height<=height && aa_width(&aa_font_22,text)<=width) return &aa_font_22;
  if (aa_font_17.height<=height && aa_width(&aa_font_17,text)<=width) return &aa_font_17;
  return &aa_font_13;
}

// Narrow file-browser rows retain their native fallback if a name cannot fit.
static bool breeze_browser_label(int x,int y,int w,int h,const char *text,pixel_t fg,pixel_t bg) {
  for (const unsigned char *p=(const unsigned char *)text; *p; ++p)
    if (*p<32 || *p>126) return false;
  const aa_font_t *font=band_tile_font(text,w-8,h-4);
  if (font->height>h-4 || aa_width(font,text)>w-8) return false;
  grid_text(x+w/2,y+h/2,text,font,w-8,fg,bg);
  // FatFs shares spi_buffer; complete the last glyph DMA before reading SD.
  lcd_bulk_finish();
  return true;
}

// Shared H4 status header: same layout and battery mapping as Antenna Tune.
#define BREEZE_HEADER_BG GRID_HEADER
#define BREEZE_HEADER_RULE (breeze_theme.rule)
#define BREEZE_BAT_GREEN (breeze_theme.battery_good)
#define BREEZE_STATUS_GREEN (breeze_theme.cal_ok)
#define BREEZE_STATUS_YELLOW (breeze_theme.cal_int)
#define BREEZE_STATUS_ORANGE (breeze_theme.cal_pwr)
#define BREEZE_STATUS_RED (breeze_theme.cal_off)
#define BREEZE_BAT_RED (breeze_theme.battery_low)
enum { BREEZE_CAL_OFF, BREEZE_CAL_OK, BREEZE_CAL_INT, BREEZE_CAL_PWR, BREEZE_CAL_HIDDEN, BREEZE_CAL_CA_BAD, BREEZE_CAL_CA_OK, BREEZE_CAL_FILE, BREEZE_CAL_S21 };
static bool breeze_osl(void) {
  return mode_active==H4_MODE_SWR || mode_active==H4_MODE_MULTI ||
         mode_active==H4_MODE_ANTENNA_ANALYSIS ||
         (mode_active==H4_MODE_CABLE_LOSS && !h4_mode_range_for(mode_active)->swr_limit);
}
// Only a complete reflection set with neither transmission term qualifies.
static bool reflection_only(void) {
  return (cal_status&(CALSTAT_ED|CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_EX))==
         (CALSTAT_ED|CALSTAT_ES|CALSTAT_ER);
}
static bool breeze_cal_complete(void) {
  unsigned required=CALSTAT_ED|CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_EX;
  return ((cal_status&required)==required || (reflection_only() && breeze_osl())) && cal_sweep_points>=2 && cal_sweep_points<=SWEEP_POINTS_MAX &&
         cal_frequency0>=FREQUENCY_MIN && cal_frequency0<=cal_frequency1;
}
void breeze_cal_sync(bool selected) {
  if (breeze_cal_complete() && cal_power==current_props._power &&
      get_sweep_frequency(ST_START)>=cal_frequency0 && get_sweep_frequency(ST_STOP)<=cal_frequency1) {
    if (selected) cal_status|=CALSTAT_APPLY;
  } else cal_status&=~CALSTAT_APPLY;
}
static unsigned breeze_cal_state(void) {
  if ((mode_active==H4_MODE_RESPONSE || mode_active==H4_MODE_CABLE_LOSS) &&
      !breeze_osl() && reflection_only() && cal_sweep_points>=2 &&
      cal_sweep_points<=SWEEP_POINTS_MAX && cal_frequency0>=FREQUENCY_MIN &&
      cal_frequency0<=cal_frequency1) return BREEZE_CAL_S21;
  if (!breeze_cal_complete() || get_sweep_frequency(ST_START)<cal_frequency0 ||
      get_sweep_frequency(ST_STOP)>cal_frequency1) return BREEZE_CAL_OFF;
  if (cal_power!=current_props._power) return BREEZE_CAL_PWR;
  if (!(cal_status&CALSTAT_APPLY)) return BREEZE_CAL_OFF;
  if (get_sweep_frequency(ST_START)!=cal_frequency0 || get_sweep_frequency(ST_STOP)!=cal_frequency1 ||
      sweep_points!=cal_sweep_points || (cal_status&CALSTAT_INTERPOLATED)) return BREEZE_CAL_INT;
  return BREEZE_CAL_OK;
}
// Independent of the tile cache (all menu tile slots remain available).
static H4_UI_CCM_ZERO uint8_t breeze_header_cal;
static H4_UI_CCM_ZERO uint16_t sd_badge_x;
static H4_UI_CCM_ZERO uint8_t sd_badge_y;
static H4_UI_CCM_ZERO bool sd_badge_visible;
#ifdef BREEZE_SHOW_STACK
static H4_UI_CCM_ZERO uint8_t stack_y;
#endif
static H4_UI_CCM_ZERO int16_t breeze_header_battery;
// Cable Loss uses ordinary OSL/SOLT. Only S11 automatic length needs
// the independent advanced cable files, and only on the live plot.
static bool loss_auto_s11(void) {
  return mode_active==H4_MODE_CABLE_LOSS && breeze_osl() &&
         h4_mode_range_for(mode_active)->swr_scale==H4_LENGTH_AUTO;
}
static int breeze_header_update(bool force,bool hide_cal) {
  hide_cal=hide_cal || !breeze_header_cal_visible();
  unsigned state=file_view?BREEZE_CAL_FILE:hide_cal?BREEZE_CAL_HIDDEN:breeze_cal_state();
#ifdef BREEZE_ADAPTIVE_SD
#ifdef BREEZE_LC
  if(!hide_cal && lc_active)state=cable_sd_header==2?BREEZE_CAL_HIDDEN:cable_sd_header==1?BREEZE_CAL_OK:BREEZE_CAL_OFF;
  else
#endif
  if(ui_mode==UI_RESPONSE && (state==BREEZE_CAL_OK || state==BREEZE_CAL_INT) && loss_auto_s11()) {
    if(cable_sd_header==0)state=BREEZE_CAL_CA_BAD;
  } else if(state!=BREEZE_CAL_HIDDEN && state!=BREEZE_CAL_FILE &&
            (mode_active==H4_MODE_CABLE || mode_active==H4_MODE_TDR)) {
    if(cable_sd_header==2)state=BREEZE_CAL_HIDDEN;
    else if(cable_sd_header!=1)state=BREEZE_CAL_CA_BAD;
    else state=BREEZE_CAL_CA_OK;
  }
#endif
  pixel_t saved_bg=background_color;
  // disk_status(0) reads the H4 driver's cached CardStatus, never the SPI bus.
  bool no_sd=sd_badge_x && (disk_status(0)&STA_NOINIT);
  bool sd_changed=force || sd_badge_visible!=no_sd;
  if (sd_changed && sd_badge_x) {
    pixel_t bg=no_sd?RGB565(255,255,0):BREEZE_HEADER_BG;
    int y=sd_badge_y, h=y==10?17:21;
    grid_fill(sd_badge_x,y-h/2,56,h,bg);
    if (no_sd) grid_text(sd_badge_x+28,y,"No SD",&aa_font_13,54,RGB565(0,0,0),bg);
  }
  sd_badge_visible=no_sd;
  bool changed=force || breeze_header_cal!=state;
#ifdef BREEZE_SHOW_STACK
  static H4_UI_CCM_ZERO uint16_t stack_shown;
  unsigned left=breeze_sweep_stack_free();
  if(!stack_y)stack_y=15;
  bool stack_changed=force || stack_shown!=left;
  if(stack_changed){
    char label[16];
    plot_printf(label,sizeof label,"Stack %u B",left);
    grid_fill(238,stack_y-8,96,16,BREEZE_HEADER_BG);
    grid_text(286,stack_y,label,&aa_font_13,96,GRID_TEXT,BREEZE_HEADER_BG);
    stack_shown=left;
  }
#else
  const bool stack_changed=false;
#endif
  if (changed && state==BREEZE_CAL_HIDDEN) {
    grid_fill(337,4,70,23,BREEZE_HEADER_BG);
    breeze_header_cal=state;
  } else if (changed) {
    static const char *const labels[]={"CAL OFF","CAL OK","CAL INT","CAL PWR",NULL,"CAL CA","CAL OK","FILE","CAL S21"};
    pixel_t color=state==BREEZE_CAL_FILE?GRID_TEXT:(state==BREEZE_CAL_OFF || state==BREEZE_CAL_CA_BAD || state==BREEZE_CAL_S21)?BREEZE_STATUS_RED:
                  (state==BREEZE_CAL_OK || state==BREEZE_CAL_CA_OK)?BREEZE_STATUS_GREEN:
                  state==BREEZE_CAL_INT?BREEZE_STATUS_YELLOW:BREEZE_STATUS_ORANGE;
    bool inverted=state==BREEZE_CAL_OFF || state==BREEZE_CAL_PWR || state==BREEZE_CAL_CA_BAD;
    pixel_t bg=(inverted || state==BREEZE_CAL_S21)?color:BREEZE_HEADER_BG;
    pixel_t fg=state==BREEZE_CAL_S21?RGB565(0,0,0):inverted?BREEZE_HEADER_BG:color;
    grid_fill(337,4,70,23,bg);
    grid_text(372,15,labels[state],&aa_font_13,68,fg,bg);
    breeze_header_cal=state;
  }
  int mv=adc_vbat_read();
  int pct=mv<=0?-1:mv<=3300?0:mv>=4100?100:(mv-3300+4)/8;
  int low=mv>0 && mv<3400;
  int key=(pct+1)*2+low;
  if (force || breeze_header_battery!=key) {
    changed=true;
    char buf[10];
    if (pct<0) strcpy(buf,"--"); else plot_printf(buf,sizeof(buf),"%d%%",pct);
    grid_fill(408,4,65,23,BREEZE_HEADER_BG);
    int w=aa_width(&aa_font_13,buf);
    grid_text(442-w+w/2,15,buf,&aa_font_13,w,GRID_TEXT,BREEZE_HEADER_BG);
    grid_fill(447,9,22,13,GRID_TEXT);
    grid_fill(448,10,20,11,BREEZE_HEADER_BG);
    grid_fill(469,13,2,5,GRID_TEXT);
    w=(18*pct+50)/100;
    if (w>0) grid_fill(449,11,w,9,low?BREEZE_BAT_RED:BREEZE_BAT_GREEN);
    breeze_header_battery=key;
  }
  if(changed || stack_changed || sd_changed)lcd_bulk_finish();
  background_color=saved_bg;
  return mv;
}
static void breeze_header_status(bool force) {
  (void)breeze_header_update(force,false);
}
static const char cable_cal_title[]="Cable OSL Adv.";
static void breeze_header_title(const char *title,int cy,int max_width) {
#ifdef BREEZE_SHOW_STACK
  stack_y=cy;
  if(max_width>160)max_width=160;
#endif
  if(max_width>224)max_width=224;
  const aa_font_t *font=&aa_font_17;
  int w=aa_width(font,title);
  if (w>max_width) {font=&aa_font_13;w=aa_width(font,title);}
  if (w>max_width) w=max_width;
  sd_badge_x=w>0?20+w:0;
  sd_badge_y=cy;
  if (w>0) grid_text(10+w/2,cy,title,font,w,GRID_TEXT,BREEZE_HEADER_BG);
}
static void breeze_header_begin(const char *title,int height) {
  grid_fill(0,0,LCD_WIDTH,height,BREEZE_HEADER_BG);
  grid_fill(0,height-1,LCD_WIDTH,1,BREEZE_HEADER_RULE);
  breeze_header_title(title,15,320);
  breeze_header_status(true);
}
// End shared H4 status header.

#include "breeze_about.inc"
static void breeze_about(void){
  menu_invalidate_display();
redraw_about:
  grid_fill(0,0,LCD_WIDTH,36,BREEZE_HEADER_BG);
  grid_fill(0,35,LCD_WIDTH,1,BREEZE_HEADER_RULE);
  breeze_header_title("About",15,224);
  about_static();
  int previous=-2;
  uint32_t last=~0u;
  unsigned tick=0;
  do{
    if(!(tick++ & 7)){
      int mv=breeze_header_update(tick==1,true);
      const char *time=NULL;
#ifdef __USE_RTC__
      uint32_t tr=rtc_get_tr_bin();
      uint32_t dr=rtc_get_dr_bin();
      char buf[40];
      if(tr!=last){
        last=tr;
        plot_printf(buf,sizeof buf,"20%02u/%02u/%02u  %02u:%02u:%02u  (LS%c)",
          RTC_DR_YEAR(dr),RTC_DR_MONTH(dr),RTC_DR_DAY(dr),
          RTC_TR_HOUR(tr),RTC_TR_MIN(tr),RTC_TR_SEC(tr),
          (RCC->BDCR & STM32_RTCSEL_MASK)==STM32_RTCSEL_LSE?'E':'I');
        time=buf;
      }
#else
      if(last){time="---";last=0;}
#endif
      about_live(time,mv,&previous);
    }
    chThdSleepMilliseconds(40);
    if(touch_check()==EVT_TOUCH_PRESSED){
      int x,y;
      touch_position(&x,&y);
      touch_wait_release();
      if(!about_coffee_hit(x,y))break;
      about_support();
      for(;;){
        chThdSleepMilliseconds(40);
        if(btn_check()&EVT_BUTTON_SINGLE_CLICK)break;
        if(touch_check()==EVT_TOUCH_PRESSED){
          touch_position(&x,&y);
          touch_wait_release();
          if(x>=7 && x<107 && y>=264 && y<314)break;
        }
      }
      goto redraw_about;
    }
  }while(!(btn_check()&EVT_BUTTON_SINGLE_CLICK));
  lcd_bulk_finish();
}

#include "breeze_icons.h"
static void launcher_icon(int x,int y,unsigned id,pixel_t ink,pixel_t detail,pixel_t bg) {
  const uint8_t *src=breeze_icon_runs+breeze_icon_offsets[id];
  // Mode icons use two strips, footer icons fit in one transfer.
  const int width=id<6?56:28, rows=id<6?20:28;
  _Static_assert(56*20<=SPI_BUFFER_SIZE,"launcher icon strip");
  unsigned left=0,pending=AA_NO_RUN;
  pixel_t color=bg;
  for (int row=0;row<(id<6?40:28);row+=rows) {
    lcd_bulk_finish();
    for (int n=0;n<width*rows;n++) {
      if (!left) {
        unsigned code=pair_next_run(&src,&pending,breeze_icon_pairs);
        left=(code>>5)+1;
        color=aa_mix((code&16)?detail:ink,bg,code&15);
      }
      spi_buffer[n]=color;
      --left;
    }
    lcd_bulk(x,y+row,width,rows);
  }
}
static const char * const launcher_titles[9]={
  "Frequency response", "Antenna SWR", "Antenna analysis",
  "Multi Band SWR", "Cable tools", "LC Meter", "Settings", "Files", "Profi"
};
static const char * const launcher_subtitles[6]={
  "S21 / S11 / Filters", "SWR / Tuning", "R / X / Smith",
  "Continuous overview", "Length / TDR / VF", "L / C / SRF"
};
// One geometry routine for draw and hit testing.
typedef struct {int x,y,w,h;} grid_rect_t;
static grid_rect_t grid_rect(int i) {
  if (i<6) return (grid_rect_t){7+i%3*157,42+i/3*113,152,107};
  return (grid_rect_t){7+(i-6)*157,268,152,47};
}
// Paint each pixel of a menu tile once before adding its icon and text.
static void menu_tile_paint(int x,int y,int w,int h,int b,pixel_t edge,pixel_t bg) {
  grid_fill(x,y,w,b,edge);
  grid_fill(x,y+b,b,h-2*b,edge);
  grid_fill(x+w-b,y+b,b,h-2*b,edge);
  grid_fill(x,y+h-b,w,b,edge);
  grid_fill(x+b,y+b,w-2*b,h-2*b,bg);
}
static void grid_draw(uint32_t mask) {
  for (int i=0;i<9;++i) {
    if (!(mask&(1u<<i))) continue;
    const char *title=launcher_titles[i];
    bool enabled=launcher_available(i);
    const char *subtitle=i<6?(enabled?launcher_subtitles[i]:"Coming later"):"";
    bool state=i==selection;
    if (!menu_tile_changed(i,state,subtitle)) continue;
    grid_rect_t r=grid_rect(i);
    pixel_t bg=i==selection?GRID_SELECTED:GRID_TILE;
    pixel_t edge=state?GRID_HIGHLIGHT:GRID_BORDER;
    int border=state?2:1;
    menu_tile_paint(r.x,r.y,r.w,r.h,border,edge,bg);
    if (i>=6) {
      const aa_font_t *font=band_tile_font(title,r.w-48,r.h-4);
      int tw=aa_width(font,title), x=r.x+(r.w-36-tw)/2;
      launcher_icon(x,r.y+(r.h-28)/2,i,GRID_HIGHLIGHT,GRID_TEXT,bg);
      grid_text(x+36+tw/2,r.y+r.h/2,title,font,tw,GRID_TEXT,bg);
      continue;
    }
    pixel_t ink=enabled?GRID_HIGHLIGHT:GRID_SECONDARY;
    launcher_icon(r.x+(r.w-56)/2,r.y+9,i,ink,enabled?GRID_TEXT:GRID_SECONDARY,bg);
    grid_text(r.x+r.w/2,r.y+70,title,band_tile_font(title,r.w-12,22),r.w-12,enabled?GRID_TEXT:GRID_SECONDARY,bg);
    grid_text(r.x+r.w/2,r.y+91,subtitle,&aa_font_17,r.w-12,GRID_SECONDARY,bg);
  }
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
}
static int grid_hit_test(int x, int y) {
  for(int i=0;i<9;++i) {
    grid_rect_t r=grid_rect(i);
    if(x>=r.x && x<r.x+r.w && y>=r.y && y<r.y+r.h) return i;
  }
  return -1;
}

// UI 0.2: adaptive full-screen submenus. Existing callback tables are reused.
#define SUB_X 7
#define SUB_Y 42
#define SUB_GAP 5
#define SUB_BOTTOM 315

typedef struct { int x, y, w, h; } sub_rect_t;

// Band range has its own layout even when another menu has seven tiles.
#define SUB_BAND_LAYOUT 100
static bool sub_is_band_range(void) {
  return menu_stack[menu_current_level]==menu_band_range;
}
static sub_rect_t sub_rect(int index, int count) {
  const menuitem_t *menu=menu_stack[menu_current_level];
  // Each column ends five pixels before the next, each row six.
  int cols=2, cell=index;
  if (menu==menu_load_calibration) {
    if(index>=7) return (sub_rect_t){243+118*(index-7),251,113,64};
  } else if (menu==menu_mode_cable_actions || menu==menu_mode_tdr_actions || menu==menu_grid_sweep || (menu==menu_cal && count==5)) {
    if(menu==menu_mode_cable_actions && index>=2) ++index; // Skip empty left tile.
    if(index<4) return (sub_rect_t){7+236*(index%2),41+105*(index/2),231,99};
    cell=index+2;
  } else if (menu==menu_mode_cable || menu==menu_loss_length) {
    if(index<3) return (sub_rect_t){7,41+70*index,467,64};
    cell=index+3;
  } else if (menu==menu_swr || menu==menu_response || menu==menu_mode_loss_actions) {
    if(!index) return (sub_rect_t){7,41,467,64};
    cell=index+1;
  } else if (menu==menu_theme) {
    int x=7+236*(index%2);
    if(index<4) return (sub_rect_t){x,37+89*(index/2),231,83};
    if(index<6) return (sub_rect_t){x,216,231,41};
    return (sub_rect_t){x,263,231,52};
  } else if (menu==menu_reset_settings || menu==menu_reset_cal || menu==menu_reset_adv ||
             menu==menu_reset_profiles || menu==menu_reset_factory) {
    cell=index+6;
  } else if (sub_is_band_range()) {
    if (!index) return (sub_rect_t){7,42,467,81};
    if (index<=2) return (sub_rect_t){7+(index-1)*236,129,231,54};
    if (index<=4) return (sub_rect_t){7+(index-3)*236,189,231,59};
    return (sub_rect_t){7+(index-5)*157,254,152,61};
  } else {
    if(menu==menu_cal && count==6 && index==4) return (sub_rect_t){7,181,467,64};
    if(count>7) cols=3;
    if(index==count-1) cell=3*cols;
    else if(index>=3*cols) ++cell;
  }
  return (sub_rect_t){7+(cell%cols)*(cols==2?236:157),41+70*(cell/cols),cols==2?231:152,64};
}

static int sub_hit_test(int x, int y, int count) {
  for (int i=0; i<count; ++i) {
    sub_rect_t r = sub_rect(i, count);
    if (x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h) return i;
  }
  return -1;
}

static const char *sub_title(void) {
  const menuitem_t *m = menu_stack[menu_current_level];
  if (m==menu_cable_calibration) return lc_active?"LC OSL Adv.":cable_cal_title;
  if (!profi_active) {
    if (m==menu_cal || m==menu_calop)
      return breeze_osl()?"Calibration (OSL)":"Calibration (SOLT)";
    if (m==menu_load_calibration || m==menu_recall)
      return breeze_osl()?"Load OSL / SOLT":"Load SOLT";
    if (m==menu_save && breeze_cal_complete())
      return reflection_only()?"Save OSL":"Save SOLT";
  }
  if (m==menu_swr || m==menu_response || m==menu_mode_actions || m==menu_mode_cable_actions || m==menu_mode_loss_actions || m==menu_mode_tdr_actions)
    return mode_names[mode_active];
  static const struct { const menuitem_t *menu; const char *title; } titles[] = {
    {menu_mode_cable,"Cable tools"}, {menu_loss_length,"Cable length"}, {menu_cable_range,"Frequency range"},
    {menu_stimulus,"Frequency"}, {menu_display,"Display"},
    {menu_band_range,"Band range"}, {band_picker,"Select bands"},
    {menu_marker,"Markers"}, {menu_cal,"Calibration"},
    {menu_measure,"Measurement"}, {menu_sdcard,"Files"}, {menu_files,"Files"},
    {menu_grid_sweep,"Sweep"}, {menu_config,"Settings"}, {menu_screen,"Screen"}, {menu_theme,"Theme"},
    {menu_calop,"Calibration"}, {menu_save,"Save calibration"},
    {menu_load_calibration,"Load calibration"}, {menu_recall,"Recall calibration"}, {menu_power,"Output power"},
    {menu_trace,"Traces"}, {menu_formatS11,"S11 format"},
    {menu_formatS21,"S21 format"}, {menu_format2,"S11 format - more"},
    {menu_format3,"S11 format - more"}, {menu_format4,"S21 format - more"},
    {menu_scale,"Scale"}, {menu_transform,"Transform"},
    {menu_bandwidth,"IF bandwidth"}, {menu_sweep_points + 1,"Sweep points"},
    {menu_marker_sel,"Select marker"}, {menu_marker_ops,"Marker operations"},
    {menu_marker_s11smith,"S11 Smith format"}, {menu_marker_s21smith,"S21 Smith format"},
    {menu_device,"Expert settings"},
    {menu_clear,"Reset"},
    {menu_reset_settings,"Reset global settings?"},
    {menu_reset_cal,"Clear C0-C6?"},
    {menu_reset_adv,"Clear Adv. Calibration?"},
    {menu_reset_profiles,"Reset Breeze profiles?"},
    {menu_reset_factory,"Factory reset?"},
#ifdef __DFU_SOFTWARE_MODE__
    {menu_dfu,"Firmware"},
#endif
#ifdef __SD_FILE_BROWSER__
    {menu_sdcard_browse,"Load from SD"},
#endif
#ifdef __USE_SERIAL_CONSOLE__
    {menu_connection,"Connection"}, {menu_serial_speed,"Serial speed"},
#endif
#ifdef __USE_RTC__
    {menu_rtc,"Date / time"},
#endif
#ifdef USE_VARIABLE_OFFSET_MENU
    {menu_offset,"IF offset"},
#endif
#ifdef __USE_SMOOTH__
    {menu_smooth_count,"Data smooth"},
#endif
  };
  for (unsigned i=0; i<sizeof(titles)/sizeof(titles[0]); ++i)
    if (m == titles[i].menu) return titles[i].title;
  return "Measurement / options";
}

// Clear only the margins and gaps. Visit tiles in display order, leaving
// input indices and the focus cache in their original menu order.
static void menu_clear_gaps(bool grid,int count,sub_rect_t (*list_rect)(unsigned)) {
  int x=0,y=36,bottom=36;
  for(int i=0;i<count;i++) {
    sub_rect_t r;
    if(grid) {
      grid_rect_t g=grid_rect(i);
      r=(sub_rect_t){g.x,g.y,g.w,g.h};
    } else if(list_rect) r=list_rect(i);
    else {
      // The three-column layout stores Back last but places it at bottom left.
      int index=i;
      if(count>10 && i>=9) index=i==9?count-1:i-1;
      r=sub_rect(index,count);
    }
    if(r.y!=y) {
      if(x<LCD_WIDTH && bottom>y) grid_fill(x,y,LCD_WIDTH-x,bottom-y,GRID_BG);
      if(r.y>bottom) grid_fill(0,bottom,LCD_WIDTH,r.y-bottom,GRID_BG);
      x=0;y=r.y;bottom=y+r.h;
    }
    if(r.x>x) grid_fill(x,y,r.x-x,r.h,GRID_BG);
    x=r.x+r.w;
  }
  if(x<LCD_WIDTH && bottom>y) grid_fill(x,y,LCD_WIDTH-x,bottom-y,GRID_BG);
  if(bottom<LCD_HEIGHT) grid_fill(0,bottom,LCD_WIDTH,LCD_HEIGHT-bottom,GRID_BG);
}

// Normalize the first (label) line, not measurement values on following lines.
// The legacy renderer consumed %% twice; the AA renderer consumes it once.
static bool sub_keep_word(const char *p, unsigned n) {
  static const char * const keep[] = {
    "IF", "BW", "CW", "RF", "SWR", "USB", "UID", "DFU", "RTC", "TCXO",
    "VBAT", "ADC", "DAC", "DSP", "SD", "RAM", "ROM", "SOLT", "BMP",
    "TIFF", "DC", "AC", "RLC", "REFL", "THRU", "LOGMAG", "ZEETK", "VNA",
    "LC", "RMS", "ISOLN", "SNP", "SMITH", "ESR", "LR", "RX", "TX", "PPM"
  };
  if (n <= 1) return true;
  for (unsigned i=0; i<sizeof(keep)/sizeof(keep[0]); ++i)
    if (strlen(keep[i])==n && !memcmp(p, keep[i], n)) return true;
  return false;
}

static void sub_pretty_label(char *out, unsigned capacity, const char *in, bool plain, bool flatten) {
  unsigned n=0;
  bool first=true, label=true;
  while (*in && n+1<capacity) {
    unsigned char ch=(unsigned char)*in;
    if (ch<9) {  // preserve two-byte foreground/background controls
      if (!in[1] || n+2>=capacity) break;
      out[n++]=*in++;
      out[n++]=*in++;
      label=false; // the colored suffix is a value, even on the same line
      continue;
    }
    if (ch=='\n') {
      if (plain && flatten) {
        out[n++]=' ';
        ++in;
        continue;
      }
      label=plain;
      first=true;
    }
    if (label && ch>='A' && ch<='Z') {
      const char *start=in;
      bool all_upper=true;
      do {
        if (*in<'A' || *in>'Z') all_upper=false;
        ++in;
      } while ((*in>='A' && *in<='Z') || (*in>='a' && *in<='z') || (*in>='0' && *in<='9'));
      unsigned len=in-start;
      bool lower=all_upper && !sub_keep_word(start,len);
      for (unsigned j=0; j<len && n+1<capacity; ++j) {
        char c=start[j];
        if (lower && !(first && j==0)) c += 'a'-'A';
        out[n++]=c;
      }
      first=false;
      continue;
    }
    if (label && ch>='a' && ch<='z') first=false;
    if (ch=='%' && in[1]=='%') ++in;
    out[n++]=*in++;
  }
  out[n]=0;
}

// One font policy for all Breeze menu buttons: 22, then 17, then 13.
// Reserve the smallest font for every remaining line, then spend the
// available vertical space on the earliest fitting lines (normally title).
static const aa_font_t *sub_line_font(const unsigned char *p,const unsigned char *end,int width,int extra) {
  if (extra>=aa_font_22.height-aa_font_13.height && aa_line_width(&aa_font_22,p,end)<=width)
    return &aa_font_22;
  if (extra>=aa_font_17.height-aa_font_13.height && aa_line_width(&aa_font_17,p,end)<=width)
    return &aa_font_17;
  return &aa_font_13;
}
static void sub_label(sub_rect_t r, const char *text, int left, int right, pixel_t bg, pixel_t fg, pixel_t value_fg) {
  const unsigned char *p=(const unsigned char *)text;
  int lines=get_lines_count(text), width=right-left, height=r.h-4;
  int small_h=aa_font_13.height, gap=2;
  if (lines>1 && lines*small_h+(lines-1)*gap>height) {
    gap=(height-lines*small_h)/(lines-1);
    if (gap<0) gap=0;
  }
  int base=lines*small_h+(lines-1)*gap;
  int extra=height-base;
  if (extra<0) extra=0;
  int remaining=extra;
  for (const unsigned char *q=p; *q;) {
    const unsigned char *end=q;
    while (*end && *end!='\n') ++end;
    remaining-=sub_line_font(q,end,width,remaining)->height-small_h;
    q=*end ? end+1 : end;
  }
  int y=r.y+(r.h-base-extra+remaining)/2;
  if (y<r.y+2) y=r.y+2;
  bool tinted=fg!=value_fg;
  while (*p) {
    const unsigned char *end=p;
    while (*end && *end!='\n') ++end;
    const aa_font_t *font=sub_line_font(p,end,width,extra);
    extra-=font->height-small_h;
    if (y+font->height>r.y+r.h-2) break;
    int w=aa_line_width(font,p,end);
    int x=left+(w<width ? (width-w)/2 : 0);
    aa_line(font,p,end,x,y,right,&fg,bg);
    if (tinted) fg=value_fg;
    p=*end ? end+1 : end;
    y+=font->height+gap;
  }
}

// Same integer-Hz formatter as plot.c:draw_frequencies(), without its
// fixed-width left padding. Compact spacing only if needed. Avoid the
// precision-limited %q variant: retain the original formatter's full digits.
static void sub_sweep_label(char *label, int size, int width) {
  freq_t start=get_sweep_frequency(ST_START), stop=get_sweep_frequency(ST_STOP);
  plot_printf(label,size,"Bands / range\n%q" S_Hz " - %q" S_Hz,start,stop);
  char *value=strchr(label,'\n');
  if (!value || aa_width(&aa_font_13,++value)<=width) return;
  char *out=value;
  for (const char *in=value; *in; ++in)
    if (*in!=' ') *out++=*in;
  *out=0;
  if (aa_width(&aa_font_13,value)<=width) return;
  // Use one common unit if both endpoints have the same unit.
  char *dash=strchr(value,'-');
  if (dash && dash-value>=3 && out-dash>=4 &&
      (dash[-3]=='G'||dash[-3]=='M'||dash[-3]=='k') &&
      memcmp(dash-3,out-3,3)==0) {
    memmove(dash-3,dash,(size_t)(out-dash)+1);
    if (aa_width(&aa_font_13,value)<=width) return;
  }
  // Unusual mixed units: exact integer Hz is always shorter than two
  // prefixed 1-Hz-resolution values. Never clip a frequency digit.
  plot_printf(label,size,"Bands / range\n%u - %u Hz",(unsigned)start,(unsigned)stop);
}

// Keep the full SD name in runtime state; abbreviate only the displayed title.
// A suffix can include the point count on the first line and both frequencies.
static void sub_cal_file_label(char *label, unsigned size, int width, const char *name, const char *suffix) {
  const char *end=strchr(suffix,'\n');
  int title_width=width-(end?aa_line_width(&aa_font_13,(const unsigned char *)suffix,(const unsigned char *)end):0);
  unsigned n=strlen(name), rest=strlen(suffix);
  if(n+rest>=size || aa_width(&aa_font_13,name)>title_width) {
    while(n && (n+3+rest>=size || aa_line_width(&aa_font_13,(const unsigned char *)name,(const unsigned char *)name+n)+aa_width(&aa_font_13,"...")>title_width)) --n;
    if(n+3+rest>=size) { plot_printf(label,size,"%s",suffix); return; }
    memcpy(label,name,n);memcpy(label+n,"...",3);memcpy(label+n+3,suffix,rest+1);
  } else plot_printf(label,size,"%s%s",name,suffix);
}

static void sub_draw(uint32_t mask) {
  int count=current_menu_get_count();
  if (count<=0) return;
  const menuitem_t *m=menu_stack[menu_current_level];
  for (int i=0; i<count && m; ++i, m=menu_next_item(m)) {
    if (!(mask & menu_selection_mask(i))) continue;
    sub_rect_t r=sub_rect(i,count);
    bool disabled=cal_pick_disabled(m) || loss_menu_disabled(m) || calibration_disabled(m) || (m==&menu_response[2] && mode_active==H4_MODE_ANTENNA_ANALYSIS && antenna_graph()==3);
    bool focused=i==selection && !disabled;
    button_t b={0};
    b.fg=LCD_MENU_TEXT_COLOR;
    b.bg=focused ? LCD_MENU_ACTIVE_COLOR : LCD_MENU_COLOR;
    b.icon=BUTTON_ICON_NONE;
    const char *text=m->label;
    if (m->type==MT_ADV_CALLBACK) {
      if (m->reference) ((menuaction_acb_t)m->reference)(m->data,&b);
      if (!b.label[0]) plot_printf(b.label,sizeof(b.label),m->label,b.p1.u);
      text=b.label;
    }
    // Show current frequency values without modifying the input callbacks.
    if (m==&menu_stimulus[0] || m==&menu_stimulus[1] || m==&menu_stimulus[2] || m==&menu_stimulus[3]) {
      static const uint8_t freq_types[]={ST_START,ST_STOP,ST_CENTER,ST_SPAN};
      plot_printf(b.label,sizeof(b.label),"%s\n" R_LINK_COLOR "%.6q" S_Hz,m->label,get_sweep_frequency(freq_types[m-menu_stimulus]));
      text=b.label;
    }
    bool back=m->reference==(const void *)menu_back_cb || m->reference==(const void *)cable_back_cb || m->reference==(const void *)cable_cal_back_cb ||
              (m->reference==(const void *)menu_band_page_cb && m->data==0) ||
              (m==&menu_theme[6]);
    bool custom=b.bg!=LCD_MENU_COLOR && b.bg!=LCD_MENU_ACTIVE_COLOR;
    const void *action=m->reference;
    bool arrow=m->type==MT_SUBMENU || action==menu_band_open_cb || action==menu_band_select_acb ||
      action==menu_points_sel_acb || action==menu_bandwidth_sel_acb || action==menu_power_sel_acb ||
      action==menu_theme_open_cb || action==menu_cal_range_acb || action==menu_reset_select_cb ||
      action==loss_length_menu_acb || action==cable_cal_open_cb || action==menu_mode_open_cb ||
#ifdef __USE_SERIAL_CONSOLE__
      action==menu_serial_speed_sel_acb ||
#endif
#ifdef USE_VARIABLE_OFFSET_MENU
      action==menu_offset_sel_acb ||
#endif
      (action==menu_caldone_cb && !m->data);
    if (arrow && text[0]==S_RARROW[0]) { ++text; if (*text==' ') ++text; }
    // Calibration callbacks return native palette indices, not raw pixels.
    // Translate the interpolation stripe without changing the callback/Profi.
    pixel_t stripe=custom?breeze_tile_stripe(b.bg):0;
    int left=r.x+8+(custom?4:0), right=r.x+r.w-8;
    unsigned kind=0;
    if ((action==menu_save_acb || action==menu_recall_acb) && slot_bounds[m->data][0])
      kind=cal_kind(slot_terms[m->data]);
    if (action==cal_pick_action_cb && m->data<cal_pick.count && cal_pick.row[m->data].start)
      kind=cal_kind(cal_pick.row[m->data].terms);
    if (kind) left+=15;
    bool incompatible=kind==1 && !breeze_osl();
    int icon_x=left;
    if (b.icon>=0) left+=ICON_WIDTH+5;
    if (arrow) right-=FONT_WIDTH+4;
    unsigned band_state=band_tile_state(m);
    if (!band_state) band_state=theme_tile_state(m);
    if (menu_stack[menu_current_level]==menu_calop)
      band_state=cal_tile_state(menu_calop,solt_progress,breeze_osl()?3:CAL_TYPE_COUNT,i);
    if (menu_stack[menu_current_level]==menu_cable_calibration)
      band_state=cable_cal_tile_state(i);
    char pretty[64];
    if (band_state) {
      // Preserve band and theme names exactly as supplied by their files.
      plot_printf(pretty,sizeof(pretty),"%s",text);
    } else {
      // Plain multiline button captions may fit comfortably on one line.
      // Keep dynamic value lines and all printf/control sequences intact.
      bool plain = strcmp(text,m->label)==0 && !strchr(text,'%') && !strchr(text,2);
      sub_pretty_label(pretty,sizeof(pretty),text,plain,plain);
      if (plain && aa_width(&aa_font_22,pretty)>right-left)
        sub_pretty_label(pretty,sizeof(pretty),text,plain,false);
    }
    // Setup Calibration is a plain centered caption. Show the applied sweep, not selected band names.
    // Use the full display/cache label buffer to fit two exact Hz values.
    if (m==&menu_swr[0] || m==&menu_response[0]) {
      sub_sweep_label(pretty,sizeof(pretty),right-left);
    }
    if (m==&menu_mode_loss_actions[0])
      plot_printf(pretty,sizeof(pretty),"Frequency range\n%q" S_Hz " - %q" S_Hz,get_sweep_frequency(ST_START),get_sweep_frequency(ST_STOP));
    if (m==&menu_response[1] || m==&menu_response[2] || m->reference==(const void *)profile_points_acb ||
        m==&menu_mode_cable_actions[0] || m==&menu_mode_cable_actions[1] || m==&menu_mode_cable_actions[4] ||
        m==&menu_cable_range[0] || m==&menu_cable_range[1] || menu_stack[menu_current_level]==menu_mode_cable || menu_stack[menu_current_level]==menu_loss_length ||
        (menu_stack[menu_current_level]==menu_mode_loss_actions && m!=&menu_mode_loss_actions[0]))
      plot_printf(pretty,sizeof(pretty),"%s",text);
    if (m->reference==(const void *)menu_band_select_acb) {
      // Three lines in the 64-byte render/cache buffer. All names that fit
      // are shown; the original unexpanded endpoints are always reserved.
      band_selection_label(pretty,sizeof(pretty));
    }
    // Calibration range is a three-line status tile. Format into the
    // larger display buffer, so the end frequency cannot be truncated by
    // the legacy 32-byte callback label.
    // Show the actual calibration source, including the SD filename.
    if (m->reference==(const void *)menu_cal_range_acb && !strncmp(text,"CAL:",4)) {
      if (lastsaveid<SAVEAREA_MAX)
        plot_printf(pretty,sizeof(pretty),"C%u: %up\nStart %.6F" S_Hz "\nStop %.6F" S_Hz,
                    (unsigned)lastsaveid,(unsigned)cal_sweep_points,
                    (float)cal_frequency0,(float)cal_frequency1);
      else {
        char suffix[48];
        plot_printf(suffix,sizeof suffix,": %up\nStart %q" S_Hz "\nStop %q" S_Hz,
                    (unsigned)cal_sweep_points,cal_frequency0,cal_frequency1);
        sub_cal_file_label(pretty,sizeof pretty,right-left,cal_source_name[0]?cal_source_name:"RAM",suffix);
      }
    } else if (m->reference==(const void *)menu_save_acb || m->reference==(const void *)menu_recall_acb) {
      const freq_t *f=slot_bounds[m->data];
      if(f[0]) plot_printf(pretty,sizeof pretty,"C%u\n%q" S_Hz "\n%q" S_Hz,(unsigned)m->data,f[0],f[1]);
      else plot_printf(pretty,sizeof pretty,"C%u Empty",(unsigned)m->data);
    }
    if (m->reference==(const void *)cal_pick_action_cb && m->data<CAL_PICK_PAGE) {
      unsigned j=m->data;
      if(j>=cal_pick.count) {
        const char *msg=j==0?(cal_pick.error?"microSD unavailable":"No calibration files"):"";
        if(menu_tile_changed(i,0,msg)) {
          grid_fill(r.x,r.y,r.w,r.h,GRID_BG);
          if(*msg) grid_text(r.x+r.w/2,r.y+r.h/2,msg,&aa_font_13,r.w-16,GRID_SECONDARY,GRID_BG);
        }
        continue;
      }
      const char *name=cal_pick.row[j].name;
      if(!cal_pick.row[j].start)
        plot_printf(pretty,sizeof pretty,"C%u Empty",(unsigned)(name[1]-'0'));
      else {
        char bounds[40];
        plot_printf(bounds,sizeof bounds,"\n%q" S_Hz "\n%q" S_Hz,
                    cal_pick.row[j].start,cal_pick.row[j].stop);
        if(cal_pick_numbered(name)) plot_printf(pretty,sizeof pretty,"C%c%s",name[1],bounds);
        else sub_cal_file_label(pretty,sizeof pretty,right-left,name,bounds);
      }
    }
    if (m==&menu_save[SAVEAREA_MAX]) strcpy(pretty,"Save as...");
    if (back) strcpy(pretty,S_LARROW " Back");
    if (action==menu_show_bands_cb) strcpy(pretty,band_visibility.draft?"Show bands\nON":"Show bands\nOFF");
    // Compare the final rendered label (including calibration overrides),
    // focus, icon, arrow and actual palette color. No LCD writes on a match.
    uint32_t state=(focused?1u:0u)|(back?2u:0u)|(custom?4u:0u)|(arrow?8u:0u)|(disabled?128u:0u)|
                   ((uint32_t)band_state<<4)|
                   ((uint32_t)(uint8_t)b.icon<<8)|((uint32_t)stripe<<16);
    if(kind) state|=(kind+(incompatible?2u:0u))<<16;
    if (!menu_tile_changed(i,state,pretty)) continue;
    pixel_t bg=focused ? GRID_SELECTED : (back ? GRID_EXIT : GRID_TILE);
    pixel_t fg=disabled?GRID_SECONDARY:GRID_TEXT;
    if (band_state) {
      bg=band_state==3?breeze_theme.cal_next_bg:band_state==2?GRID_BAND_SELECTED_BG:GRID_BAND_UNSELECTED_BG;
      fg=band_state==3?breeze_theme.cal_next_text:band_state==2?GRID_BAND_SELECTED_TEXT:GRID_BAND_UNSELECTED_TEXT;
    }
    menu_tile_paint(r.x,r.y,r.w,r.h,focused?2:1,focused?GRID_HIGHLIGHT:GRID_BORDER,bg);
    if (custom) grid_fill(r.x+2,r.y+2,4,r.h-4,stripe);
    if (kind) {
      const char *tag=kind==1?"OSL":"SOLT";
      int y=r.y+r.h/2-(kind==1?13:19);
      for (;*tag;tag++,y+=13) {
        char letter[2]={*tag,0};
        grid_text(r.x+12,y,letter,&aa_font_13,14,incompatible?BREEZE_STATUS_RED:fg,bg);
      }
    }
    if (b.icon>=0) {
      foreground_color=GRID_GREEN; background_color=bg;
      lcd_blitBitmap(icon_x,r.y+(r.h-ICON_HEIGHT)/2,ICON_WIDTH,ICON_HEIGHT,ICON_GET_DATA(b.icon));
    }
    if (arrow) {
      foreground_color=GRID_HIGHLIGHT; background_color=bg;
      lcd_drawchar(S_RARROW[0],right+4,r.y+(r.h-FONT_GET_HEIGHT)/2);
    }
    if (band_state)
      grid_text((left+right)/2,r.y+r.h/2,pretty,band_tile_font(pretty,right-left,r.h-4),right-left,fg,bg);
    else {
      // Cable setup values are normal theme text, not a success indication.
      // Only explanatory connection hints / launcher descriptions are secondary.
      pixel_t value_fg=(m==&menu_mode_cable_actions[4] || m==&menu_mode_loss_actions[6] || menu_stack[menu_current_level]==menu_mode_cable)?GRID_SECONDARY:fg;
      sub_label(r,pretty,left,right,bg,fg,value_fg);
    }
  }
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
}
#endif

static void menu_draw(uint32_t mask) {
#ifdef H4_GRID_MENU
  if (profi_active) {
    menu_draw_buttons(menu_stack[menu_current_level],mask);
    return;
  }
  bool grid=menu_is_grid();
  plot_cache_set_native(false);
  int layout=grid?101:sub_is_band_range()?SUB_BAND_LAYOUT:
             menu_stack[menu_current_level]==menu_swr || menu_stack[menu_current_level]==menu_response?102:
             menu_stack[menu_current_level]==menu_theme?103:
             menu_stack[menu_current_level]==menu_mode_cable_actions?105:
             menu_stack[menu_current_level]==menu_mode_cable?106:
             (menu_stack[menu_current_level]==menu_cable_range || menu_stack[menu_current_level]==menu_save)?107:
             menu_stack[menu_current_level]==menu_mode_loss_actions?108:
             menu_stack[menu_current_level]==menu_mode_tdr_actions?111:
             menu_stack[menu_current_level]==menu_loss_length?109:
             menu_stack[menu_current_level]==menu_load_calibration?110:
             menu_stack[menu_current_level]==menu_grid_sweep?112:
             menu_stack[menu_current_level]==menu_cal?120+current_menu_get_count():
             menu_stack[menu_current_level]==menu_reset_settings || menu_stack[menu_current_level]==menu_reset_cal ||
             menu_stack[menu_current_level]==menu_reset_adv ||
             menu_stack[menu_current_level]==menu_reset_profiles || menu_stack[menu_current_level]==menu_reset_factory?113:current_menu_get_count();
  const char *title=grid?"Measurements":sub_title();
  bool full=!grid_menu_visible || menu_drawn_layout<0;
  bool geometry=full || layout!=menu_drawn_layout;
  if (full) {
    grid_menu_visible=true;
    set_area_size(0,0);
  }
  if (geometry) {
    menu_clear_gaps(grid,grid?9:current_menu_get_count(),NULL);
    menu_tile_valid=0;
    mask=(uint32_t)-1;
    menu_drawn_layout=layout;
  }
  bool header_changed=full || !menu_drawn_title || strcmp(menu_drawn_title,title)!=0;
  bool picker=menu_stack[menu_current_level]==band_picker;
  if (header_changed) {
    if (picker) {
      grid_fill(0,0,LCD_WIDTH,36,BREEZE_HEADER_BG);
      grid_fill(0,35,LCD_WIDTH,1,BREEZE_HEADER_RULE);
      breeze_header_title(title,10,320);
      breeze_header_status(true);
    } else breeze_header_begin(title,36);
    menu_drawn_title=title;
  }
  if (picker) {
    char range_label[40];
    plot_printf(range_label,sizeof(range_label),"%q" S_Hz " - %q" S_Hz,
                band_draft.start,band_draft.stop);
    bool changed=menu_tile_changed(15,0x80000000u,range_label);
    if (header_changed || changed) {
      if (!header_changed) grid_fill(0,19,330,16,BREEZE_HEADER_BG);
      int w=aa_width(&aa_font_13,range_label);
      if (w>320) w=320;
      grid_text(10+w/2,27,range_label,&aa_font_13,w,GRID_SECONDARY,BREEZE_HEADER_BG);
    }
  }
  breeze_header_status(false);
  // -1 now means compare all tiles, not clear the LCD.
  if (menu_is_grid()) grid_draw(mask);
  else sub_draw(mask);
#else
  menu_draw_buttons(menu_stack[menu_current_level],mask);
#endif
}

#if 0
static void erase_menu_buttons(void) {
  lcd_set_background(LCD_BG_COLOR);
  lcd_fill(LCD_WIDTH-MENU_BUTTON_WIDTH, 0, MENU_BUTTON_WIDTH, MENU_BUTTON_HEIGHT*MENU_BUTTON_MAX);
}
#endif

#ifdef H4_GRID_MENU
static void breeze_show_launcher(void) {
  if(file_view){
    sweep_mode=(sweep_mode&~(SWEEP_ENABLE|SWEEP_ONCE))|(file_view&(SWEEP_ENABLE|SWEEP_ONCE));
    file_view=0; // the current native range and profile were never modified
  }
  if(menu_stack[menu_current_level]==menu_cable_calibration) cable_cal_menu_abandon();
#ifdef BREEZE_LC
  if(lc_active){lc_active=false;breeze_measure_sd_finish();sweep_mode|=SWEEP_ONCE;}
#endif
  breeze_cal_restore();
  theme_menu_cancel();
  plot_cache_set_native(false);
  settings_session=false;
  ui_mode=UI_MENU;
  menu_current_level=0;
  menu_stack[0]=menu_top;
  selection=launcher_focus;
  ensure_selection();
  menu_invalidate_display();
  set_area_size(0,0);
  menu_draw(-1);
}
#endif

//  Menu mode processing
static void ui_mode_menu(void) {
  if (ui_mode == UI_MENU)
    return;

  ui_mode = UI_MENU;
#ifdef H4_GRID_MENU
  if (!profi_active) {breeze_show_launcher();return;}
  // Restore native sidebar input, including reopening the last submenu.
#endif
  set_area_size(AREA_WIDTH_NORMAL - MENU_BUTTON_WIDTH, AREA_HEIGHT_NORMAL);
  ensure_selection();
  menu_draw(-1);
}

static void ui_menu_lever(uint16_t status) {
  uint16_t count = current_menu_get_count();
#ifdef H4_GRID_MENU
  if (!profi_active) {
    if (status & EVT_BUTTON_SINGLE_CLICK) {
      if ((unsigned)selection < count) menu_invoke(selection);
      else ui_mode_normal();
      return;
    }
    do {
      int old = selection;
      do {
        if (status & EVT_UP) selection = (selection < 0 || selection >= count-1) ? 0 : selection+1;
        else if (status & EVT_DOWN) selection = selection <= 0 ? count-1 : selection-1;
        else break;
      } while ((menu_is_grid() && !launcher_available(selection)) || cal_pick_disabled(current_menu_item(selection)) || loss_menu_disabled(current_menu_item(selection)) || calibration_disabled(current_menu_item(selection)) ||
               (selection==2 && menu_stack[menu_current_level]==menu_response &&
                mode_active==H4_MODE_ANTENNA_ANALYSIS && antenna_graph()==3));
      if (!(status & (EVT_UP|EVT_DOWN))) break;
      menu_draw(menu_selection_mask(old) | menu_selection_mask(selection));
      chThdSleepMilliseconds(100);
    } while ((status = btn_wait_release()) != 0);
    return;
  }
#endif
  if (status & EVT_BUTTON_SINGLE_CLICK) {
    if ((uint16_t)selection >= count)
      ui_mode_normal();
    else
      menu_invoke(selection);
    return;
  }

  do {
    uint32_t mask = selection >= 0 ? 1u << selection : 0u;
    if (status & EVT_UP  ) selection++;
    if (status & EVT_DOWN) selection--;
    // close menu if no menu item
    if ((uint16_t)selection >= count){
      ui_mode_normal();
      return;
}
    menu_draw(mask|(1<<selection));
    chThdSleepMilliseconds(100);
  } while ((status = btn_wait_release()) != 0);
}

static void ui_menu_touch(int touch_x, int touch_y) {
#ifdef H4_GRID_MENU
  if (!profi_active) {
    int i = menu_is_grid() ? grid_hit_test(touch_x,touch_y) : sub_hit_test(touch_x,touch_y,current_menu_get_count());
    if (i >= 0 && (!menu_is_grid() || launcher_available(i)) && !cal_pick_disabled(current_menu_item(i)) && !loss_menu_disabled(current_menu_item(i)) && !calibration_disabled(current_menu_item(i)) &&
        !(i==2 && menu_stack[menu_current_level]==menu_response &&
          mode_active==H4_MODE_ANTENNA_ANALYSIS && antenna_graph()==3)) {
      int old = selection;
      selection = i;
      menu_draw(menu_selection_mask(old) | menu_selection_mask(i));
      touch_wait_release();
      selection = -1;
      menu_invoke(i);
    } else touch_wait_release(); // Gaps do not trigger actions.
    return;
  }
#endif
  if (LCD_WIDTH-MENU_BUTTON_WIDTH < touch_x) {
    int i = (touch_y - MENU_BUTTON_Y_OFFSET) / menu_button_height;
    if ((uint32_t)i < (uint32_t)current_menu_get_count()) {
      uint32_t mask = (1u<<i) | (selection >= 0 ? 1u<<selection : 0u);
      selection = i;
      menu_draw(mask);
      touch_wait_release();
      selection = -1;
      menu_invoke(i);
      return;
    }
  }
  touch_wait_release();
  ui_mode_normal();
}
//====================================== end menu processing ==========================================


//=====================================================================================================
//                                  KEYBOARD macros, variables
//=====================================================================================================

//=====================================================================================================
// KEYBOARD functions
//=====================================================================================================
enum {NUM_KEYBOARD, TXT_KEYBOARD};

// Keyboard size and position data
#ifdef H4_GRID_MENU
#define H4_KEY_Y 96
#define H4_KEY_H 55
#define H4_KEY_CLEAR_X 282
#define H4_KEY_CANCEL_X 380
#define H4_KEY_HEADER_Y 48
#define H4_KEY_HEADER_H 36
static const keypad_pos_t key_pos[] = {
  [NUM_KEYBOARD] = {0, H4_KEY_Y, LCD_WIDTH/4, H4_KEY_H},
  [TXT_KEYBOARD] = {0, H4_KEY_Y, LCD_WIDTH/10, H4_KEY_H}
};
#endif
static const keypad_pos_t native_key_pos[] = {
  [NUM_KEYBOARD] = {KP_X_OFFSET, KP_Y_OFFSET, KP_WIDTH, KP_HEIGHT},
  [TXT_KEYBOARD] = {KPF_X_OFFSET, KPF_Y_OFFSET, KPF_WIDTH, KPF_HEIGHT}
};
static const keypad_pos_t *active_key_pos(void) {
#ifdef H4_GRID_MENU
  if (!profi_active) return key_pos;
#endif
  return native_key_pos;
}

static const keypads_t keypads_freq[] = {
  { 16, NUM_KEYBOARD },     // 16 buttons NUM keyboard (4x4 size)
  { 0x13, KP_PERIOD },
  { 0x03, KP_0 },           // 7 8 9 G
  { 0x02, KP_1 },           // 4 5 6 M
  { 0x12, KP_2 },           // 1 2 3 k
  { 0x22, KP_3 },           // 0 . < x
  { 0x01, KP_4 },
  { 0x11, KP_5 },
  { 0x21, KP_6 },
  { 0x00, KP_7 },
  { 0x10, KP_8 },
  { 0x20, KP_9 },
  { 0x30, KP_G },
  { 0x31, KP_M },
  { 0x32, KP_k },
  { 0x33, KP_X1 },
  { 0x23, KP_BS }
};

static const keypads_t keypads_ufloat[] = { //
  { 16, NUM_KEYBOARD },     // 13 + 3 buttons NUM keyboard (4x4 size)
  { 0x13, KP_PERIOD },
  { 0x03, KP_0 },           // 7 8 9
  { 0x02, KP_1 },           // 4 5 6
  { 0x12, KP_2 },           // 1 2 3
  { 0x22, KP_3 },           // 0 . < x
  { 0x01, KP_4 },
  { 0x11, KP_5 },
  { 0x21, KP_6 },
  { 0x00, KP_7 },
  { 0x10, KP_8 },
  { 0x20, KP_9 },
  { 0x33, KP_ENTER },
  { 0x23, KP_BS },
  { 0x30, KP_EMPTY },
  { 0x31, KP_EMPTY },
  { 0x32, KP_EMPTY },
};

static const keypads_t keypads_percent[] = { //
  { 16, NUM_KEYBOARD },     // 13 + 3 buttons NUM keyboard (4x4 size)
  { 0x13, KP_PERIOD },
  { 0x03, KP_0 },           // 7 8 9
  { 0x02, KP_1 },           // 4 5 6
  { 0x12, KP_2 },           // 1 2 3
  { 0x22, KP_3 },           // 0 . < %
  { 0x01, KP_4 },
  { 0x11, KP_5 },
  { 0x21, KP_6 },
  { 0x00, KP_7 },
  { 0x10, KP_8 },
  { 0x20, KP_9 },
  { 0x33, KP_PERCENT },
  { 0x23, KP_BS },
  { 0x30, KP_EMPTY },
  { 0x31, KP_EMPTY },
  { 0x32, KP_EMPTY },
};

#ifdef H4_GRID_MENU
#define KP_CABLE 254u
// Same numeric keys; the two right-column actions occupy two rows each.
static const keypads_t keypads_cable_vf[] = {
  {14, NUM_KEYBOARD},
  {0x13,KP_PERIOD},{0x03,KP_0},{0x02,KP_1},{0x12,KP_2},{0x22,KP_3},
  {0x01,KP_4},{0x11,KP_5},{0x21,KP_6},{0x00,KP_7},{0x10,KP_8},{0x20,KP_9},
  {0x30,KP_CABLE},{0x32,KP_PERCENT},{0x23,KP_BS}
};
static const keypads_t keypads_cable_len[] = {
  {13, NUM_KEYBOARD},
  {0x13,KP_PERIOD},{0x03,KP_0},{0x02,KP_1},{0x12,KP_2},{0x22,KP_3},
  {0x01,KP_4},{0x11,KP_5},{0x21,KP_6},{0x00,KP_7},{0x10,KP_8},{0x20,KP_9},
  {0x33,KP_X1},{0x23,KP_BS}
};
#endif

static const keypads_t keypads_float[] = {
  { 16, NUM_KEYBOARD },     // 14 + 2 buttons NUM keyboard (4x4 size)
  { 0x13, KP_PERIOD },
  { 0x03, KP_0 },           // 7 8 9
  { 0x02, KP_1 },           // 4 5 6
  { 0x12, KP_2 },           // 1 2 3 -
  { 0x22, KP_3 },           // 0 . < x
  { 0x01, KP_4 },
  { 0x11, KP_5 },
  { 0x21, KP_6 },
  { 0x00, KP_7 },
  { 0x10, KP_8 },
  { 0x20, KP_9 },
  { 0x32, KP_MINUS },
  { 0x33, KP_ENTER },
  { 0x23, KP_BS },
  { 0x30, KP_EMPTY },
  { 0x31, KP_EMPTY },
};

static const keypads_t keypads_mfloat[] = {
  { 16, NUM_KEYBOARD },     // 16 buttons NUM keyboard (4x4 size)
  { 0x13, KP_PERIOD },
  { 0x03, KP_0 },           // 7 8 9 u
  { 0x02, KP_1 },           // 4 5 6 m
  { 0x12, KP_2 },           // 1 2 3 -
  { 0x22, KP_3 },           // 0 . < x
  { 0x01, KP_4 },
  { 0x11, KP_5 },
  { 0x21, KP_6 },
  { 0x00, KP_7 },
  { 0x10, KP_8 },
  { 0x20, KP_9 },
  { 0x30, KP_u },
  { 0x31, KP_m },
  { 0x32, KP_MINUS },
  { 0x33, KP_ENTER },
  { 0x23, KP_BS }
};

static const keypads_t keypads_mkufloat[] = {
  { 16, NUM_KEYBOARD },     // 15 + 1 buttons NUM keyboard (4x4 size)
  { 0x13, KP_PERIOD },
  { 0x03, KP_0 },           // 7 8 9
  { 0x02, KP_1 },           // 4 5 6 m
  { 0x12, KP_2 },           // 1 2 3 k
  { 0x22, KP_3 },           // 0 . < x
  { 0x01, KP_4 },
  { 0x11, KP_5 },
  { 0x21, KP_6 },
  { 0x00, KP_7 },
  { 0x10, KP_8 },
  { 0x20, KP_9 },
  { 0x31, KP_m },
  { 0x32, KP_k },
  { 0x33, KP_X1 },
  { 0x23, KP_BS },
  { 0x30, KP_EMPTY },
};

static const keypads_t keypads_nfloat[] = {
  { 16, NUM_KEYBOARD },     // 16 buttons NUM keyboard (4x4 size)
  { 0x13, KP_PERIOD },
  { 0x03, KP_0 },           // 7 8 9 u
  { 0x02, KP_1 },           // 4 5 6 n
  { 0x12, KP_2 },           // 1 2 3 p
  { 0x22, KP_3 },           // 0 . < -
  { 0x01, KP_4 },
  { 0x11, KP_5 },
  { 0x21, KP_6 },
  { 0x00, KP_7 },
  { 0x10, KP_8 },
  { 0x20, KP_9 },
  { 0x30, KP_u },
  { 0x31, KP_n },
  { 0x32, KP_p },
  { 0x33, KP_MINUS },
  { 0x23, KP_BS }
};

#if 0
//  ABCD keyboard
static const keypads_t keypads_text[] = {
  {40, TXT_KEYBOARD },   // 40 buttons TXT keyboard (10x4 size)
  {0x00, '0'}, {0x10, '1'}, {0x20, '2'}, {0x30, '3'}, {0x40, '4'}, {0x50, '5'}, {0x60, '6'}, {0x70, '7'}, {0x80, '8'}, {0x90, '9'},
  {0x01, 'A'}, {0x11, 'B'}, {0x21, 'C'}, {0x31, 'D'}, {0x41, 'E'}, {0x51, 'F'}, {0x61, 'G'}, {0x71, 'H'}, {0x81, 'I'}, {0x91, 'J'},
  {0x02, 'K'}, {0x12, 'L'}, {0x22, 'M'}, {0x32, 'N'}, {0x42, 'O'}, {0x52, 'P'}, {0x62, 'Q'}, {0x72, 'R'}, {0x82, 'S'}, {0x92, 'T'},
  {0x03, 'U'}, {0x13, 'V'}, {0x23, 'W'}, {0x33, 'X'}, {0x43, 'Y'}, {0x53, 'Z'}, {0x63, '_'}, {0x73, '-'}, {0x83, S_LARROW[0]}, {0x93, S_ENTER[0]},
};
#else
// QWERTY keyboard
static const keypads_t keypads_text[] = {
  {40, TXT_KEYBOARD },   // 40 buttons TXT keyboard (10x4 size)
  {0x00, '1'}, {0x10, '2'}, {0x20, '3'}, {0x30, '4'}, {0x40, '5'}, {0x50, '6'}, {0x60, '7'}, {0x70, '8'}, {0x80, '9'}, {0x90, '0'},
  {0x01, 'Q'}, {0x11, 'W'}, {0x21, 'E'}, {0x31, 'R'}, {0x41, 'T'}, {0x51, 'Y'}, {0x61, 'U'}, {0x71, 'I'}, {0x81, 'O'}, {0x91, 'P'},
  {0x02, 'A'}, {0x12, 'S'}, {0x22, 'D'}, {0x32, 'F'}, {0x42, 'G'}, {0x52, 'H'}, {0x62, 'J'}, {0x72, 'K'}, {0x82, 'L'}, {0x92, '_'},
  {0x03, '-'}, {0x13, 'Z'}, {0x23, 'X'}, {0x33, 'C'}, {0x43, 'V'}, {0x53, 'B'}, {0x63, 'N'}, {0x73, 'M'}, {0x83, S_LARROW[0]}, {0x93, S_ENTER[0]},
};
#endif

enum {KEYPAD_FREQ, KEYPAD_UFLOAT, KEYPAD_PERCENT, KEYPAD_FLOAT, KEYPAD_MFLOAT, KEYPAD_MKUFLOAT, KEYPAD_NFLOAT, KEYPAD_TEXT
#ifdef H4_GRID_MENU
  , KEYPAD_CABLE_VF, KEYPAD_CABLE_LEN
#endif
};
static const keypads_t *keypad_type_list[] = {
  [KEYPAD_FREQ]   = keypads_freq,   // frequency input
  [KEYPAD_UFLOAT] = keypads_ufloat, // unsigned float input
  [KEYPAD_PERCENT]= keypads_percent,// unsigned float input in percent
  [KEYPAD_FLOAT]  = keypads_float,  // signed float input
  [KEYPAD_MFLOAT]   = keypads_mfloat,  //   signed milli/micro float input
  [KEYPAD_MKUFLOAT] = keypads_mkufloat,// unsigned milli/kilo float input
  [KEYPAD_NFLOAT] = keypads_nfloat, // signed micro/nano/pico float input
  [KEYPAD_TEXT]   = keypads_text,   // text input
#ifdef H4_GRID_MENU
  [KEYPAD_CABLE_VF] = keypads_cable_vf,
  [KEYPAD_CABLE_LEN] = keypads_cable_len,
#endif
};

// Get value from keyboard functions
float keyboard_get_float(void)   {return my_atof(kp_buf);}
freq_t keyboard_get_freq(void)   {return my_atoui(kp_buf);}
uint32_t keyboard_get_uint(void) {return my_atoui(kp_buf);}
int32_t keyboard_get_int(void)   {return my_atoi(kp_buf);}

// Keyboard call back functions, allow get value for Keyboard menu button (see menu_keyboard_acb) and apply on finish input
UI_KEYBOARD_CALLBACK(input_freq) {
  if (b) {
    if (data == ST_VAR && var_freq)
      plot_printf(b->label, sizeof(b->label), "JOG STEP\n " R_LINK_COLOR "%.3q" S_Hz, var_freq);
    if (data == ST_STEP) b->p1.f = (float)get_sweep_frequency(ST_SPAN) / (sweep_points - 1);
    return;
  }
  freq_t f=keyboard_get_freq();
#ifdef H4_GRID_MENU
  if (!profi_active && (mode_active==H4_MODE_CABLE || mode_active==H4_MODE_CABLE_LOSS) && (data==ST_START || data==ST_STOP)) {
    freq_t a=data==ST_START?f:get_sweep_frequency(ST_START);
    freq_t z=data==ST_STOP?f:get_sweep_frequency(ST_STOP);
    if (a>=FREQUENCY_MIN && z<=FREQUENCY_MAX && a<z) {
      set_sweep_range(a,z);
      if (mode_active==H4_MODE_CABLE_LOSS) breeze_cal_sync(true);
    }
    return;
  }
#endif
  set_sweep_frequency(data, f);
}

UI_KEYBOARD_CALLBACK(input_var_delay) {
  (void)data;
  if (b) {
    if (current_props._var_delay)
      plot_printf(b->label, sizeof(b->label), "JOG STEP\n " R_LINK_COLOR "%F" S_SECOND, current_props._var_delay);
    return;
  }
  current_props._var_delay = keyboard_get_float();
}

// Call back functions for MT_CALLBACK type
UI_KEYBOARD_CALLBACK(input_points) {
  (void)data;
  if (b) {b->p1.u = sweep_points; return;}
  set_sweep_points(keyboard_get_uint());
}

UI_KEYBOARD_CALLBACK(input_amplitude) {
  int type = trace[current_trace].type;
  float scale = get_trace_scale(current_trace);
  float ref = get_trace_refpos(current_trace);
  float bot =  (0      - ref) * scale;
  float top =  (NGRIDY - ref) * scale;

  if (b) {
    float val = data == 0 ? top : bot;
    if (type == TRC_SWR) val+= 1.0f;
    plot_printf(b->label, sizeof(b->label), "%s\n " R_LINK_COLOR "%.4F%s", data == 0 ? "TOP" : "BOTTOM", val, trace_info_list[type].symbol);
    return;
  }
  float value = keyboard_get_float();
  if (type == TRC_SWR) value-= 1.0f; // Hack for SWR trace!
  if (data == 0) top = value;        // top value input
  else           bot = value;        // bottom value input
  scale = (top - bot) / NGRIDY;
  ref = (top == bot) ? -value : -bot / scale;
  set_trace_scale(current_trace, scale);
  set_trace_refpos(current_trace, ref);
}

UI_KEYBOARD_CALLBACK(input_scale) {
  (void)data;
  if (b) return;
  set_trace_scale(current_trace, keyboard_get_float());
}

UI_KEYBOARD_CALLBACK(input_ref) {
  (void)data;
  if (b) return;
  set_trace_refpos(current_trace, keyboard_get_float());
}

UI_KEYBOARD_CALLBACK(input_edelay) {
  (void)data;
  if (current_trace == TRACE_INVALID) return;
  int ch = trace[current_trace].channel;
  if (b) {
    plot_printf(b->label, sizeof(b->label), "E-DELAY S%d1\n " R_LINK_COLOR "%.7F" S_SECOND, ch + 1, current_props._electrical_delay[ch]);
    return;
}
  set_electrical_delay(ch, keyboard_get_float());
}

UI_KEYBOARD_CALLBACK(input_s21_offset) {
  (void)data;
  if (b) {b->p1.f = s21_offset; return;}
  set_s21_offset(keyboard_get_float());
}

UI_KEYBOARD_CALLBACK(input_velocity) {
  (void)data;
  if (b) {b->p1.u = velocity_factor; return;}
  uint32_t vf=keyboard_get_uint();
#ifdef H4_GRID_MENU
  if (!profi_active && mode_active==H4_MODE_CABLE && (vf==0 || vf>100)) return;
#endif
  velocity_factor = vf;
}

#ifdef H4_GRID_MENU
static void input_cable_vf(uint16_t data,button_t *b) {
  (void)data;
  h4_mode_range *r=h4_mode_range_for(mode_active==H4_MODE_CABLE_LOSS || mode_active==H4_MODE_TDR?mode_active:H4_MODE_CABLE);
  if (b) {b->p1.f=h4_cable_vf_percent(velocity_factor,r);return;}
  unsigned tenth=cable_vf_input_tenth(kp_buf);
  if (!tenth) return;
  velocity_factor=tenth/10u;
  r->vf=velocity_factor;r->expansion=tenth%10u;
}
#endif

#ifdef __S11_CABLE_MEASURE__
extern float real_cable_len;
UI_KEYBOARD_CALLBACK(input_cable_len) {
  (void)data;
  if (b) {
    if (real_cable_len == 0.0f) return;
    plot_printf(b->label, sizeof(b->label), "%s\n " R_LINK_COLOR "%.4F%s", "CABLE LENGTH", real_cable_len, S_METRE);
    return;
  }
  float len=keyboard_get_float();
#ifdef H4_GRID_MENU
  if (!profi_active && (mode_active==H4_MODE_CABLE || mode_active==H4_MODE_CABLE_LOSS) && !(len>0 && len<=1e9f)) return;
  if (!profi_active && mode_active==H4_MODE_CABLE_LOSS && len<0.001f) return;
#endif
  real_cable_len = len;
}
#endif

UI_KEYBOARD_CALLBACK(input_xtal) {
  (void)data;
  if (b) {b->p1.u = config._xtal_freq; return;}
  si5351_set_tcxo(keyboard_get_uint());
}

UI_KEYBOARD_CALLBACK(input_harmonic) {
  (void)data;
  if (b) {b->p1.u = config._harmonic_freq_threshold; return;}
  config._harmonic_freq_threshold = keyboard_get_uint();
}

UI_KEYBOARD_CALLBACK(input_vbat) {
  (void)data;
  if (b) {b->p1.u = config._vbat_offset; return;}
  config._vbat_offset = keyboard_get_uint();
}

#ifdef __S21_MEASURE__
UI_KEYBOARD_CALLBACK(input_measure_r) {
  (void)data;
  if (b) {b->p1.f = config._measure_r; return;}
  config._measure_r = keyboard_get_float();
}
#endif

#ifdef __VNA_Z_RENORMALIZATION__
UI_KEYBOARD_CALLBACK(input_portz) {
  if (b) {b->p1.f = data ? current_props._cal_load_r : current_props._portz; return;}
  if (data) current_props._cal_load_r = keyboard_get_float();
  else      current_props._portz = keyboard_get_float();
}
#endif

#ifdef __USE_RTC__
UI_KEYBOARD_CALLBACK(input_date_time) {
  if (b) return;
  int i = 0;
  uint32_t  dt_buf[2];
  dt_buf[0] = rtc_get_tr_bcd(); // TR should be read first for sync
  dt_buf[1] = rtc_get_dr_bcd(); // DR should be read second
  //            0    1   2       4      5     6
  // time[] ={sec, min, hr, 0, day, month, year, 0}
  uint8_t   *time = (uint8_t*)dt_buf;
  for (; i < 6 && kp_buf[i]!=0; i++) kp_buf[i]-= '0';
  for (; i < 6                ; i++) kp_buf[i] =   0;
  for (i = 0; i < 3; i++) kp_buf[i] = (kp_buf[2*i]<<4) | kp_buf[2*i+1]; // BCD format
  if (data == KM_RTC_DATE) {
    // Month limit 1 - 12 (in BCD)
         if (kp_buf[1] <    1) kp_buf[1] =    1;
    else if (kp_buf[1] > 0x12) kp_buf[1] = 0x12;
    // Day limit (depend from month):
    int day_max = 28 + ((0b11101100000000000010111110111011001100>>(kp_buf[1]<<1))&3);
    day_max = ((day_max/10)<<4)|(day_max%10); // to BCD
         if (kp_buf[2] <  1)      kp_buf[2] = 1;
    else if (kp_buf[2] > day_max) kp_buf[2] = day_max;
    time[6] = kp_buf[0]; // year
    time[5] = kp_buf[1]; // month
    time[4] = kp_buf[2]; // day
  }
  else {
    // Hour limit 0 - 23, min limit 0 - 59, sec limit 0 - 59 (in BCD)
    if (kp_buf[0] > 0x23) kp_buf[0] = 0x23;
    if (kp_buf[1] > 0x59) kp_buf[1] = 0x59;
    if (kp_buf[2] > 0x59) kp_buf[2] = 0x59;
    time[2] = kp_buf[0]; // hour
    time[1] = kp_buf[1]; // min
    time[0] = kp_buf[2]; // sec
  }
  rtc_set_time(dt_buf[1], dt_buf[0]);
}

UI_KEYBOARD_CALLBACK(input_rtc_cal) {
  (void)data;
  if (b) {
    b->p1.f = rtc_get_cal();
    return;
  }
  rtc_set_cal(keyboard_get_float());
}
#endif

#ifdef __USE_SD_CARD__
UI_KEYBOARD_CALLBACK(input_filename) {
  if (b) return;
  ui_save_file(kp_buf, data);
}
#endif

#ifdef H4_GRID_MENU
static void input_band_range(uint16_t data, button_t *b) {
  if (b) {
    if (data==KM_BAND_EXPANSION)
      plot_printf(b->label,sizeof(b->label),"Expansion\n%u%%",band_expansion);
    else plot_printf(b->label,sizeof(b->label),"%s\n%q" S_Hz,
                     data==KM_BAND_START?"Start":"Stop",
                     data==KM_BAND_START?band_draft.start:band_draft.stop);
    return;
  }
  uint32_t value;
  // Frequency keypad leaves a decimal fraction when entering e.g. 7.123M.
  // After applying the multiplier, accept only the integer Hz portion.
  char *dot=strchr(kp_buf,'.');
  if (dot) {
    // Reject a fractional percentage rather than silently rounding it.
    if (data==KM_BAND_EXPANSION) {
      for (char *p=dot+1;*p;++p) if (*p!='0') {band_input_error=true; return;}
    }
    *dot=0;
  }
  band_input_error=!h4_band_uint(kp_buf,data==KM_BAND_EXPANSION?H4_BAND_EXP_MAX:FREQUENCY_MAX,&value);
  if (band_input_error) return;
  if (data==KM_BAND_EXPANSION) {
    unsigned old=band_expansion;
    band_expansion=value;
    if (band_mask && !band_auto_range()) {
      band_expansion=old;
      band_input_error=true;
    }
  } else if (value>=FREQUENCY_MIN) {
    if (data==KM_BAND_START) band_draft.start=value; else band_draft.stop=value;
    band_manual=true;
  } else band_input_error=true;
}
#endif

const keypads_list keypads_mode_tbl[KM_NONE] = {
#ifdef H4_GRID_MENU
[KM_SET_MIN]        = {KEYPAD_FLOAT, 0, "Set MIN", NULL},
[KM_SET_MAX]        = {KEYPAD_FLOAT, 0, "Set MAX", NULL},
[KM_CABLE_VF]       = {KEYPAD_CABLE_VF, 0, "Velocity factor", input_cable_vf},
[KM_CABLE_LEN]      = {KEYPAD_CABLE_LEN,0, "Cable length", input_cable_len},
[KM_BAND_EXPANSION] = {KEYPAD_PERCENT, KM_BAND_EXPANSION, "EXPANSION", input_band_range},
[KM_BAND_START] = {KEYPAD_FREQ, KM_BAND_START, "BAND START", input_band_range},
[KM_BAND_STOP] = {KEYPAD_FREQ, KM_BAND_STOP, "BAND STOP", input_band_range},
#endif
//                      key format     data for cb    text at bottom        callback function
[KM_START]           = {KEYPAD_FREQ,   ST_START,      "START",              input_freq     }, // start
[KM_STOP]            = {KEYPAD_FREQ,   ST_STOP,       "STOP",               input_freq     }, // stop
[KM_CENTER]          = {KEYPAD_FREQ,   ST_CENTER,     "CENTER",             input_freq     }, // center
[KM_SPAN]            = {KEYPAD_FREQ,   ST_SPAN,       "SPAN",               input_freq     }, // span
[KM_CW]              = {KEYPAD_FREQ,   ST_CW,         "CW FREQ",            input_freq     }, // cw freq
[KM_STEP]            = {KEYPAD_FREQ,   ST_STEP,       "FREQ STEP",          input_freq     }, // freq as point step
[KM_VAR]             = {KEYPAD_FREQ,   ST_VAR,        "JOG STEP",           input_freq     }, // VAR freq step
[KM_POINTS]          = {KEYPAD_UFLOAT, 0,             "POINTS",             input_points   }, // Points num
[KM_TOP]             = {KEYPAD_MFLOAT, 0,             "TOP",                input_amplitude}, // top graph value
[KM_nTOP]            = {KEYPAD_NFLOAT, 0,             "TOP",                input_amplitude}, // top graph value
[KM_BOTTOM]          = {KEYPAD_MFLOAT, 1,             "BOTTOM",             input_amplitude}, // bottom graph value
[KM_nBOTTOM]         = {KEYPAD_NFLOAT, 1,             "BOTTOM",             input_amplitude}, // bottom graph value
[KM_SCALE]           = {KEYPAD_UFLOAT, KM_SCALE,      "SCALE",              input_scale    }, // scale
[KM_nSCALE]          = {KEYPAD_NFLOAT, KM_nSCALE,     "SCALE",              input_scale    }, // nano / pico scale value
[KM_REFPOS]          = {KEYPAD_FLOAT,  0,             "REFPOS",             input_ref      }, // refpos
[KM_EDELAY]          = {KEYPAD_NFLOAT, 0,             "E-DELAY",            input_edelay   }, // electrical delay
[KM_VAR_DELAY]       = {KEYPAD_NFLOAT, 0,             "JOG STEP",           input_var_delay}, // VAR electrical delay
[KM_S21OFFSET]       = {KEYPAD_FLOAT,  0,             "S21 OFFSET",         input_s21_offset},// S21 level offset
[KM_VELOCITY_FACTOR] = {KEYPAD_PERCENT,0,             "VELOCITY%%",         input_velocity }, // velocity factor
#ifdef __S11_CABLE_MEASURE__
[KM_ACTUAL_CABLE_LEN]= {KEYPAD_MKUFLOAT,0,            "CABLE LENGTH",       input_cable_len}, // real cable length input for VF calculation
#endif
[KM_XTAL]            = {KEYPAD_FREQ,   0,             "TCXO 26M" S_Hz,      input_xtal     }, // XTAL frequency
[KM_THRESHOLD]       = {KEYPAD_FREQ,   0,             "THRESHOLD",          input_harmonic }, // Harmonic threshold frequency
[KM_VBAT]            = {KEYPAD_UFLOAT, 0,             "BAT OFFSET",         input_vbat     }, // Vbat offset input in mV
#ifdef __S21_MEASURE__
[KM_MEASURE_R]       = {KEYPAD_UFLOAT, 0,             "MEASURE Rl",         input_measure_r}, // CH0 port impedance in Om
#endif
#ifdef __VNA_Z_RENORMALIZATION__
[KM_Z_PORT]          = {KEYPAD_UFLOAT, 0,             "PORT Z 50" S_RARROW, input_portz    }, // Port Z renormalization impedance
[KM_CAL_LOAD_R]      = {KEYPAD_UFLOAT, 1,             "STANDARD\n LOAD R",  input_portz    }, // Calibration standard load R
#endif
#ifdef __USE_RTC__
[KM_RTC_DATE]        = {KEYPAD_UFLOAT, KM_RTC_DATE,   "SET DATE\nYY MM DD", input_date_time}, // Date
[KM_RTC_TIME]        = {KEYPAD_UFLOAT, KM_RTC_TIME,   "SET TIME\nHH MM SS", input_date_time}, // Time
[KM_RTC_CAL]         = {KEYPAD_FLOAT,  0,             "RTC CAL",            input_rtc_cal  }, // RTC calibration in ppm
#endif
#ifdef __USE_SD_CARD__
[KM_S1P_NAME]        = {KEYPAD_TEXT,   FMT_S1P_FILE,  "S1P",                input_filename }, // s1p filename
[KM_S2P_NAME]        = {KEYPAD_TEXT,   FMT_S2P_FILE,  "S2P",                input_filename }, // s2p filename
[KM_BMP_NAME]        = {KEYPAD_TEXT,   FMT_BMP_FILE,  "BMP",                input_filename }, // bmp filename
#ifdef __SD_CARD_DUMP_TIFF__
[KM_TIF_NAME]        = {KEYPAD_TEXT,   FMT_TIF_FILE,  "TIF",                input_filename }, // tif filename
#endif
[KM_CAL_NAME]        = {KEYPAD_TEXT,   FMT_CAL_FILE,  "CAL",                input_filename }, // cal filename
#ifdef __SD_CARD_DUMP_FIRMWARE__
[KM_BIN_NAME]        = {KEYPAD_TEXT,   FMT_BIN_FILE,  "BIN",                input_filename }, // bin filename
#endif
#endif
};

// Keyboard callback function for UI button
void ui_keyboard_cb(uint16_t data, button_t *b) {
  const keyboard_cb_t cb = keypads_mode_tbl[data].cb;
  if (cb) cb(keypads_mode_tbl[data].data, b);
}

#ifdef H4_GRID_MENU
// Keep the existing key codes and input callbacks. Only their presentation changes.
static const char *h4_key_label(unsigned ch, char text[2]) {
  if (keypads->type == TXT_KEYBOARD) {
    if (ch == (unsigned char)S_ENTER[0]) return "OK";
    if (ch == (unsigned char)S_LARROW[0]) return S_LARROW;
    text[0]=(char)ch; text[1]=0; return text;
  }
  if (ch <= KP_9) {text[0]='0'+ch; text[1]=0; return text;}
  switch(ch) {
  case KP_PERIOD: return ".";
  case KP_MINUS: return "-";
  case KP_BS: return S_LARROW;
  case KP_k: return keypads == keypads_freq ? "kHz" : "k";
  case KP_M: return "MHz";
  case KP_G: return "GHz";
  case KP_m: return "m";
  case KP_u: return S_MICRO;
  case KP_n: return "n";
  case KP_p: return "p";
  case KP_X1: return keypads == keypads_freq ? "Hz" : "OK";
  case KP_ENTER: return "OK";
  case KP_PERCENT: return "%";
  case KP_CABLE: return "Cable";
  default: return "";
  }
}
#endif

static void keypad_draw_button(int id) {
  if (id < 0 || id >= keypads->size) return;
#ifdef H4_GRID_MENU
  if (!profi_active) {
  const keypad_pos_t *p=&active_key_pos()[keypads->type];
  unsigned ch=keypads->buttons[id].c;
  if (ch==KP_EMPTY) return;
  int x=p->x_offs+(keypads->buttons[id].pos>>4)*p->width+3;
  int y=p->y_offs+(keypads->buttons[id].pos&15)*p->height+2;
  int w=p->width-6, h=p->height-4;
  if (keypads==keypads_cable_vf && (ch==KP_CABLE || ch==KP_PERCENT)) h+=p->height;
  bool action=keypads->type==NUM_KEYBOARD ? (ch>=KP_k && ch<=KP_PERCENT) : ch==(unsigned char)S_ENTER[0];
  if (ch==KP_CABLE) action=true;
  pixel_t bg=id==selection?GRID_SELECTED:action?GRID_EXIT:GRID_TILE;
  pixel_t edge=id==selection?GRID_HIGHLIGHT:GRID_BORDER;
  int border=id==selection?2:1;
  char text[2];
  grid_fill(x,y,w,h,edge);
  grid_fill(x+border,y+border,w-2*border,h-2*border,bg);
  grid_text(x+w/2,y+h/2,h4_key_label(ch,text),&aa_font_22,w-8,GRID_TEXT,bg);
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
  return;
  }
#endif
  button_t button;
  button.fg = LCD_MENU_TEXT_COLOR;

  if (id == selection) {
    button.bg = LCD_MENU_ACTIVE_COLOR;
    button.border = KEYBOARD_BUTTON_BORDER|BUTTON_BORDER_FALLING;
  } else{
    button.bg = LCD_MENU_COLOR;
    button.border = KEYBOARD_BUTTON_BORDER|BUTTON_BORDER_RISE;
  }

  const keypad_pos_t *p = &active_key_pos()[keypads->type];
  int x = p->x_offs + (keypads->buttons[id].pos>> 4) * p->width;
  int y = p->y_offs + (keypads->buttons[id].pos&0xF) * p->height;
  ui_draw_button(x, y, p->width, p->height, &button);
  uint8_t ch = keypads->buttons[id].c;
  if (ch == KP_EMPTY) return;
  if (keypads->type == NUM_KEYBOARD) {
    lcd_drawfont(ch,
                     x + (KP_WIDTH - NUM_FONT_GET_WIDTH) / 2,
                     y + (KP_HEIGHT - NUM_FONT_GET_HEIGHT) / 2);
  } else {
#if 0
    lcd_drawchar(ch,
                     x + (KPF_WIDTH - FONT_WIDTH) / 2,
                     y + (KPF_HEIGHT - FONT_GET_HEIGHT) / 2);
#else
    lcd_drawchar_size(ch,
                     x + KPF_WIDTH/2 - FONT_WIDTH + 1,
                     y + KPF_HEIGHT/2 - FONT_GET_HEIGHT, 2);
#endif
  }

}

static void draw_keypad(void) {
  for(int i = 0; i < keypads->size; i++)
    keypad_draw_button(i);
}

static int period_pos(void) {int j; for (j = 0; kp_buf[j] && kp_buf[j] != '.'; j++); return j;}

static void draw_numeric_area_frame(void) {
#ifdef H4_GRID_MENU
  if (!profi_active) {
  char title[48];
  sub_pretty_label(title,sizeof(title),keypads_mode_tbl[keypad_mode].name,true,true);
  breeze_header_begin(title,36);
  grid_fill(H4_KEY_CLEAR_X,H4_KEY_HEADER_Y,92,H4_KEY_HEADER_H,GRID_TILE);
  grid_text(H4_KEY_CLEAR_X+46,66,"Clear",&aa_font_22,84,GRID_TEXT,GRID_TILE);
  grid_fill(H4_KEY_CANCEL_X,H4_KEY_HEADER_Y,94,H4_KEY_HEADER_H,GRID_EXIT);
  grid_text(H4_KEY_CANCEL_X+47,66,"Cancel",&aa_font_22,86,GRID_TEXT,GRID_EXIT);
  grid_fill(6,42,270,48,GRID_BORDER);
  grid_fill(7,43,268,46,GRID_TILE);
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
  return;
  }
#endif
  lcd_set_colors(LCD_INPUT_TEXT_COLOR, LCD_INPUT_BG_COLOR);
  lcd_fill(0, LCD_HEIGHT-NUM_INPUT_HEIGHT, LCD_WIDTH, NUM_INPUT_HEIGHT);
  const char *label = keypads_mode_tbl[keypad_mode].name;
  int lines = get_lines_count(label);
  lcd_drawstring(10, LCD_HEIGHT-(FONT_STR_HEIGHT * lines + NUM_INPUT_HEIGHT)/2, label);

}

static void draw_numeric_input(const char *buf) {
#ifdef H4_GRID_MENU
  if (!profi_active) {
  // Redraw just the input field; a long filename shows its trailing characters.
  const aa_font_t *font=&aa_font_22;
  const char *p=buf;
  int w=aa_width(font,p);
  while (w>254 && *p) w-=aa_glyph(font,(unsigned char)*p++)->width;
  grid_fill(8,44,266,44,GRID_TILE);
  if (!*p) grid_text(141,66,keypads->type==TXT_KEYBOARD?"Enter filename":"Enter value",&aa_font_17,254,GRID_SECONDARY,GRID_TILE);
  else grid_text(267-w+w/2,66,p,font,w,GRID_TEXT,GRID_TILE);
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
  return;
  }
#endif
  uint16_t x = 14 + FONT_STR_WIDTH(12), space;
  uint16_t y = LCD_HEIGHT-(NUM_FONT_GET_HEIGHT+NUM_INPUT_HEIGHT)/2;
  uint32_t xsim;
#ifdef __USE_RTC__
  if ((keypad_mode==KM_RTC_DATE || keypad_mode==KM_RTC_TIME))
    xsim = 0b01010100;
  else
#endif
    xsim = (0b00100100100100100 >>(2-(period_pos()%3)))&(~1);
  lcd_set_colors(LCD_INPUT_TEXT_COLOR, LCD_INPUT_BG_COLOR);
  while(*buf) {
    int c = *buf++;
         if (c == '.'){c = KP_PERIOD;xsim<<=4;}
    else if (c == '-'){c = KP_MINUS; xsim&=~3;}
    else if (c >= '0' && c <= '9') c-= '0';
    else continue;
    // Add space before char
    space = 2 + 10 * (xsim & 1);
    xsim>>=1;
    lcd_fill(x, y, space, NUM_FONT_GET_HEIGHT);
    x+=space;
    lcd_drawfont(c, x, y);
    x+=NUM_FONT_GET_WIDTH;
  }
  lcd_fill(x, y, NUM_FONT_GET_WIDTH+2+10, NUM_FONT_GET_HEIGHT);

}

static void draw_text_input(const char *buf) {
#ifdef H4_GRID_MENU
  if (!profi_active) {
  draw_numeric_input(buf);
  return;
  }
#endif
  lcd_set_colors(LCD_INPUT_TEXT_COLOR, LCD_INPUT_BG_COLOR);
#if 0
  uint16_t x = 14 + FONT_STR_WIDTH(5);
  uint16_t y = LCD_HEIGHT-(FONT_GET_HEIGHT + NUM_INPUT_HEIGHT)/2;
  lcd_fill(x, y, FONT_STR_WIDTH(20), FONT_GET_HEIGHT);
  lcd_printf(x, y, buf);
#else
  int n = 2;
  uint16_t x = 14 + FONT_STR_WIDTH(5);
  uint16_t y = LCD_HEIGHT-(FONT_GET_HEIGHT*n + NUM_INPUT_HEIGHT)/2;
  lcd_fill(x, y, FONT_STR_WIDTH(20) * n, FONT_GET_HEIGHT*n);
  lcd_drawstring_size(buf, x, y, n);
#endif

}

//=====================================================================================================
//                                     Keyboard UI processing
//=====================================================================================================
enum {K_CONTINUE = 0, K_DONE, K_CANCEL};
static int num_keypad_click(int c, int kp_index) {
  if (c >= KP_k && c <= KP_PERCENT) {
    if (kp_index == 0)
      return K_CANCEL;
    if (c >= KP_k && c <= KP_G) {        // Apply k, M, G input (add zeroes and shift . right)
      uint16_t scale = c - KP_k + 1;
      scale+= (scale<<1);
      int i = period_pos();
      // Do not silently drop multiplier digits or enter a zero-count do/while.
      if (scale + i > NUMINPUT_LEN) return K_CONTINUE;
      while (scale--) {
        char v = kp_buf[i+1]; if (v == 0 || kp_buf[i] == 0) {v = '0'; kp_buf[i+2] = 0;}
        kp_buf[i+1] = kp_buf[i];
        kp_buf[i++] = v;
      }
    } else if (c >= KP_m && c <= KP_p) { // Apply m, u, n, p input (add format at end for atof function)
      const char prefix[] = {'m', 'u', 'n', 'p'};
      kp_buf[kp_index  ] = prefix[c - KP_m];
      kp_buf[kp_index+1] = 0;
    }
    return K_DONE;
  }
#ifdef __USE_RTC__
  int maxlength = (keypad_mode==KM_RTC_DATE || keypad_mode==KM_RTC_TIME) ? 6 : NUMINPUT_LEN;
#else
  int maxlength = NUMINPUT_LEN;
#endif
  if (c == KP_BS) {
    if (kp_index == 0) return K_CANCEL;
      --kp_index;
  } else if (c == KP_MINUS) {
    int i;
    if (kp_buf[0] == '-') {for (i = 0; i < NUMINPUT_LEN; i++) kp_buf[i] = kp_buf[i+1]; --kp_index;}
    else                  {for (i = NUMINPUT_LEN; i > 0; i--) kp_buf[i] = kp_buf[i-1]; kp_buf[0] = '-'; if (kp_index < maxlength) ++kp_index;}
  } else if (kp_index < maxlength) {
    if (c <= KP_9) {
#ifdef H4_GRID_MENU
      if (keypads==keypads_cable_vf && kp_index>period_pos()+1) return K_CONTINUE;
#endif
      kp_buf[kp_index++] = '0' + c;
    }
    else if (c == KP_PERIOD && kp_index == period_pos() && maxlength == NUMINPUT_LEN) // append period if there are no period and for num input (skip for date/time)
      kp_buf[kp_index++] = '.';
  }
  kp_buf[kp_index] = '\0';
  draw_numeric_input(kp_buf);
  return K_CONTINUE;
}

static int txt_keypad_click(int c, int kp_index) {
  if (c == S_ENTER[0]) {  // Enter
    return kp_index == 0 ? K_CANCEL : K_DONE;
  }
  if (c == S_LARROW[0]) { // Backspace
    if (kp_index == 0)
      return K_CANCEL;
    --kp_index;
  } else if (kp_index < TXTINPUT_LEN) { // any other text input
    kp_buf[kp_index++] = c;
  }
  kp_buf[kp_index] = '\0';
  draw_text_input(kp_buf);
  return K_CONTINUE;
}

static void ui_mode_keypad(int mode) {
  if (ui_mode == UI_KEYPAD)
    return;
#ifdef H4_GRID_MENU
  keypad_from_menu=!profi_active && ui_mode==UI_MENU;
  keypad_menu_focus=selection;
  menu_invalidate_display();
#endif
  ui_mode = UI_KEYPAD;
  set_area_size(0, 0);
#ifdef H4_GRID_MENU
  if (!profi_active) grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,GRID_BG);
#endif
  // keypads array
  keypad_mode = mode;
  keypads = keypad_type_list[keypads_mode_tbl[mode].keypad_type];
  selection = -1;
  kp_buf[0] = 0;
//menu_draw(-1);
  draw_keypad();
  draw_numeric_area_frame();
#ifdef H4_GRID_MENU
  if (!profi_active) draw_numeric_input(kp_buf);
#endif
}

static void keypad_finish(int result) {
#ifdef H4_GRID_MENU
  if (keypad_mode==KM_SET_MIN || keypad_mode==KM_SET_MAX) {
    response_scale_keypad_done(keypad_mode==KM_SET_MAX,result==K_DONE);
    return;
  }
  // Filename entry pauses sweep before opening. Cancel must resume it, too.
  if (result==K_CANCEL && keypads->type==TXT_KEYBOARD && keyboard_temp==1) {
    if (!(sweep_mode & SWEEP_ENABLE)) toggle_sweep();
    keyboard_temp=0;
  }
#endif
  if (result==K_DONE) ui_keyboard_cb(keypad_mode,NULL);
#ifdef H4_GRID_MENU
  // File-save callbacks may intentionally leave for the plot. Respect that.
  if (ui_mode!=UI_KEYPAD) return;
  if (keypad_from_menu) {
    ui_mode=UI_MENU;
    selection=keypad_menu_focus;
    ensure_selection();
    menu_invalidate_display();
    menu_draw(-1);
    return;
  }
#endif
  ui_mode_normal();
}

#ifdef H4_GRID_MENU
#include "cable_picker.inc"
#endif

static void keypad_click(int key) {
  int c = keypads->buttons[key].c;  // !!! Use key + 1 (zero key index used or size define)
#ifdef H4_GRID_MENU
  if (keypads==keypads_cable_vf && c==KP_CABLE) {cable_picker_open();return;}
#endif
  int index = strlen(kp_buf);
  int result = keypads->type == NUM_KEYBOARD ? num_keypad_click(c, index) : txt_keypad_click(c, index);
  if (result != K_CONTINUE) keypad_finish(result);
}

static void ui_keypad_touch(int touch_x, int touch_y) {
#ifdef H4_GRID_MENU
  if (!profi_active && touch_y>=H4_KEY_HEADER_Y && touch_y<H4_KEY_HEADER_Y+H4_KEY_HEADER_H) {
    if (touch_x>=H4_KEY_CANCEL_X && touch_x<H4_KEY_CANCEL_X+94) {
      touch_wait_release(); keypad_finish(K_CANCEL); return;
    }
    if (touch_x>=H4_KEY_CLEAR_X && touch_x<H4_KEY_CLEAR_X+92) {
      touch_wait_release(); kp_buf[0]=0; draw_numeric_input(kp_buf); return;
    }
  }
#endif
  const keypad_pos_t *p = &active_key_pos()[keypads->type];
  if (touch_x < p->x_offs || touch_y < p->y_offs ||
      touch_x>=p->x_offs+p->width*(keypads->type==NUM_KEYBOARD?4:10) ||
      touch_y>=p->y_offs+4*p->height) return;
#ifdef H4_GRID_MENU
  // Gaps between visible buttons are not active.
  int dx=(touch_x-p->x_offs)%p->width, dy=(touch_y-p->y_offs)%p->height;
  if (!profi_active && keypads==keypads_cable_vf && touch_x>=p->x_offs+3*p->width) {
    // Two tall buttons have no inactive seam at the middle of either button.
    int tall_y=(touch_y-p->y_offs)%(2*p->height);
    if (dx<3 || dx>=p->width-3 || tall_y<2 || tall_y>=2*p->height-2) return;
    touch_y=p->y_offs+((touch_y-p->y_offs)/(2*p->height))*2*p->height+2;
  } else if (!profi_active && (dx<3 || dx>=p->width-3 || dy<2 || dy>=p->height-2)) return;
#endif
  // Calculate key position from touch x and y
  touch_x-= p->x_offs; touch_x/= p->width;
  touch_y-= p->y_offs; touch_y/= p->height;
  uint8_t pos = (touch_y & 0x0F) | (touch_x<<4);
  for (int i = 0; i < keypads->size; i++) {
    if (keypads->buttons[i].pos != pos) continue;
    if (keypads->buttons[i].c == KP_EMPTY) break;
    int old = selection;
    keypad_draw_button(selection = i);  // draw new focus
    keypad_draw_button(old);            // Erase old focus
    touch_wait_release();
    selection = -1;
    keypad_draw_button(i);              // erase new focus
    keypad_click(i);                    // Process input
    return;
  }
  return;
}

static void ui_keypad_lever(uint16_t status) {
  if (status == EVT_BUTTON_SINGLE_CLICK) {
    if (selection >= 0) // Process input
      keypad_click(selection);
    return;
  }
  int keypads_last_index = keypads->size - 1;
  do {
    int old = selection;
    do {
    if ((status & EVT_DOWN) && --selection < 0) selection = keypads_last_index;
    if ((status & EVT_UP)   && ++selection > keypads_last_index) selection = 0;
    } while (keypads->buttons[selection].c == KP_EMPTY); // Skip empty
    keypad_draw_button(old);
    keypad_draw_button(selection);
    chThdSleepMilliseconds(100);
  } while ((status = btn_wait_release()) != 0);
}
//==================================== end keyboard input =============================================


//=====================================================================================================
//                                 Normal plot functions
//=====================================================================================================
static void ui_mode_normal(void) {
  if (ui_mode == UI_NORMAL)
    return;
#ifdef H4_GRID_MENU
#ifdef BREEZE_LC
  if(lc_active){breeze_show_launcher();return;}
#endif
  if (settings_session) {breeze_show_launcher();return;}
  if (ui_mode==UI_TUNE) tune_restore_range();
  if (ui_mode==UI_RESPONSE) response_restore_range();
  multi_leave();
  // No native graph is reachable from Breeze, including inherited callbacks.
  if (!profi_active) {mode_disk_save(false);breeze_show_launcher();return;}
  plot_cache_set_native(true);
#endif

  set_area_size(AREA_WIDTH_NORMAL, AREA_HEIGHT_NORMAL);
#ifdef H4_GRID_MENU
  if (grid_menu_visible) {
    grid_menu_visible = false;
    menu_invalidate_display();
    request_to_redraw(REDRAW_ALL | REDRAW_PLOT);
  }
#endif
  if (ui_mode == UI_MENU)
    request_to_draw_cells_behind_menu();
#ifdef __SD_FILE_BROWSER__
  if (ui_mode == UI_KEYPAD || ui_mode == UI_BROWSER)
    request_to_redraw(REDRAW_ALL);
#else
  if (ui_mode == UI_KEYPAD)
    request_to_redraw(REDRAW_ALL);
#endif
  ui_mode = UI_NORMAL;
}

#define MARKER_SPEEDUP  3
static void lever_move_marker(uint16_t status) {
  if (active_marker == MARKER_INVALID || !markers[active_marker].enabled) return;
  uint16_t step = 1<<MARKER_SPEEDUP;
  do {
    int idx = (int)markers[active_marker].index;
    if ((status & EVT_DOWN) && (idx-= step>>MARKER_SPEEDUP) <                0) idx = 0;
    if ((status & EVT_UP  ) && (idx+= step>>MARKER_SPEEDUP) > sweep_points - 1) idx = sweep_points-1;
    set_marker_index(active_marker, idx);
    redraw_marker(active_marker);
    step++;
  } while ((status = btn_wait_release()) != 0);
}

#ifdef UI_USE_LEVELER_SEARCH_MODE
static void lever_search_marker(int status) {
  if (active_marker == active_marker) return;
  if (status & EVT_DOWN)
    marker_search_dir(markers[active_marker].index, MK_SEARCH_LEFT);
  else if (status & EVT_UP)
    marker_search_dir(markers[active_marker].index, MK_SEARCH_RIGHT);
}
#endif

// ex. 10942 -> 10000
//      6791 ->  5000
//       341 ->   200
static freq_t step_round(freq_t v) {
  // decade step
  freq_t nx, x = 1;
  while((nx = x*10) < v) x = nx;
  // 1-2-5 step
  if (x * 2 > v) return x;
  if (x * 5 > v) return x * 2;
  return x * 5;
}

static void lever_frequency(uint16_t status) {
  uint16_t mode;
  freq_t freq;
  if (lever_mode == LM_FREQ_0) {
    if (FREQ_IS_STARTSTOP()) {mode = ST_START; freq = get_sweep_frequency(ST_START);}
    else                     {mode = ST_CENTER;freq = get_sweep_frequency(ST_CENTER);}
  } else {
    if (FREQ_IS_STARTSTOP()) {mode = ST_STOP;  freq = get_sweep_frequency(ST_STOP);}
    else                     {mode = ST_SPAN;  freq = get_sweep_frequency(ST_SPAN);}
  }
  if (mode == ST_SPAN && !var_freq) {
    if (status & EVT_UP  ) freq = step_round(freq*4 + 1);
    if (status & EVT_DOWN) freq = step_round(freq   - 1);
  } else {
    freq_t step = var_freq ? var_freq : step_round(get_sweep_frequency(ST_SPAN) / 4);
    if (status & EVT_UP  ) freq+= step;
    if (status & EVT_DOWN) freq-= step;
  }
  while (btn_wait_release() != 0);
  if (freq > FREQUENCY_MAX || freq < FREQUENCY_MIN) return;
  set_sweep_frequency(mode, freq);
}

#define STEPRATIO 0.2f
static void lever_edelay(uint16_t status) {
  int ch = current_trace != TRACE_INVALID ? trace[current_trace].channel : 0;
  float value = current_props._electrical_delay[ch];
  if (current_props._var_delay == 0.0f) {
    float ratio = value > 0 ?  STEPRATIO : -STEPRATIO;
    if (status & EVT_UP  ) value*= (1.0f + ratio);
    if (status & EVT_DOWN) value*= (1.0f - ratio);
  } else {
    if (status & EVT_UP  ) value+= current_props._var_delay;
    if (status & EVT_DOWN) value-= current_props._var_delay;
  }
  set_electrical_delay(ch, value);
  while (btn_wait_release() != 0);
}

static bool touch_pickup_marker(int touch_x, int touch_y) {
  touch_x -= OFFSETX;
  touch_y -= OFFSETY;
  int i = MARKER_INVALID, mt, m, t;
  int min_dist = MARKER_PICKUP_DISTANCE * MARKER_PICKUP_DISTANCE;
  // Search closest marker to touch position
  for (t = 0; t < TRACES_MAX; t++) {
    if (!trace[t].enabled)
      continue;
    for (m = 0; m < MARKERS_MAX; m++) {
      if (!markers[m].enabled)
        continue;
      // Get distance to marker from touch point
      int dist = distance_to_index(t, markers[m].index, touch_x, touch_y);
      if (dist < min_dist) {
        min_dist = dist;
        i  = m;
        mt = t;
      }
    }
  }
  // Marker not found
  if (i == MARKER_INVALID)
    return FALSE;
  // Marker found, set as active and start drag it
  if (active_marker != i) {
    previous_marker = active_marker;
    active_marker = i;
  }
  // Disable tracking
  props_mode&= ~TD_MARKER_TRACK;
  // Leveler mode = marker move
  select_lever_mode(LM_MARKER);
  // select trace
  set_active_trace(mt);
  // drag marker until release
  do {
    touch_position(&touch_x, &touch_y);
    int index = search_nearest_index(touch_x - OFFSETX, touch_y - OFFSETY, current_trace);
    if (index >= 0 && markers[active_marker].index != index) {
      set_marker_index(active_marker, index);
      redraw_marker(active_marker);
    } else
      chThdSleepMilliseconds(50); // Not check new position too fast
  } while (touch_check_raw()!= EVT_TOUCH_RELEASED);
  return TRUE;
}

static bool touch_lever_mode_select(int touch_x, int touch_y) {
  int mode = -1;
  if (touch_y > HEIGHT && (props_mode & DOMAIN_MODE) == DOMAIN_FREQ) // Only for frequency domain
    mode = touch_x < FREQUENCIES_XPOS2 ? LM_FREQ_0 : LM_FREQ_1;
  if (touch_y < UI_MARKER_Y0)
    mode = (touch_x < (LCD_WIDTH / 2) && get_electrical_delay() != 0.0f) ? LM_EDELAY : LM_MARKER;
  if (mode == -1) return FALSE;

  touch_wait_release();
  // Check already selected
  if (select_lever_mode(mode)) return TRUE;
  // Call keyboard for enter
  switch(mode) {
    case LM_FREQ_0: ui_mode_keypad(FREQ_IS_CENTERSPAN() ? KM_CENTER : KM_START); break;
    case LM_FREQ_1: ui_mode_keypad(FREQ_IS_CENTERSPAN() ? KM_SPAN   : KM_STOP ); break;
    case LM_EDELAY: ui_mode_keypad(KM_EDELAY); break;
  }
  return TRUE;
}

static void ui_normal_lever(uint16_t status) {
  if (status & EVT_BUTTON_SINGLE_CLICK) {
    ui_mode_menu();
    return;
  }
  switch (lever_mode) {
    case LM_MARKER: lever_move_marker(status);   break;
#ifdef UI_USE_LEVELER_SEARCH_MODE
    case LM_SEARCH: lever_search_marker(status); break;
#endif
    case LM_FREQ_0:
    case LM_FREQ_1: lever_frequency(status); break;
    case LM_EDELAY: lever_edelay(status); break;
  }
}

#if 0
static bool touch_apply_ref_scale(int touch_x, int touch_y) {
  int t = current_trace;
  // do not scale invalid or smith chart
  if (t == TRACE_INVALID || trace[t].type == TRC_SMITH) return FALSE;
  if (touch_x < UI_SCALE_REF_X0 || touch_x > UI_SCALE_REF_X1 ||
      touch_y < OFFSETY     || touch_y > AREA_HEIGHT_NORMAL) return FALSE;
  float ref   = get_trace_refpos(t);
  float scale = get_trace_scale(t);

       if (touch_y < GRIDY*1*NGRIDY/4) ref+=0.5f;
  else if (touch_y < GRIDY*2*NGRIDY/4) {scale*=2.0f;ref=ref/2.0f - NGRIDY/4 + NGRIDY/2;}
  else if (touch_y < GRIDY*3*NGRIDY/4) {scale/=2.0f;ref=ref*2.0f - NGRIDY   + NGRIDY/2;}
  else                                 ref-=0.5f;

  set_trace_scale(t, scale);
  set_trace_refpos(t, ref);
  chThdSleepMilliseconds(200);
  return TRUE;
}

#endif


#ifdef __USE_SD_CARD__
static bool touch_made_screenshot(int touch_x, int touch_y) {
  if (touch_y < HEIGHT || touch_x < FREQUENCIES_XPOS3 || touch_x > FREQUENCIES_XPOS2)
    return FALSE;
  touch_wait_release();
  menu_sdcard_cb(FMT_BMP_FILE);
  return TRUE;
}
#endif

static void ui_normal_touch(int touch_x, int touch_y) {
  if (touch_pickup_marker(touch_x, touch_y)) return;     // Try drag marker
#ifdef __USE_SD_CARD__
  if (touch_made_screenshot(touch_x, touch_y)) return;   // Try made screenshot
#endif
  if (touch_lever_mode_select(touch_x, touch_y)) return; // Try select lever mode (top and bottom screen)
//  if (touch_apply_ref_scale(touch_x, touch_y)) return;   // Try apply ref / scale  Disable the “SCALE” adjustment on the left side of the screen to prevent accidental taps.
  // default: switch menu mode after release
  touch_wait_release();
  ui_mode_menu();
}
//================================== end normal plot input ============================================

#ifdef NANOVNA_F303
bool ui_tune_active(void) {return ui_mode==UI_LC || ui_mode==UI_TUNE || ui_mode==UI_MULTI || ui_mode==UI_RESPONSE || ui_mode==UI_CABLE || ui_mode==UI_TDR;}
#endif
#ifdef H4_GRID_MENU
#define BREEZE_RESPONSE_UI 1
#define BREEZE_CABLE_UI 1
#define BREEZE_TDR_UI 1
static bool tdr_frame(bool completed);
static bool response_frame(bool completed);
static bool cable_frame(bool completed);
#include "breeze_graph.inc"
#include "antenna_tune.inc"
#include "cable_cal_transaction.inc"
#include "breeze_cal_progress.inc"
static void cal_bar_menu(int item,const menuitem_t *m) {
  if (!m) {
    if(cal_bar.total) {
      cal_bar.total=0;
      menu_tile_valid&=~menu_selection_mask(item);
    }
    return;
  }
  bool advanced=m->reference==(const void *)cable_cal_step_acb;
  if(advanced || m->reference==(const void *)menu_calop_acb)
    cal_bar_start(sub_rect(item,current_menu_get_count()),m->label,advanced?SD_GRID_COUNT:1);
}
#include "cable_adaptive_sd.inc"
#include "cable_tdr_sd.inc"
#include "cable_calibration_sd.inc"
#include "frequency_response.inc"
#include "cable_analysis.inc"
#include "cable_tdr_setup.inc"
#pragma GCC push_options
#pragma GCC optimize ("Os")
#include "breeze_lc.inc"
#include "lc_adapter_sd.inc"
#include "lc_meter.inc"

// Only firmware-owned filenames. Never enumerate or clear a directory.
static bool reset_cal_files(breeze_reset_scope_t scope) {
  if (breeze_usb_storage_active()) return false;
  lcd_bulk_finish();
  bool mounted=f_mount(fs_volume,"",1)==FR_OK;
  bool ok=mounted;
  if (mounted && (scope==BREEZE_RESET_CALIBRATION || scope==BREEZE_RESET_FACTORY)) {
    char path[]=BREEZE_CAL_DIR "/C0.cal";
    for (unsigned i=0;i<7;i++) {
      path[sizeof(BREEZE_CAL_DIR)+1]='0'+i;
      memcpy(path+sizeof(path)-4,"tmp",4);
      ok &= mode_remove(path);
      memcpy(path+sizeof(path)-4,"bak",4);
      ok &= mode_remove(path);
      memcpy(path+sizeof(path)-4,"cal",4);
      ok &= mode_remove(path);
    }
  }
  if (mounted && (scope==BREEZE_RESET_ADV || scope==BREEZE_RESET_FACTORY)) {
    // Drop recovery records too, so no reset calibration can be restored.
    static const char *const extra[]={
      "/CalibrationAdv/CABPAIR.TXN","/CalibrationAdv/CABPAIR.NEW",
      "/CalibrationAdv/LCSET.TXN","/CalibrationAdv/LCSET.NEW",
      LC_TMP,LC_BAK,LC_FILE
    };
    for (unsigned i=0;i<sizeof extra/sizeof *extra;i++) ok &= mode_remove(extra[i]);
    for (unsigned i=0;i<sizeof cab_sd/sizeof *cab_sd;i++) {
      ok &= mode_remove(cab_tmp[i]);
      ok &= mode_remove(cab_bak[i]);
      ok &= mode_remove(cab_sd[i]);
    }
    for (unsigned i=0;i<sizeof lc_sd/sizeof *lc_sd;i++) {
      ok &= mode_remove(lc_tmp[i]);
      ok &= mode_remove(lc_bak[i]);
      ok &= mode_remove(lc_sd[i]);
    }
  }
  f_mount(NULL,"",0);
  return ok;
}
#pragma GCC pop_options
#elif defined(NANOVNA_F303)
bool ui_tune_frame(bool completed) {(void)completed;return false;}
#endif

static const struct {
  void (*button)(uint16_t status);
  void (*touch)(int touch_x, int touch_y);
} ui_handler[] = {
#ifdef H4_GRID_MENU
  [UI_TUNE] = {tune_lever,tune_touch},
  [UI_MULTI] = {multi_lever,multi_touch},
  [UI_RESPONSE] = {response_lever,response_touch},
  [UI_CABLE] = {cable_lever,cable_touch},
  [UI_LC] = {lc_lever,lc_touch},
  [UI_TDR] = {tdr_lever,tdr_touch},
  [UI_CABLE_PICKER] = {cable_picker_lever,cable_picker_touch},
#endif
  [UI_NORMAL ] = {ui_normal_lever , ui_normal_touch},
  [UI_MENU   ] = {ui_menu_lever   , ui_menu_touch},
  [UI_KEYPAD ] = {ui_keypad_lever , ui_keypad_touch},
#ifdef __SD_FILE_BROWSER__
  [UI_BROWSER] = {ui_browser_lever, ui_browser_touch},
#endif
};

static void ui_process_lever(void) {
  uint16_t status = btn_check();
  if (status)
    ui_handler[ui_mode].button(status);
}

static void ui_process_touch(void) {
  int touch_x, touch_y;
  int status = touch_check();
  if (status == EVT_TOUCH_PRESSED || status == EVT_TOUCH_DOWN) {
    touch_position(&touch_x, &touch_y);
    ui_handler[ui_mode].touch(touch_x, touch_y);
  }
}

#ifdef BREEZE_USB
static H4_UI_CCM_ZERO bool usb_touch_held;
void breeze_ui_usb_show(bool storage, bool card, const char *status) {
  // Leave the previous menu/keyboard cleanly before drawing the USB modal.
  ui_mode_normal();
  sweep_mode&=~SWEEP_REMOTE;
#ifdef __REMOTE_DESKTOP__
  touch_remote=REMOTE_NONE;
#endif
  grid_fill(0,0,LCD_WIDTH,LCD_HEIGHT,GRID_BG);
  grid_fill(0,0,LCD_WIDTH,38,BREEZE_HEADER_BG);
  grid_fill(0,37,LCD_WIDTH,1,BREEZE_HEADER_RULE);
  breeze_header_title("USB connected",15,320);
  pixel_t cdc_bg=storage?GRID_TILE:GRID_EXIT;
  pixel_t msc_bg=storage?GRID_EXIT:GRID_TILE;
  grid_fill(8,46,464,80,cdc_bg);
  grid_text(240,72,"Serial / CDC",&aa_font_22,448,GRID_TEXT,cdc_bg);
  grid_text(240,105,storage?"Inactive":"Active - PC control",&aa_font_22,448,GRID_SECONDARY,cdc_bg);
  grid_fill(8,134,464,80,msc_bg);
  grid_text(240,160,"Mass Storage",&aa_font_22,448,card||storage?GRID_TEXT:GRID_SECONDARY,msc_bg);
  grid_text(240,193,storage?status:card?"Access to microSD":"microSD unavailable",&aa_font_22,448,GRID_SECONDARY,msc_bg);
  if (storage) {
    grid_fill(8,222,464,80,GRID_TILE);
    grid_text(240,248,"Cancel",&aa_font_22,448,GRID_TEXT,GRID_TILE);
    grid_text(240,282,"Eject in Windows first",&aa_font_22,448,GRID_SECONDARY,GRID_TILE);
  } else {
    grid_text(240,248,"Unplug USB to return",&aa_font_17,448,GRID_SECONDARY,GRID_BG);
    grid_text(240,282,status,&aa_font_13,448,GRID_SECONDARY,GRID_BG);
  }
  lcd_set_colors(LCD_FG_COLOR,LCD_BG_COLOR);
  lcd_bulk_finish();
  operation_requested=OP_NONE;
  touch_start_watchdog();
}
void breeze_ui_usb_hide(void) {
  graph_save=0;
  // Consume the tap that closed the dialog before resuming the graph.
  if (usb_touch_held) {
    int st;
    while ((st=touch_check_raw())==EVT_TOUCH_PRESSED || st==EVT_TOUCH_DOWN)
      chThdSleepMilliseconds(10);
    usb_touch_held=false;
  }
  touch_start_watchdog();
  // Restore the active UI family after USB; do not reopen stale submenus.
  if (ui_mode==UI_TUNE) tune_restore_range();
  if (ui_mode==UI_RESPONSE) response_restore_range();
  multi_leave();
  set_area_size(AREA_WIDTH_NORMAL,AREA_HEIGHT_NORMAL);
  ui_mode=UI_NORMAL;
  grid_menu_visible=false;
  menu_invalidate_display();
  operation_requested=OP_NONE;
  if (!profi_active) breeze_show_launcher();
  else {plot_cache_set_native(true);request_to_redraw(REDRAW_ALL|REDRAW_PLOT);}
}
void breeze_ui_usb_prepare_sd(void) {
  if (ui_mode==UI_TUNE) tune_restore_range();
  if (ui_mode==UI_RESPONSE) response_restore_range();
  multi_leave();
  mode_disk_save(false);
  lcd_bulk_finish();
  f_mount(NULL,"",0);
}
void breeze_ui_usb_release_sd(void) {
  // Drop the host session. Keep live RAM settings until the next boot.
  f_mount(NULL,"",0);
}
void breeze_ui_usb_input(bool storage) {
  if ((operation_requested&OP_TOUCH) || usb_touch_held) {
    int st=touch_check_raw(); // never the screenshot hot zone while MSC owns SD
    if (st==EVT_TOUCH_RELEASED || st==EVT_TOUCH_NONE) usb_touch_held=false;
    else if (!usb_touch_held && (st==EVT_TOUCH_PRESSED || st==EVT_TOUCH_DOWN)) {
      usb_touch_held=true;
      int x,y; touch_position(&x,&y);
      if (x>=8 && x<472) {
        if (storage && y>=222 && y<302) {
          breeze_usb_request_return();
        } else if (!storage && y>=134 && y<214) breeze_usb_request_storage();
      }
    }
  }
  if (operation_requested&OP_LEVER) (void)btn_check();
  // USB dialog has no calibration or battery indicators.
  touch_start_watchdog();
  operation_requested=OP_NONE;
}
#endif

void ui_process(void) {
//if (ui_mode >= UI_END) return; // for safe
  if (operation_requested&OP_LEVER)
    ui_process_lever();
  if (operation_requested&OP_TOUCH)
    ui_process_touch();
#ifdef BREEZE_ADAPTIVE_SD
  if (!lc_active && !profi_active && !settings_session && ui_mode==UI_MENU && cable_sd_header==2 &&
      breeze_header_cal_visible() && (mode_active==H4_MODE_CABLE || mode_active==H4_MODE_TDR)) {
    // The opening touch is already handled. Preserve any new interrupt
    // arriving while the card is being read for the next UI loop.
    operation_requested=OP_NONE;
    cable_sd_header=breeze_sd_cal_check();
    sweep_mode|=SWEEP_ONCE;
    breeze_header_status(false);
    touch_start_watchdog();
    return;
  }
#endif
#ifdef H4_GRID_MENU
  if (!profi_active && (ui_mode==UI_MENU || ui_mode==UI_KEYPAD || ui_mode==UI_CABLE_PICKER
#ifdef __SD_FILE_BROWSER__
      || ui_mode==UI_BROWSER
#endif
     )) breeze_header_status(false);
#endif
  touch_start_watchdog();
  operation_requested = OP_NONE;
}

void handle_button_interrupt(uint16_t channel) {
  (void)channel;
  operation_requested|= OP_LEVER;
  //cur_button = READ_PORT() & BUTTON_MASK;
}

//static systime_t t_time = 0;
// Triggered touch interrupt call
void handle_touch_interrupt(void) {
  operation_requested|= OP_TOUCH;
//  systime_t n_time = chVTGetSystemTimeX();
//  shell_printf("%d\r\n", n_time - t_time);
//  t_time = n_time;
}

#if HAL_USE_EXT == TRUE // Use ChibiOS EXT code (need lot of flash ~1.5k)
static void handle_button_ext(EXTDriver *extp, expchannel_t channel) {
  (void)extp;
  handle_button_interrupt((uint16_t)channel);
}

static const EXTConfig extcfg = {
  {
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, handle_button_ext}, // EXT1
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, handle_button_ext}, // EXT2
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, handle_button_ext}, // EXT3
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL}
  }
};

static void init_EXT(void) {
  extStart(&EXTD1, &extcfg);
}
#else // Use custom EXT lib, allow save flash (but need fix for different CPU)
static void init_EXT(void) {
  // Activates the EXT driver 1.
  extStart();
  ext_channel_enable(1, EXT_CH_MODE_RISING_EDGE | EXT_MODE_GPIOA);
  ext_channel_enable(2, EXT_CH_MODE_RISING_EDGE | EXT_MODE_GPIOA);
  ext_channel_enable(3, EXT_CH_MODE_RISING_EDGE | EXT_MODE_GPIOA);
}
#endif

#ifdef H4_GRID_MENU
#include "breeze_theme_io.h"
// Only the active name is retained; the palette itself already lives in CCM.
static H4_UI_CCM_ZERO char theme_active_name[BREEZE_THEME_NAME];
static int theme_sd_read(void *ctx,char *buf,unsigned len) {
  (void)ctx; UINT n=0;
  return f_read(fs_file,buf,len,&n)==FR_OK?(int)n:-1;
}
static bool theme_sd_rewind(void *ctx) {
  (void)ctx; return f_lseek(fs_file,0)==FR_OK;
}
static bool theme_sd_write(void *ctx,const char *buf,unsigned len) {
  (void)ctx; UINT n=0;
  return f_write(fs_file,buf,len,&n)==FR_OK && n==len;
}
static bool theme_sd_create_default(void) {
  if (f_open(fs_file,"/Settings/themes.ini",FA_CREATE_NEW|FA_WRITE)!=FR_OK) return false;
  bool ok=breeze_theme_write_default(theme_sd_write,NULL);
  if (f_close(fs_file)!=FR_OK) ok=false;
  if (!ok) (void)f_unlink("/Settings/themes.ini"); // Only our incomplete new file.
  return ok;
}
static void theme_disk_load(void) {
  if (breeze_usb_storage_active()) return;
  bool failed=false;
  breeze_theme_reset(&breeze_theme,theme_active_name);
  lcd_bulk_finish();
  if (f_mount(fs_volume,"",1)==FR_OK) {
    FRESULT res=f_open(fs_file,"/Settings/themes.ini",FA_OPEN_EXISTING|FA_READ);
    if (res==FR_NO_FILE) {
      FRESULT backup=f_stat("/Settings/themes.bak",NULL);
      if (backup==FR_OK) {
        if (f_rename("/Settings/themes.bak","/Settings/themes.ini")==FR_OK)
          res=f_open(fs_file,"/Settings/themes.ini",FA_OPEN_EXISTING|FA_READ);
        else failed=true;
      } else if (backup==FR_NO_FILE) failed=!theme_sd_create_default();
    }
    if (res==FR_OK) {
      // Same scratch as Band Manager: no LCD drawing while FatFs owns spi_buffer.
      breeze_theme_result_t state=breeze_theme_read(theme_sd_read,theme_sd_rewind,NULL,
          (char *)spi_buffer,&breeze_theme,theme_active_name);
      if (f_close(fs_file)!=FR_OK) state=THEME_IO;
      if (state!=THEME_OK) {
        breeze_theme_reset(&breeze_theme,theme_active_name);
        // Never erase a custom v1 file after bad values or an I/O failure.
        // Only a completely read, explicit incompatible version is replaced.
        if (state==THEME_VERSION)
          failed=f_unlink("/Settings/themes.ini")!=FR_OK || !theme_sd_create_default();
      }
    }
  }
  f_mount(NULL,"",0);
  if (failed) ui_message_box("SD write error","themes.ini",1500);
}
#endif

void ui_init() {
  adc_init();
  // Activates the EXT driver 1.
  init_EXT();
  // Init touch subsystem
  touch_init();
#ifdef H4_GRID_MENU
  bool folder_error=false;
  // Prepare all folders before reading settings. No migration from the root.
  if (!breeze_usb_storage_active()) {
    lcd_bulk_finish();
    if (f_mount(fs_volume,"",1)==FR_OK) {
      static const char *const paths[]={"/Settings",BREEZE_CAL_DIR,"/CalibrationAdv"};
      for (unsigned i=0;i<sizeof paths/sizeof paths[0];i++) {
        FRESULT r=f_mkdir(paths[i]);
        if (r!=FR_OK && r!=FR_EXIST) folder_error=true;
      }
    }
    f_mount(NULL,"",0);
  }
  theme_disk_load();
  if (folder_error) ui_message_box("SD write error","Check folders",1500);
  band_reload();
  // Capture the original Flash/RTC boot state before loading any Breeze data.
  // Breeze SD profiles cannot replace this native session snapshot.
  mode_active=H4_MODE_PROFI;
  mode_save();
  mode_active=H4_MODE_NONE;
  breeze_apply_global_sweep();
  mode_disk_load();
  breeze_show_launcher();
#endif
  // Set LCD display brightness
 //#ifdef  __LCD_BRIGHTNESS__
 //  lcd_setBrightness(config._brightness);
 //#endif
}

#ifdef H4_GRID_MENU
#include "breeze_theme_menu.inc"
#endif
