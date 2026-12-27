#include "modes.h"
/* Only new CPU-only state. Never passed to DMA; no changes to legacy RAM. */
#if defined(__arm__) || defined(__thumb__)
#define H4_MODE_CCM __attribute__((section(".ram4_clear.h4_ui"), aligned(4)))
#else
#define H4_MODE_CCM
#endif
#pragma GCC optimize ("Os")
H4_MODE_CCM h4_bounds h4_manual[2][2];
H4_MODE_CCM uint8_t h4_swr_settings[2];
static H4_MODE_CCM h4_mode_range ranges[H4_MODE_COUNT];
static H4_MODE_CCM h4_mode_view views[H4_MODE_COUNT];

void h4_mode_defaults(h4_mode_range *r) {
  *r=(h4_mode_range){.power=H4_PROFILE_POWER_AUTO,.cal_slot=H4_PROFILE_NO_CAL,
    .vf=70,.manual=true,.show_bands=true,.running=true,.portz=50.0f,
    .load_r=50.0f,.measure_r=50.0f};
}
h4_mode_group h4_mode_group_for(h4_mode_id id) {
  switch (id) {
    case H4_MODE_RESPONSE: return H4_GROUP_RESPONSE;
    case H4_MODE_SWR: case H4_MODE_SMITH: case H4_MODE_ANTENNA_ANALYSIS:
      return H4_GROUP_ANTENNA;
    case H4_MODE_MULTI: return H4_GROUP_MULTI;
    case H4_MODE_CABLE: case H4_MODE_TDR: case H4_MODE_CABLE_LOSS: return H4_GROUP_CABLE;
    default: return H4_GROUP_COMPONENTS;
  }
}
unsigned h4_mode_default_expansion(h4_mode_id id) {
  switch (h4_mode_group_for(id)) {
    case H4_GROUP_RESPONSE: return 30;
    case H4_GROUP_ANTENNA: return 10;
    default: return 0;
  }
}
h4_mode_range *h4_mode_range_for(h4_mode_id id) {
  return (unsigned)id<H4_MODE_COUNT ? &ranges[id] : 0;
}
h4_mode_view *h4_mode_view_for(h4_mode_id id) {
  return (unsigned)id<H4_MODE_COUNT ? &views[id] : 0;
}
void h4_modes_forget_bands(void) {
  for (unsigned i=0;i<H4_MODE_COUNT;++i) {
    ranges[i].mask=0;
    ranges[i].manual=true;
  }
}
bool h4_mode_cal_outside(h4_range_t r, bool apply, uint32_t start, uint32_t stop) {
  return apply && (r.start<start || r.stop>stop);
}
