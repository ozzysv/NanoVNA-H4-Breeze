/* CPU-only measurement UI profiles. No acquisition or calibration data. */
#ifndef H4_MODES_H
#define H4_MODES_H
#include "bands.h"
// Indexed by mode (Response, Antenna Analysis), then side. Zero pair = automatic/default.
typedef struct {float lo,hi;} h4_bounds;
extern h4_bounds h4_manual[2][2];
#include <stdint.h>
#include <stdbool.h>
typedef enum {
  H4_MODE_RESPONSE, H4_MODE_SWR, H4_MODE_CABLE_LOSS, H4_MODE_SMITH, H4_MODE_ANTENNA_ANALYSIS, // reuse dormant R/X slot; keep persisted IDs
  H4_MODE_MULTI, H4_MODE_CABLE, H4_MODE_TDR, H4_MODE_COMPONENTS,
  H4_MODE_PROFI, H4_MODE_COUNT, H4_MODE_NONE=255
} h4_mode_id;
typedef enum { H4_GROUP_RESPONSE, H4_GROUP_ANTENNA, H4_GROUP_MULTI,
               H4_GROUP_CABLE, H4_GROUP_COMPONENTS, H4_GROUP_COUNT } h4_mode_group;
typedef enum { H4_ANT_ANALYSIS_OFF, H4_ANT_ANALYSIS_RES, H4_ANT_ANALYSIS_MIN,
               H4_ANT_ANALYSIS_BOTH, H4_ANT_ANALYSIS_COUNT } h4_antenna_analysis_t;
enum { H4_LENGTH_NONE, H4_LENGTH_MANUAL, H4_LENGTH_AUTO };
typedef struct {
  h4_range_t range;
  uint32_t mask;
  // Bandwidth/power are native Profi RAM fields; ignored in Breeze records.
  uint16_t points, bandwidth, expansion; // Cable modes: expansion holds the VF fractional digit (0..9).
  uint8_t vf;
  uint8_t valid, manual;
  uint8_t show_bands; // Display amateur-band overlays; same on-disk byte as former reserved field.
  uint8_t power, cal_slot, cal_options, smooth, swr_scale, swr_limit, lever;
  // Response and Antenna Analysis reuse these as left/right axis policy (0..3).
  // Cable Analysis reuses these as Measure (length/VF) and Termination (OPEN/SHORT).
  // Cable Loss: swr_scale=length mode, swr_limit=method (0=S11, 1=S21).
  // Cable TDR: swr_scale=window (0..2), cable_len=display range in metres.
  uint8_t running;
  uint16_t display_options;
  uint32_t step;
  float delay[2], delay_step, offset, portz, load_r, measure_r, cable_len;
} h4_mode_range;
static inline float h4_cable_vf_percent(unsigned whole,const h4_mode_range *r) {
  return (float)whole+0.1f*r->expansion;
}
typedef struct {
  uint8_t enabled, type, channel, smith;
  float scale, refpos;
} h4_mode_trace;
typedef struct {
  uint32_t frequency;
  uint16_t index;
  uint8_t enabled;
} h4_mode_marker;
typedef struct {
  h4_mode_trace tr[4];
  h4_mode_marker mk[8];
  uint16_t flags;
  int8_t active_trace, marker_active_idx, marker_previous_idx;
  uint8_t measure; // Native measure selector; Response and Antenna Analysis use independent analysis selectors.
  uint8_t valid;
} h4_mode_view;
// Only a slot reference is saved, never calibration coefficients.
#define H4_PROFILE_NO_CAL 255u
#define H4_PROFILE_CAL_APPLY 1u
#define H4_PROFILE_CAL_ENH 2u
#define H4_PROFILE_POWER_AUTO 255u
#define H4_PROFILE_SMOOTH 1u
#define H4_PROFILE_SEARCH 2u
#define H4_PROFILE_GRID 4u
#define H4_PROFILE_DOT_GRID 8u
void h4_mode_defaults(h4_mode_range *r);
h4_mode_group h4_mode_group_for(h4_mode_id id);
unsigned h4_mode_default_expansion(h4_mode_id id);
h4_mode_range *h4_mode_range_for(h4_mode_id id);
h4_mode_view *h4_mode_view_for(h4_mode_id id);
// Antenna SWR profile: indices into the existing scale/limit cycles.
#define H4_SWR_SCALE_COUNT 5u
#define H4_SWR_LIMIT_COUNT 4u
extern uint8_t h4_swr_settings[2]; // scale, limit; zero = Auto / 2.0
void h4_modes_forget_bands(void);
bool h4_mode_cal_outside(h4_range_t r, bool apply, uint32_t start, uint32_t stop);
#endif
