/* microSD profiles. No native state or calibration coefficients. */
#ifndef BREEZE_MODE_STORE_H
#define BREEZE_MODE_STORE_H
#include "modes.h"
#define H4_STORE_MAGIC 0x42525046u
#define H4_STORE_VERSION 4u /* Bump on any persisted layout/semantic change. */
typedef struct {
  uint32_t min_freq, max_freq;
  uint16_t min_points, max_points, flags;
  uint8_t trace_types, smith_types, measure_types, cal_slots;
} h4_store_limits;
typedef struct {h4_mode_range range; h4_mode_view view;} h4_store_profile;
typedef struct {
  uint32_t magic, version, size, sequence, bands, active;
  h4_store_profile profile[H4_MODE_PROFI];
  h4_bounds bounds[2][2];
  uint32_t checksum; /* Last programmed word. */
} h4_store_record;
uint32_t h4_store_band_hash(const h4_band_t *table, unsigned count);
void h4_store_pack(h4_store_record *out, uint32_t sequence, uint32_t bands, h4_mode_id active);
bool h4_store_valid(const h4_store_record *record, const h4_store_limits *limits);
bool h4_store_same(const h4_store_record *a, const h4_store_record *b);
h4_mode_id h4_store_install(const h4_store_record *record, uint32_t bands);
#endif
