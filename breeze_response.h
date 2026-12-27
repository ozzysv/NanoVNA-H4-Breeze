/* CPU-only working state for the dedicated H4 Frequency Response display.
 * No acquisition, calibration or persistent profile data is stored here. */
#ifndef BREEZE_RESPONSE_H
#define BREEZE_RESPONSE_H
#include <stdbool.h>
#include <stdint.h>
#include "bands.h"
#define BR_POINTS_MAX 401u

typedef enum {
  BR_GRAPH_S21_SWR, BR_GRAPH_S21_S11, BR_GRAPH_S21_PHASE, BR_GRAPH_S21_ONLY, BR_GRAPH_COUNT,
  BR_GRAPH_RX=BR_GRAPH_COUNT, BR_GRAPH_SWR_X, BR_GRAPH_Z_PHASE, BR_GRAPH_SMITH, BR_GRAPH_LOSS_S11, BR_GRAPH_LOSS_S21, BR_GRAPH_TOTAL
} breeze_response_graph_t;
typedef enum {BR_VALUE_DB, BR_VALUE_SWR, BR_VALUE_PHASE, BR_VALUE_R, BR_VALUE_X, BR_VALUE_Z, BR_VALUE_LOSS} breeze_value_kind_t;
breeze_value_kind_t breeze_response_kind(unsigned graph,unsigned channel);
bool breeze_response_memory_compatible(unsigned stored,unsigned live,unsigned channel);
typedef enum {
  BR_ANALYSIS_OFF, BR_ANALYSIS_BPF, BR_ANALYSIS_LPF, BR_ANALYSIS_HPF,
  BR_ANALYSIS_BSF, BR_ANALYSIS_COUNT
} breeze_response_analysis_t;

typedef struct {
  h4_range_t range;
  uint16_t points;
  uint8_t graph; /* breeze_response_graph_t */
} breeze_response_sweep_t;

typedef enum {
  BR_SCALE_DEFAULT, BR_SCALE_AUTO_MAX, BR_SCALE_AUTO_MIN, BR_SCALE_AUTO_BOTH, BR_SCALE_COUNT
} breeze_response_scale_mode_t;
typedef struct { float lo, hi; uint8_t shrink; bool valid; } breeze_response_axis_t;

/* Each cutoff is independent: a truncated sweep may contain only one.
 * Frequencies are rounded to Hz after interpolation in S21 dB. */
enum { BR_CUT_LOW=1, BR_CUT_HIGH=2 };
typedef struct {
  uint32_t low_hz, high_hz;
  float level_db;
  uint8_t valid;
} breeze_response_filter_t;

/* Derived from a single completed S11 sweep, regardless of graph. */
typedef struct {
  uint32_t hz; // zero denotes no valid result (RF sweep starts above zero)
  float r, x, swr;
  uint16_t index; // sample index for MIN, lower endpoint for RES
} breeze_antenna_point_t;
typedef struct { breeze_antenna_point_t res, min; } breeze_antenna_result_t;
/* Details of one completed passive S11 sample. Equivalent L/C is series,
 * in H/F respectively, and is absent when X is zero. */
typedef struct { float r, x, swr, z, equivalent; bool matched; } breeze_antenna_detail_t;
bool breeze_response_antenna_detail(const float s11[2], float z0, uint32_t hz,
                                    breeze_antenna_detail_t *out);

typedef struct {
  float value[2][BR_POINTS_MAX];
  union {
    struct {
      float memory[BR_POINTS_MAX];
      float smith_memory_im[BR_POINTS_MAX];
    };
    float file_s11[BR_POINTS_MAX][2]; // Memory Trace is disabled during playback
  };
  breeze_response_sweep_t live, stored;
  h4_range_t base;
  uint16_t marker;
  uint8_t zoom, stored_trace;
  bool ready, memory_valid, memory_visible;
  breeze_response_axis_t axis[2];
  uint8_t scale_menu, scale_draft, scale_focus;
  uint8_t file_scale[2]; /* Cleared to Default on every file load. */
  uint8_t manual_scale; /* Bit per axis; session only. */
  float scale_edit[2]; /* Pending lower/upper bounds. */
  breeze_response_filter_t filter;
  breeze_antenna_result_t antenna;
  uint8_t antenna_saved_analysis;
  bool memory_menu;
  uint8_t memory_focus;
  bool detail_menu;
  bool s11_controls;
  bool smith_restore_bottom, smith_labels_valid, smith_label_memory;
  char smith_label[3][32];
  uint32_t s11_touch_ticks;
  float loss_length;
  bool loss_length_attempted;
  uint8_t loss_cal, loss_sd;
} breeze_response_workspace_t;

/* Positive one-way attenuation; invalid samples return NaN. */
float breeze_cable_loss(const float s[2], bool transmission);
/* Conditional on adjacent phase change < pi; returns zero on weak/nonlinear data. */
float breeze_cable_s21_length(h4_range_t range, unsigned points, const float (*s21)[2], float vf_percent);
float breeze_cable_s21_limit(h4_range_t range, unsigned points, float vf_percent);
/* Start with an empty workspace on entry, not on internal menu changes. */
void breeze_response_open(breeze_response_workspace_t *w, h4_range_t base,
                          uint16_t points);
/* Called by the sweep/UI thread before copying values from a completed sweep.
 * The caller must discard sweeps collected before a range or graph change. */
bool breeze_response_begin(breeze_response_workspace_t *w, h4_range_t range,
                           uint16_t points, breeze_response_graph_t graph);
void breeze_response_commit(breeze_response_workspace_t *w);
/* Analyze the completed live S21 LogMag curve only, at peak - 3 dB.
 * BPF uses the peak, BSF the deepest notch; LPF/HPF use one peak-side edge. */
void breeze_response_analyze(breeze_response_workspace_t *w, unsigned analysis);
/* Analyze finite passive S11 samples. RES uses linear interpolation of X
 * and R; MIN is the lowest measured SWR, not an extrapolated minimum. */
void breeze_response_analyze_antenna(breeze_response_workspace_t *w,
                                     const float (*s11)[2], float z0);
/* Cable Quick analysis, using a completed, calibrated frequency-domain S11
 * sweep. OPEN/SHORT is the termination at the far end, not the calibration
 * standard at the input plane. No ownership of samples or persistent state. */
enum { BR_CABLE_QUARTER=1, BR_CABLE_LENGTH=2, BR_CABLE_VF=4, BR_CABLE_Z0=8 };
typedef enum {
  BR_CABLE_OK, BR_CABLE_BAD_INPUT, BR_CABLE_CHECK_RANGE,
  BR_CABLE_CHECK_REFLECTION, BR_CABLE_CHECK_VF
} breeze_cable_status_t;
enum { BR_CABLE_TERM_UNKNOWN, BR_CABLE_TERM_OPEN, BR_CABLE_TERM_SHORT };
typedef struct {
  float quarter_hz, length_m, vf_percent, z0_ohm, delay_ns;
  uint16_t quarter_index, z0_index; /* lower interpolation endpoints */
  uint8_t valid, status, termination;
} breeze_cable_result_t;
/* Map a finite passive reflection coefficient to a circular display.
 * Positive imaginary part is above the horizontal axis. */
bool breeze_smith_xy(float re,float im,int cx,int cy,int radius,int *x,int *y);
bool breeze_response_store(breeze_response_workspace_t *w, unsigned trace_id);
void breeze_response_clear(breeze_response_workspace_t *w);
/* Reconstruct the same rounded linear frequencies as main.c getFrequency(). */
uint32_t breeze_response_frequency(const breeze_response_sweep_t *s, unsigned i);
/* Never extrapolate, and interpolate phase across its +/-180 degree seam. */
bool breeze_response_memory_at(const breeze_response_workspace_t *w,
                               uint32_t f, float *value);
/* Independent Y axes; six shared grid divisions. Invalid samples ignored. */
void breeze_response_scale_reset(breeze_response_workspace_t *w, unsigned channel);
bool breeze_response_scale_update(breeze_response_workspace_t *w, unsigned channel, unsigned policy);
/* Clip a segment to the vertical range before converting to pixels. */
bool breeze_response_clip(const breeze_response_axis_t *axis, float *x0, float *a, float *x1, float *b);
/* A zoom step returns a range clamped within the original scan. */
bool breeze_response_zoom_range(h4_range_t base, uint32_t center,
                                unsigned zoom, h4_range_t *out);
static inline unsigned breeze_next_zoom(unsigned zoom) {
  return zoom==1 ? 2 : zoom==2 ? 4 : 1;
}
#endif
