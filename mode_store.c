#include "mode_store.h"
#include <stddef.h>
#include <string.h>
#pragma GCC optimize ("Os")
_Static_assert(sizeof(float)==4, "Profile floats require 32-bit representation");
_Static_assert(offsetof(h4_store_record,checksum)+4==sizeof(h4_store_record), "Checksum must be last");
_Static_assert(sizeof(h4_store_record)%4==0, "SD record alignment");
static uint32_t hash_word(uint32_t h, uint32_t v) {
  for (unsigned i=0;i<4;i++,v>>=8) h=(h^(v&255u))*16777619u;
  return h;
}
uint32_t h4_store_band_hash(const h4_band_t *table, unsigned count) {
  uint32_t h=hash_word(2166136261u,count);
  for (unsigned i=0;i<count;++i) {
    h=hash_word(hash_word(h,table[i].start),table[i].stop);
    for (unsigned j=0;j<H4_BAND_NAME && table[i].name[j];++j)
      h=hash_word(h,(unsigned char)table[i].name[j]);
    h=hash_word(h,table[i].quick);
  }
  return h;
}
/* CRC-32/ISO-HDLC over the actual stored bytes, including sequence and format. */
static uint32_t record_crc(const h4_store_record *r) {
  const uint8_t *p=(const uint8_t *)r;
  uint32_t crc=~0u;
  for (unsigned i=0;i<offsetof(h4_store_record,checksum);++i) {
    crc^=p[i];
    for (unsigned j=0;j<8;++j) crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
  }
  return ~crc;
}
static bool finite_float(float f) {
  uint32_t n; memcpy(&n,&f,4);return (n&0x7f800000u)!=0x7f800000u;
}
void h4_store_pack(h4_store_record *out,uint32_t sequence,uint32_t bands,h4_mode_id active) {
  memset(out,0,sizeof(*out));
  out->magic=H4_STORE_MAGIC;out->version=H4_STORE_VERSION;out->size=sizeof(*out);
  out->sequence=sequence;out->bands=bands;out->active=H4_MODE_NONE;
  for (unsigned i=0;i<H4_MODE_PROFI;++i) {
    const h4_mode_range *r=h4_mode_range_for((h4_mode_id)i);
    const h4_mode_view *v=h4_mode_view_for((h4_mode_id)i);
    if (r->valid && v->valid) {
      out->profile[i].range=*r;out->profile[i].view=*v;
      out->profile[i].range.bandwidth=0;
      out->profile[i].range.power=H4_PROFILE_POWER_AUTO;
      if (i==(unsigned)active) out->active=i;
    }
  }
  memcpy(out->bounds,h4_manual,sizeof h4_manual);
  out->checksum=record_crc(out);
}
static bool valid_profile(const h4_store_profile *p,const h4_store_limits *l, unsigned id) {
  const h4_mode_range *r=&p->range;const h4_mode_view *v=&p->view;
  if (r->valid>1 || v->valid>1 || r->valid!=v->valid) return false;
  if (!r->valid) return true;
  if (r->range.start<l->min_freq || r->range.stop>l->max_freq || r->range.start>=r->range.stop ||
      r->points<l->min_points || r->points>l->max_points || r->bandwidth>511 ||
      r->expansion>H4_BAND_EXP_MAX || r->manual>1 || r->show_bands>1 || r->running>1 ||
      (r->power>3 && r->power!=H4_PROFILE_POWER_AUTO) ||
      (r->cal_slot>=l->cal_slots && r->cal_slot!=H4_PROFILE_NO_CAL) ||
      r->cal_options>3 || r->smooth>8 || r->swr_scale>=H4_SWR_SCALE_COUNT ||
      r->swr_limit>=H4_SWR_LIMIT_COUNT || r->display_options>15 || r->step>l->max_freq || r->lever>4) return false;
  if (id==H4_MODE_CABLE && (r->swr_scale>1 || r->swr_limit>1 || r->expansion>9 || (r->vf==100 && r->expansion))) return false;
  if (id==H4_MODE_CABLE_LOSS && (r->swr_scale>H4_LENGTH_AUTO || r->swr_limit>1 || r->expansion>9 || (r->vf==100 && r->expansion) || (r->swr_scale==H4_LENGTH_MANUAL && !(r->cable_len>=0 && r->cable_len<=1e9f)))) return false;
  if (id==H4_MODE_TDR && (r->swr_scale>2 || r->expansion>9 || (r->vf==100 && r->expansion) ||
      !(r->cable_len==5 || r->cable_len==10 || r->cable_len==20 || r->cable_len==50 || r->cable_len==100 || r->cable_len==120))) return false;
  if ((id==H4_MODE_RESPONSE || id==H4_MODE_ANTENNA_ANALYSIS) && r->swr_scale>=4u) return false;
  if (!finite_float(r->delay[0]) || !finite_float(r->delay[1]) || !finite_float(r->delay_step) ||
      !finite_float(r->offset) || !finite_float(r->portz) || !finite_float(r->load_r) ||
      !finite_float(r->measure_r) || !finite_float(r->cable_len) ||
      r->portz<=0 || r->load_r<=0 || r->measure_r<=0) return false;
  if ((v->flags&~l->flags) || (v->flags&6u)==6u || (v->flags&24u)==24u ||
      v->active_trace<-1 || v->active_trace>=4 || v->marker_active_idx<-1 || v->marker_active_idx>=8 ||
      v->marker_previous_idx<-1 || v->marker_previous_idx>=8 || v->measure>=l->measure_types) return false;
  for (unsigned i=0;i<4;++i) {
    const h4_mode_trace *t=&v->tr[i];
    if (t->enabled>1 || t->type>=l->trace_types || t->channel>1 || t->smith>=l->smith_types ||
        !finite_float(t->scale) || !finite_float(t->refpos) ||
        (t->enabled && (t->scale<1e-30f || t->scale>1e20f)) || t->refpos < -1e6f || t->refpos > 1e6f) return false;
  }
  for (unsigned i=0;i<8;++i)
    if (v->mk[i].frequency>l->max_freq || v->mk[i].index>=l->max_points || v->mk[i].enabled>1) return false;
  return true;
}
bool h4_store_valid(const h4_store_record *r,const h4_store_limits *l) {
  if (!r || r->magic!=H4_STORE_MAGIC || r->version!=H4_STORE_VERSION || r->size!=sizeof(*r) ||
      r->checksum!=record_crc(r) || (r->active>=H4_MODE_PROFI && r->active!=H4_MODE_NONE)) return false;
  for (unsigned i=0;i<H4_MODE_PROFI;++i) {
    if (!valid_profile(&r->profile[i],l,i)) return false;
    if (r->profile[i].range.valid && h4_mode_group_for((h4_mode_id)i)==H4_GROUP_CABLE &&
        (!r->profile[i].range.vf || r->profile[i].range.vf>100)) return false;
  }
  return r->active==H4_MODE_NONE || r->profile[r->active].range.valid;
}
bool h4_store_same(const h4_store_record *a,const h4_store_record *b) {
  if (!a || !b || a->bands!=b->bands || memcmp(a->bounds,b->bounds,sizeof h4_manual)) return false;
  // Last active mode is navigation state, not a reason to rewrite the file.
  for (unsigned i=0;i<H4_MODE_PROFI;++i) {
    const h4_store_profile *x=&a->profile[i], *y=&b->profile[i];
    if (i!=H4_MODE_SWR && i!=H4_MODE_MULTI && i!=H4_MODE_RESPONSE && i!=H4_MODE_ANTENNA_ANALYSIS && i!=H4_MODE_CABLE_LOSS) {
      if (memcmp(x,y,sizeof(*x))) return false;
      continue;
    }
    // Dedicated modes' temporary sweep/zoom can change native marker coordinates.
    // These are not setup changes; the detail plot centers M1 on entry.
    if (memcmp(x,y,offsetof(h4_store_profile,view.mk)) ||
        memcmp(&x->view.flags,&y->view.flags,
               sizeof(x->view)-offsetof(h4_mode_view,flags))) return false;
    for (unsigned j=0;j<8;++j)
      if (x->view.mk[j].enabled!=y->view.mk[j].enabled) return false;
  }
  return true;
}
/* Only call after full validation. Never touch the live Profi snapshot. */
h4_mode_id h4_store_install(const h4_store_record *r,uint32_t bands) {
  memcpy(h4_manual,r->bounds,sizeof h4_manual);
  for (unsigned i=0;i<H4_MODE_PROFI;++i) {
    h4_mode_range *dst=h4_mode_range_for((h4_mode_id)i);
    h4_mode_view *view=h4_mode_view_for((h4_mode_id)i);
    if (r->profile[i].range.valid) {
      *dst=r->profile[i].range;*view=r->profile[i].view;
      if (bands!=r->bands) {dst->mask=0;dst->manual=true;}
    } else {h4_mode_defaults(dst);memset(view,0,sizeof(*view));}
  }
  return (h4_mode_id)r->active;
}
