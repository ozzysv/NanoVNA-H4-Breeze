/* H4 only: mutually exclusive native coordinate cache and Breeze workspaces.
 * All access is CPU-only, in the sweep/UI thread. Never pass this memory to DMA.
 * Both SWR states must coexist while viewing a band's detail screen. */
#ifndef BREEZE_PLOT_MEMORY_H
#define BREEZE_PLOT_MEMORY_H
#include <stdbool.h>
#include <stdint.h>
#include "bands.h"
#include "breeze_response.h"
#include "breeze_lc.h"
#include "cable_presets.h"
#include "breeze_tdr.h"

typedef struct { uint16_t x, y; } breeze_plot_index_t;
typedef struct {
  float value[SWEEP_POINTS_MAX]; // zero is invalid, never a real SWR
  uint8_t y[SWEEP_POINTS_MAX];
  uint32_t start,stop,base_start,base_stop;
  uint8_t zoom;
  bool zoom_change;
  int n,best,band;
  int graph_target,graph_best;
  uint16_t file_marker;
  uint8_t file_limit;
  bool fresh,ready,dirty;
} breeze_tune_state_t;

typedef struct {
  struct { uint32_t frequency; uint16_t swr; } result[H4_BAND_MAX];
  h4_range_t original;
  uint32_t mask,dirty;
  uint8_t list[H4_BAND_MAX], count, scan, selected, top;
  bool active,detail,manual,full,discard;
} breeze_multi_state_t;

typedef struct {
  breeze_tune_state_t tune;
  breeze_multi_state_t multi;
} breeze_swr_workspace_t;

/* Only the Cable Analysis owner can use these completed-result snapshots. */
typedef struct {
  breeze_cable_result_t result,sd_result;
  float known;
  uint32_t elapsed_ms,sd_finished;
  uint16_t points, termination_x;
  uint8_t focus, sd_search;
  bool measure_vf,details,fresh,ready;
} breeze_cable_workspace_t;

/* TDR acquisition, published result and memory trace coexist within the
 * existing union. Only a successful acquisition replaces the live snapshot. */
typedef struct {
  breeze_tdr_workspace_t scan;
  breeze_tdr_plan_t plan, stored;
  float live[BR_TDR_SAMPLES], memory[BR_TDR_SAMPLES];
  char marker_labels[2][3][24]; // raster label scratch, not additional SRAM
  float start;
  uint32_t retry_at;
  uint16_t marker;
  uint8_t window, zoom, focus;
  bool ready, stale, failed, controls, memory_menu, memory_valid, memory_visible;
} breeze_tdr_ui_workspace_t;

typedef union {
  breeze_plot_index_t native[5][SWEEP_POINTS_MAX]; // 4 traces + Stored Trace
  breeze_swr_workspace_t swr;
  breeze_response_workspace_t response;
  breeze_cable_workspace_t cable;
  lc_workspace lc;
  h4_cable_picker_t cable_picker;
  breeze_tdr_ui_workspace_t tdr;
} breeze_plot_memory_t;

_Static_assert(sizeof(lc_workspace)<=8020,"LC scratch exceeds plot buffer");
_Static_assert(sizeof(breeze_plot_memory_t)==8020, "H4 shared plot memory size");
_Static_assert(sizeof(breeze_swr_workspace_t)<=sizeof(breeze_plot_memory_t), "SWR workspace fits");
_Static_assert(_Alignof(breeze_plot_memory_t)>=_Alignof(breeze_swr_workspace_t), "SWR workspace alignment");
_Static_assert(BR_POINTS_MAX==SWEEP_POINTS_MAX, "Response point capacity matches H4");
_Static_assert(sizeof(breeze_response_workspace_t)<=sizeof(breeze_plot_memory_t), "Response workspace fits");
_Static_assert(sizeof(breeze_cable_workspace_t)<=sizeof(breeze_plot_memory_t), "Cable workspace fits");
_Static_assert(sizeof(h4_cable_picker_t)<=sizeof(breeze_plot_memory_t), "Cable picker fits");
_Static_assert(sizeof(breeze_tdr_ui_workspace_t)<=sizeof(breeze_plot_memory_t), "TDR workspace fits");
extern breeze_plot_memory_t breeze_plot_memory;
#endif
