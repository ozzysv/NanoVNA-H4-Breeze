/*
 * Copyright (c) 2019-2020, Dmitry (DiSlord) dislordlive@gmail.com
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
#include "ch.h"
#include "hal.h"
#include "nanovna.h"
#include <string.h>
#include <stddef.h>

uint16_t lastsaveid = 0;
#if SAVEAREA_MAX >= 8
#error "Increase checksum_ok type for save more cache slots"
#endif

#if defined(NANOVNA_F303)
// CONFIG is the only writable Flash page.
_Static_assert(SAVE_FULL_AREA_SIZE==SAVE_CONFIG_SIZE && SAVE_PROP_CONFIG_ADDR==SAVE_CONFIG_ADDR,
               "No H4 calibration pages may be erased");
#define CAL_FLASH_CHECKSUM_TAG 0u
_Static_assert(SAVE_CONFIG_ADDR == 0x0803F800u && FLASH_TOTAL_SIZE == 256u*1024u,
               "H4 config/flash boundary mismatch");
#else
#define CAL_FLASH_CHECKSUM_TAG 0u
#endif
_Static_assert(sizeof(properties_t) <= SAVE_PROP_CONFIG_SIZE, "Calibration does not fit slot");
_Static_assert(sizeof(config_t) <= SAVE_CONFIG_SIZE, "Config does not fit page");
_Static_assert(SAVE_PROP_CONFIG_SIZE % FLASH_PAGESIZE == 0 &&
               SAVE_CONFIG_SIZE % FLASH_PAGESIZE == 0 &&
               SAVE_PROP_CONFIG_ADDR % FLASH_PAGESIZE == 0,
               "Calibration and config must be page aligned");

// properties CRC check cache (max 8 slots)
static uint8_t checksum_ok = 0;

#ifndef NANOVNA_F303
static uint32_t calibration_slot_area(int id) {
  return SAVE_PROP_CONFIG_ADDR + id * SAVE_PROP_CONFIG_SIZE;
}

#endif
uint32_t caldata_checksum_update(uint32_t value, const void *start, size_t len) {
  const uint32_t *p = (const uint32_t*)start;
  // align by sizeof(uint32_t)
  len = (len + sizeof(uint32_t)-1)/sizeof(uint32_t);
  while (len-- > 0)
    value = __ROR(value, 31) + *p++;
  return value;
}
static uint32_t checksum(const void *start, size_t len) {
  return caldata_checksum_update(0,start,len);
}

int config_save(void) {
  // Apply magic word and calculate checksum
  config.magic = CONFIG_MAGIC;
  config.checksum = checksum(&config, sizeof config - sizeof config.checksum);

  // write to flash
#if defined(LCD_480x320) && defined(__VNA_MEASURE_MODULE__) && defined(__USE_SD_CARD__)
  config_t saved = config;
  ui_native_config_for_save(&saved);
  saved.checksum = checksum(&saved, sizeof saved - sizeof saved.checksum);
  flash_program_half_word_buffer((uint16_t*)SAVE_CONFIG_ADDR, (uint16_t*)&saved, sizeof saved);
#else
  flash_program_half_word_buffer((uint16_t*)SAVE_CONFIG_ADDR, (uint16_t*)&config, sizeof(config_t));
#endif
  return 0;
}

int config_recall(void) {
  const config_t *src = (const config_t*)SAVE_CONFIG_ADDR;

  if (src->magic != CONFIG_MAGIC || checksum(src, sizeof *src - sizeof src->checksum) != src->checksum)
    return -1;
  // duplicated saved data onto sram to be able to modify marker/trace
  memcpy(&config, src, sizeof(config_t));
  return 0;
}

#if defined(NANOVNA_F303)
// Never derive a Flash address from a logical calibration ID on H4.
static bool slot_access(uint32_t id,bool save,bool only);
int caldata_save(uint32_t id) {return slot_access(id,true,false)?0:-1;}
const properties_t *get_properties(uint32_t id) {(void)id;return NULL;}
#else
int caldata_save(uint32_t id) {
  if (id >= SAVEAREA_MAX)
    return -1;

  // Apply magic word and calculate checksum
  current_props.magic = PROPERTIES_MAGIC;
  current_props.checksum = checksum(&current_props, sizeof current_props - sizeof current_props.checksum) ^ CAL_FLASH_CHECKSUM_TAG;

  // write to flash
  uint16_t *dst = (uint16_t*)calibration_slot_area(id);
  flash_program_half_word_buffer(dst, (uint16_t*)&current_props, sizeof(properties_t));
  // RAM and SD files retain the original checksum convention.
  current_props.checksum ^= CAL_FLASH_CHECKSUM_TAG;
  checksum_ok &= ~(1u << id);

  lastsaveid = id;
  return 0;
}

const properties_t * get_properties(uint32_t id) {
  if (id >= SAVEAREA_MAX)
    return NULL;
  // point to saved area on the flash memory
  properties_t *src = (properties_t*)calibration_slot_area(id);
  // Check crc cache mask (made it only 1 time)
  if (checksum_ok&(1<<id))
    return src;
  if (src->magic != PROPERTIES_MAGIC || (checksum(src, sizeof *src - sizeof src->checksum) ^ CAL_FLASH_CHECKSUM_TAG) != src->checksum)
    return NULL;
  checksum_ok|=1<<id;
  return src;
}

#endif
int caldata_recall(uint32_t id) {
#ifdef NANOVNA_F303
  if(id!=NO_SAVE_SLOT) return slot_access(id,false,false)?0:1;
#endif
  lastsaveid = NO_SAVE_SLOT;
#if defined(LCD_480x320) && defined(__VNA_MEASURE_MODULE__) && defined(__USE_SD_CARD__)
  ui_calibration_source_clear();
#endif
  if (id == NO_SAVE_SLOT)
    return 0;
  // point to saved area on the flash memory
  const properties_t *src = get_properties(id);
  if (src == NULL){
//  load_default_properties();
    return 1;
  }
  // active configuration points to save data on flash memory
  lastsaveid = id;
  // duplicated saved data onto sram to be able to modify marker/trace
  memcpy(&current_props, src, sizeof(properties_t));
  current_props.checksum ^= CAL_FLASH_CHECKSUM_TAG;
  return 0;
}

#if defined(LCD_480x320) && defined(__VNA_MEASURE_MODULE__) && defined(__USE_SD_CARD__)
// Only the small header precedes the 16,040-byte coefficient array.
// This scratch lives on the calling thread's stack, not in static SRAM/CCM.
#define CAL_HEADER_BYTES offsetof(properties_t, _cal_data)
_Static_assert(CAL_HEADER_BYTES <= 256, "Calibration header stack budget");

static void copy_cal_header(const void *src) {
  // src may be the header-only backup, so use byte offsets, not a fabricated
  // pointer to a full properties_t object.
#define COPY_CAL_FIELD(field) memcpy(&current_props.field, (const uint8_t *)src + offsetof(properties_t, field), sizeof(current_props.field))
  COPY_CAL_FIELD(_cal_frequency0);
  COPY_CAL_FIELD(_cal_frequency1);
  COPY_CAL_FIELD(_cal_sweep_points);
  COPY_CAL_FIELD(_cal_power);
  COPY_CAL_FIELD(_cal_status);
  COPY_CAL_FIELD(_cal_load_r);
#undef COPY_CAL_FIELD
}

static bool cal_header_valid(const properties_t *p) {
  return p->_cal_sweep_points >= 2 && p->_cal_sweep_points <= SWEEP_POINTS_MAX &&
         p->_cal_frequency0 >= FREQUENCY_MIN && p->_cal_frequency0 <= p->_cal_frequency1 &&
         p->_cal_frequency1 <= FREQUENCY_MAX;
}

static bool cal_matches_sweep(void) {
  return current_props._power == current_props._cal_power &&
         current_props._frequency0 >= current_props._cal_frequency0 &&
         current_props._frequency1 <= current_props._cal_frequency1;
}

static bool cal_has_correction(uint16_t status) {
  const uint16_t terms = CALSTAT_ES | CALSTAT_ER | CALSTAT_ET;
  return (status & CALSTAT_APPLY) || (status & terms) == terms;
}

static void cal_update_interpolation(void) {
  current_props._cal_status &= ~CALSTAT_INTERPOLATED;
  if (current_props._frequency0 != current_props._cal_frequency0 ||
      current_props._frequency1 != current_props._cal_frequency1 ||
      current_props._sweep_points != current_props._cal_sweep_points)
    current_props._cal_status |= CALSTAT_INTERPOLATED;
}

#ifdef NANOVNA_F303
#include "breeze_slots.inc"
#endif
int caldata_save_only(uint32_t id) {
#if defined(NANOVNA_F303)
  return slot_access(id,true,true)?0:-1;
#else
  if (id >= SAVEAREA_MAX || !cal_header_valid(&current_props)) return -1;
  const properties_t *old = get_properties(id);
  uint8_t header[CAL_HEADER_BYTES];
  memcpy(header, &current_props, sizeof header);
  // Keep the entire native header (including reserved bytes), or use the
  // actual firmware defaults for an empty slot. Coefficients stay in place.
  uint16_t native_options = old ? old->_cal_status : 0;
  if (old) memcpy(&current_props, old, sizeof header);
  else {
    memset(&current_props, 0, sizeof header);
    load_default_properties(); // deliberately does not touch _cal_data
  }
  copy_cal_header(header);
  // A new shared slot uses the native default traces and the calibrated
  // grid/power. For an existing slot preserve its native sweep settings.
  if (!old) {
    current_props._frequency0=current_props._cal_frequency0;
    current_props._frequency1=current_props._cal_frequency1;
    current_props._sweep_points=current_props._cal_sweep_points;
    current_props._power=current_props._cal_power;
  }
  // An explicit new full SOLT save requests correction. Do not copy a
  // stale Apply-off bit from the old slot if the new calibration matches.
  const unsigned full=CALSTAT_ES|CALSTAT_ER|CALSTAT_ET|CALSTAT_ED|CALSTAT_EX|CALSTAT_APPLY;
  bool can_apply=(current_props._cal_status&full)==full;
  current_props._cal_status &= ~(CALSTAT_APPLY | CALSTAT_ENHANCED_RESPONSE);
  current_props._cal_status |= native_options & CALSTAT_ENHANCED_RESPONSE;
  if (can_apply && cal_matches_sweep())
    current_props._cal_status |= CALSTAT_APPLY;
  cal_update_interpolation();
  int result = caldata_save(id);
  // The legacy driver has no error return; verify the new internal checksum
  // before reporting a successful calibration save.
  if (result == 0 && !get_properties(id)) {
    lastsaveid = NO_SAVE_SLOT;
    result = -1;
  }
  if (result==0) ui_calibration_source_clear();
  // Restore the active Breeze header, even though the saved slot differs.
  // The slot checksum was computed by the original save routine.
  memcpy(&current_props, header, sizeof header);
  current_props.checksum = checksum(&current_props, sizeof current_props - sizeof current_props.checksum);
  return result;
#endif
}

int caldata_recall_only(uint32_t id) {
#ifdef NANOVNA_F303
  return slot_access(id,false,true)?0:1;
#endif
  const properties_t *src = get_properties(id);
  if (!src || !cal_header_valid(src)) return 1;
  uint16_t options = current_props._cal_status & CALSTAT_ENHANCED_RESPONSE;
  copy_cal_header(src);
  memcpy(current_props._cal_data, src->_cal_data, sizeof current_props._cal_data);
  current_props._cal_status &= ~(CALSTAT_APPLY | CALSTAT_ENHANCED_RESPONSE);
  current_props._cal_status |= options;
  if (cal_has_correction(src->_cal_status) && cal_matches_sweep())
    current_props._cal_status |= CALSTAT_APPLY;
  cal_update_interpolation();
  lastsaveid = id;
  ui_calibration_source_clear();
  current_props.checksum = checksum(&current_props, sizeof current_props - sizeof current_props.checksum);
  return 0;
}
#endif

void clear_all_config_prop_data(void) {
  lastsaveid = NO_SAVE_SLOT;
  checksum_ok = 0;
  // unlock and erase flash pages
  flash_erase_pages(SAVE_PROP_CONFIG_ADDR, SAVE_FULL_AREA_SIZE);
}


#if defined(LCD_480x320) && defined(__VNA_MEASURE_MODULE__) && defined(__USE_SD_CARD__)
// Only erase the selected partition. Legacy clearconfig retains its meaning.
// The caller reboots immediately so no stale RAM profile can be saved back.
bool breeze_reset_storage(breeze_reset_scope_t scope) {
  uint32_t addr, size;
  switch (scope) {
  case BREEZE_RESET_SETTINGS:
    addr = SAVE_CONFIG_ADDR; size = SAVE_CONFIG_SIZE; break;
  case BREEZE_RESET_CALIBRATION:
    // Numbered slots are removed by the UI before reboot.
    lastsaveid=NO_SAVE_SLOT;checksum_ok=0;return true;
  case BREEZE_RESET_ADV:
  case BREEZE_RESET_PROFILES:
    return true; // SD only.
  case BREEZE_RESET_FACTORY:
    addr = SAVE_CONFIG_ADDR; size = SAVE_CONFIG_SIZE; break;
  default: return false;
  }
  if (scope == BREEZE_RESET_FACTORY) {
    lastsaveid = NO_SAVE_SLOT;
    checksum_ok = 0;
  }
  flash_erase_pages(addr, size);
  // The legacy Flash driver has no status return. Verify the erased pages.
  const volatile uint32_t *p = (const volatile uint32_t *)(uintptr_t)addr;
  for (uint32_t i = 0; i < size / sizeof(*p); ++i)
    if (p[i] != UINT32_MAX) return false;
#ifdef __USE_BACKUP__
  if (scope == BREEZE_RESET_FACTORY)
    for (unsigned i = 0; i < 5; ++i) set_backup_data32(i, 0);
#endif
  return true;
}
#endif
