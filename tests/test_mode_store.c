#include "mode_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static const h4_store_limits limits={1600,2000000000,21,401,0xffff,30,13,8,1};
static h4_store_record a,b,c;
int main(void) {
  h4_manual[0][0]=(h4_bounds){-70.5f,5};
  h4_manual[1][1]=(h4_bounds){-2,8.5f};
  h4_store_pack(&a,1,0,H4_MODE_NONE);
  memset(h4_manual,0,sizeof h4_manual);
  h4_store_pack(&b,2,0,H4_MODE_NONE);
  assert(!h4_store_same(&a,&b) && h4_store_valid(&a,&limits));
  h4_store_install(&a,0);
  assert(h4_manual[0][0].lo==-70.5f && h4_manual[1][1].hi==8.5f && !h4_manual[1][0].hi);
  memset(h4_manual,0,sizeof h4_manual);
  uint32_t bands=h4_store_band_hash(h4_default_bands,h4_default_band_count);
  h4_mode_range *r=h4_mode_range_for(H4_MODE_SWR), *multi=h4_mode_range_for(H4_MODE_MULTI), *profi=h4_mode_range_for(H4_MODE_PROFI);
  h4_mode_view *v=h4_mode_view_for(H4_MODE_SWR);
  h4_mode_defaults(r);r->range=(h4_range_t){7000000,7200000};r->mask=64;r->points=401;
  r->bandwidth=79;r->expansion=10;r->valid=true;r->power=2;r->cal_slot=0;r->swr_scale=4;r->swr_limit=3;
  r->delay[0]=1e-9f;r->offset=3.0f;
  *v=(h4_mode_view){.valid=true,.marker_previous_idx=-1};
  v->tr[0]=(h4_mode_trace){1,6,0,3,0.25f,1.0f};v->mk[0]=(h4_mode_marker){7100000,200,1};
  *multi=*r;multi->show_bands=false;multi->range=(h4_range_t){14000000,14350000};multi->points=101;
  *h4_mode_view_for(H4_MODE_MULTI)=*v;
  *profi=*r;profi->range.start=profi->range.stop=433000000;
  h4_store_pack(&a,1,bands,H4_MODE_SWR);assert(h4_store_valid(&a,&limits));
  assert(a.profile[H4_MODE_SWR].range.bandwidth==0&&a.profile[H4_MODE_SWR].range.power==H4_PROFILE_POWER_AUTO);
  r->bandwidth=511;r->power=3;h4_store_pack(&b,2,bands,H4_MODE_SWR);assert(h4_store_same(&a,&b));
  profi->range.start=12345678;h4_store_pack(&b,2,bands,H4_MODE_SWR);assert(h4_store_same(&a,&b));
  // Navigation and temporary SWR marker positions are not persistent setup changes.
  v->mk[0].frequency=7000000;v->mk[0].index=0;
  h4_store_pack(&b,2,bands,H4_MODE_MULTI);assert(h4_store_same(&a,&b));
  v->mk[0].frequency=7100000;v->mk[0].index=200;
  r->swr_limit=2;h4_store_pack(&b,2,bands,H4_MODE_SWR);assert(!h4_store_same(&a,&b));r->swr_limit=3;
  r->range.stop=7100000;h4_store_pack(&b,2,bands,H4_MODE_SWR);assert(!h4_store_same(&a,&b));
  assert(h4_store_valid(&b,&limits));
  assert(h4_store_install(&a,bands)==H4_MODE_SWR);
  assert(r->range.stop==7200000&&r->mask==64&&v->mk[0].index==200&&r->cal_slot==0&&r->swr_scale==4);
  assert(r->show_bands && !multi->show_bands);
  assert(multi->range.start==14000000&&multi->points==101&&profi->range.start==12345678);
  h4_store_install(&a,bands^1);assert(!r->mask&&r->manual&&r->range.stop==7200000);
  // Reject truncated records padded with erased bytes.
  for (unsigned n=0;n<sizeof(b);n+=2) {
    memset(&c,0xff,sizeof(c));memcpy(&c,&b,n);
    assert(!h4_store_valid(&c,&limits));
  }
  c=b;c.checksum^=1;assert(!h4_store_valid(&c,&limits));
  c=b;c.version=1;assert(!h4_store_valid(&c,&limits));
  c=b;c.size--;assert(!h4_store_valid(&c,&limits));
  r->points=65535;h4_store_pack(&c,3,bands,H4_MODE_SWR);assert(!h4_store_valid(&c,&limits));r->points=401;
  r->cal_slot=1;h4_store_pack(&c,3,bands,H4_MODE_SWR);assert(!h4_store_valid(&c,&limits));r->cal_slot=0;
  v->tr[0].scale=0;h4_store_pack(&c,3,bands,H4_MODE_SWR);assert(!h4_store_valid(&c,&limits));v->tr[0].scale=.25f;
  h4_mode_range *cable=h4_mode_range_for(H4_MODE_CABLE);
  *cable=*r;cable->swr_scale=0;cable->swr_limit=0;cable->vf=69;cable->expansion=5;
  *h4_mode_view_for(H4_MODE_CABLE)=*v;
  h4_store_pack(&c,3,bands,H4_MODE_CABLE);assert(h4_store_valid(&c,&limits));
  assert(h4_store_install(&c,bands^1)==H4_MODE_CABLE);
  assert(cable->vf==69&&cable->expansion==5);
  cable->expansion=10;h4_store_pack(&c,3,bands,H4_MODE_CABLE);assert(!h4_store_valid(&c,&limits));
  cable->vf=100;cable->expansion=1;h4_store_pack(&c,3,bands,H4_MODE_CABLE);assert(!h4_store_valid(&c,&limits));
  cable->expansion=0;
  h4_mode_range *tdr=h4_mode_range_for(H4_MODE_TDR);
  *tdr=*cable;tdr->vf=69;tdr->expansion=5;tdr->cable_len=20;tdr->swr_scale=1;
  *h4_mode_view_for(H4_MODE_TDR)=*v;
  h4_store_pack(&c,3,bands,H4_MODE_TDR);assert(h4_store_valid(&c,&limits));
  tdr->cable_len=21;h4_store_pack(&c,3,bands,H4_MODE_TDR);assert(!h4_store_valid(&c,&limits));tdr->cable_len=20;
  tdr->swr_scale=3;h4_store_pack(&c,3,bands,H4_MODE_TDR);assert(!h4_store_valid(&c,&limits));tdr->swr_scale=1;
  tdr->expansion=10;h4_store_pack(&c,3,bands,H4_MODE_TDR);assert(!h4_store_valid(&c,&limits));tdr->expansion=5;
  h4_store_pack(&c,3,bands,H4_MODE_TDR);assert(h4_store_valid(&c,&limits));
  assert(h4_store_install(&c,bands)==H4_MODE_TDR && tdr->cable_len==20 && tdr->expansion==5 && tdr->swr_scale==1);
  h4_store_pack(&a,UINT32_MAX,bands,H4_MODE_PROFI);h4_store_pack(&b,0,bands,H4_MODE_PROFI);
  assert(a.active==H4_MODE_NONE&&h4_store_valid(&b,&limits));
  printf("SD profile record %zu B: CRC, versions, all interrupted writes, independent modes, changed bands: PASS\n",sizeof(a));
}
