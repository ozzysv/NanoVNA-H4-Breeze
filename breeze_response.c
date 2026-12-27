#include "breeze_response.h"
#include <string.h>
#include <math.h>

// Favor flash size for sweep setup and analysis. Keep per-point lookup at -O2.
#pragma GCC push_options
#pragma GCC optimize ("Os")

static bool valid_sweep(const breeze_response_sweep_t *s) {
  return s->range.start < s->range.stop && s->points >= 2 &&
         s->points <= BR_POINTS_MAX && s->graph < BR_GRAPH_TOTAL;
}
/* The target uses -ffast-math, so do not depend on isfinite(). */
static bool finite_value(float v) {
  uint32_t bits;
  memcpy(&bits,&v,sizeof(bits));
  return (bits & UINT32_C(0x7f800000)) != UINT32_C(0x7f800000);
}
float breeze_cable_loss(const float s[2], bool transmission) {
  if(!finite_value(s[0]) || !finite_value(s[1])) return NAN;
  float m=s[0]*s[0]+s[1]*s[1];
  if(!finite_value(m) || m<=0.0f) return NAN;
  // Negative loss (calibration overshoot) is intentionally not clipped.
  return -(transmission?10.0f:5.0f)*log10f(m);
}
float breeze_cable_s21_limit(h4_range_t range,unsigned points,float vf) {
  if(points<2 || points>BR_POINTS_MAX || range.stop<=range.start || !(vf>0 && vf<=100))return 0;
  uint32_t span=range.stop-range.start,n=points-1,step=span/n+(span%n!=0);
  return 1498962.29f*vf/step;
}
float breeze_cable_s21_length(h4_range_t range,unsigned points,const float (*s)[2],float vf) {
  float limit=breeze_cable_s21_limit(range,points,vf);
  if(!s || !(limit>0) || range.stop-range.start<points-1 || points<3) return 0;
  breeze_response_sweep_t sw={range,points,BR_GRAPH_LOSS_S21};
  // Streaming phase unwrap and centered linear regression (no sample buffer).
  // Reject a weak transmission, large adjacent rotation and curved phase.
  float phase=0,sx=0,sy=0,sxx=0,sxy=0,syy=0;
  for(unsigned i=0;i<points;++i) {
    float a=s[i][0],b=s[i][1],m=a*a+b*b;
    if(!finite_value(a)||!finite_value(b)||!finite_value(m)||m<0.0001f||m>1.21f)return 0;
    if(i) {
      float p=s[i-1][0],q=s[i-1][1];
      float d=atan2f(p*b-q*a,p*a+q*b);
      if(!finite_value(d)||fabsf(d)>2.5f)return 0;
      phase+=d;
    }
    float x=(float)(breeze_response_frequency(&sw,i)-range.start)/(float)(range.stop-range.start)-0.5f;
    sx+=x;sy+=phase;sxx+=x*x;sxy+=x*phase;syy+=phase*phase;
  }
  float n=(float)points,xx=sxx-sx*sx/n,xy=sxy-sx*sy/n;
  if(!(xx>0))return 0;
  float slope=xy/xx,variance=(syy-sy*sy/n-xy*slope)/n;
  if(!finite_value(slope)||!finite_value(variance)||slope>=-0.01f || variance>0.09f)return 0;
  float length=-slope*477134.52f*vf/(float)(range.stop-range.start);
  return finite_value(length)&&length>0 && length<limit*0.8f?length:0;
}
void breeze_response_open(breeze_response_workspace_t *w,h4_range_t base,
                          uint16_t points) {
  memset(w,0,sizeof(*w));
  w->base=base;
  w->zoom=1;
  w->marker=points/2;
}
bool breeze_response_begin(breeze_response_workspace_t *w,h4_range_t range,
                           uint16_t points,breeze_response_graph_t graph) {
  w->ready=false;
  w->filter.valid=0;
  w->antenna.res.hz=w->antenna.min.hz=0;
  w->live=(breeze_response_sweep_t){range,points,0};
  if ((unsigned)graph>=BR_GRAPH_TOTAL) {w->live.points=0;return false;}
  w->live.graph=graph;
  if (!valid_sweep(&w->live)) return false;
  if (w->marker>=points) w->marker=points-1;
  return true;
}
void breeze_response_commit(breeze_response_workspace_t *w) {
  w->ready=valid_sweep(&w->live);
}
bool breeze_response_store(breeze_response_workspace_t *w,unsigned trace_id) {
  if (!w->ready || trace_id>=2 || !valid_sweep(&w->live)) return false;
  if((w->live.graph>=BR_GRAPH_LOSS_S11 || w->live.graph==BR_GRAPH_S21_ONLY) && trace_id!=0)return false;
  if(w->live.graph==BR_GRAPH_SMITH) {
    if(trace_id!=0)return false;
    memcpy(w->smith_memory_im,w->value[1],w->live.points*sizeof(float));
  }
  memcpy(w->memory,w->value[trace_id],w->live.points*sizeof(float));
  w->stored=w->live;
  w->stored_trace=trace_id;
  w->memory_valid=w->memory_visible=true;
  return true;
}
bool breeze_smith_xy(float re,float im,int cx,int cy,int radius,int *x,int *y) {
  if(!finite_value(re)||!finite_value(im)||re < -1.0f||re > 1.0f||im < -1.0f||im > 1.0f||re*re+im*im>1.0f)return false;
  float dx=re*radius,dy=im*radius;
  *x=cx+(int)(dx+(dx>=0?0.5f:-0.5f));
  *y=cy-(int)(dy+(dy>=0?0.5f:-0.5f));
  return true;
}
void breeze_response_clear(breeze_response_workspace_t *w) {
  w->memory_valid=w->memory_visible=false;
  w->stored.points=0;
}
uint32_t breeze_response_frequency(const breeze_response_sweep_t *s,unsigned i) {
  if (!valid_sweep(s) || i>=s->points) return 0;
  uint32_t steps=s->points-1,span=s->range.stop-s->range.start;
  return s->range.start+(span/steps)*i+(steps/2+(span%steps)*i)/steps;
}
/* Conservative Quick cable estimator. This deliberately does not call the
 * legacy prepare_s11_cable(): that function updates native markers/state and
 * also treats the first arbitrary zero crossing as a quarter wavelength.
 * Thresholds are acceptance heuristics, not a guarantee of unambiguous length. */
static bool cable_sample(const float v[2]) {
  if (!finite_value(v[0]) || !finite_value(v[1])) return false;
  float rho2=v[0]*v[0]+v[1]*v[1];
  // Allow modest calibration overshoot; reject weak/invalid reflections.
  return finite_value(rho2) && rho2>=0.01f && rho2<=1.21f;
}
/* Walk out from a peak/notch within a contiguous run of valid samples.
 * Never bridge invalid measurements or extrapolate outside the sweep. */
static bool filter_cutoff(const breeze_response_workspace_t *w, unsigned anchor,
                          int dir, bool notch, float level, uint32_t *hz) {
  int i=(int)anchor;
  for (;;) {
    int j=i+dir;
    if (j<0 || j>=w->live.points) return false;
    float a=w->value[0][i], b=w->value[0][j];
    if (!finite_value(b)) return false;
    if (notch ? b>=level : b<=level) {
      uint32_t fa=breeze_response_frequency(&w->live,i);
      uint32_t fb=breeze_response_frequency(&w->live,j);
      // Interpolate with ascending frequency, so rounding is symmetric.
      if (fa>fb) {uint32_t f=fa;fa=fb;fb=f;float v=a;a=b;b=v;}
      if (fa==fb) {*hz=fa;return true;}
      float t=(level-a)/(b-a);
      // The endpoint may be exactly on the threshold. Clamp before the
      // integer conversion, including on very wide uint32_t ranges.
      uint32_t span=fb-fa;
      float offset=t*(float)span+0.5f;
      *hz=offset<=0.0f?fa:offset>=(float)span?fb:fa+(uint32_t)offset;
      return true;
    }
    i=j;
  }
}
void breeze_response_analyze(breeze_response_workspace_t *w,unsigned analysis) {
  breeze_response_filter_t *r=&w->filter;
  *r=(breeze_response_filter_t){0};
  if (!w->ready || !valid_sweep(&w->live) || w->live.graph>=BR_GRAPH_COUNT || analysis==BR_ANALYSIS_OFF ||
      analysis>=BR_ANALYSIS_COUNT) return;
  int peak=-1, dip=-1;
  for (unsigned i=0;i<w->live.points;++i) {
    float v=w->value[0][i];
    if (!finite_value(v)) continue;
    if (peak<0 || v>w->value[0][peak]) peak=i;
    if (dip<0 || v<w->value[0][dip]) dip=i;
  }
  if (peak<0) return;
  float level=w->value[0][peak]-3.0f;
  if (!(level<w->value[0][peak])) return;
  bool notch=analysis==BR_ANALYSIS_BSF;
  unsigned anchor=notch?dip:peak;
  if (notch && !(w->value[0][anchor]<level)) return;
  r->level_db=level;
  if (analysis!=BR_ANALYSIS_LPF && filter_cutoff(w,anchor,-1,notch,level,&r->low_hz))
    r->valid|=BR_CUT_LOW;
  if (analysis!=BR_ANALYSIS_HPF && filter_cutoff(w,anchor,1,notch,level,&r->high_hz))
    r->valid|=BR_CUT_HIGH;
}
/* Reject non-finite, non-passive and singular samples rather than using
 * the absolute-R convention of the legacy display for resonance ranking. */
static bool antenna_sample(const float v[2],float z0,float *r,float *x,float *rho2) {
  if(!finite_value(v[0]) || !finite_value(v[1]))return false;
  float a=v[0],b=v[1];
  *rho2=a*a+b*b;
  if(!finite_value(*rho2) || *rho2>=1.0f)return false;
  float d=(1.0f-a)*(1.0f-a)+b*b;
  if(d<=0.0f)return false;
  *r=z0*(1.0f-*rho2)/d;*x=2.0f*z0*b/d;
  return finite_value(*r)&&finite_value(*x)&&*r>0.0f;
}
bool breeze_response_antenna_detail(const float s11[2],float z0,uint32_t hz,
                                    breeze_antenna_detail_t *out) {
  if(!out)return false;
  *out=(breeze_antenna_detail_t){0};
  float r,x,rho2;
  if(!s11 || !hz || !finite_value(z0) || z0<=0.0f ||
     !antenna_sample(s11,z0,&r,&x,&rho2))return false;
  float rho=sqrtf(rho2),omega=6.28318530718f*(float)hz;
  out->r=r;out->x=x;
  out->swr=(1.0f+rho)*(1.0f+rho)/(1.0f-rho2);
  out->z=sqrtf(r*r+x*x);
  out->matched=rho2==0.0f;
  out->equivalent=x>0.0f?x/omega:x<0.0f?-1.0f/(omega*x):0.0f;
  return finite_value(out->swr) && finite_value(out->z) &&
         finite_value(out->equivalent);
}
static void antenna_res_candidate(breeze_antenna_point_t *res,uint32_t hz,
                                  unsigned i,float r,float z0) {
  // At X=0 the SWR is exactly max(R/Z0,Z0/R).
  if(!hz || !finite_value(r) || r<=0.0f)return;
  float swr=r>=z0?r/z0:z0/r;
  if(!finite_value(swr))return;
  if(!res->hz || swr<res->swr || (swr==res->swr && hz<res->hz))
    *res=(breeze_antenna_point_t){hz,r,0.0f,swr,i};
}
void breeze_response_analyze_antenna(breeze_response_workspace_t *w,
                                     const float (*s11)[2],float z0) {
  breeze_antenna_result_t *out=&w->antenna;
  *out=(breeze_antenna_result_t){0};
  if(!w->ready || !valid_sweep(&w->live) || w->live.graph<BR_GRAPH_COUNT ||
     !s11 || !finite_value(z0) || z0<=0.0f)return;
  float prev_r=0,prev_x=0,best=1.0f;
  bool prev=false;
  for(unsigned i=0;i<w->live.points;++i) {
    float r,x,rho2;
    if(!antenna_sample(s11[i],z0,&r,&x,&rho2)){prev=false;continue;}
    uint32_t hz=breeze_response_frequency(&w->live,i);
    if(rho2<best) {
      best=rho2;
      out->min=(breeze_antenna_point_t){hz,r,x,0.0f,i};
    }
    if(prev) {
      uint32_t fa=breeze_response_frequency(&w->live,i-1);
      // A completely flat zero-reactance interval has no unique resonance.
      if(x==0.0f && prev_x!=0.0f)antenna_res_candidate(&out->res,hz,i,r,z0);
      else if(prev_x==0.0f && x!=0.0f)antenna_res_candidate(&out->res,fa,i-1,prev_r,z0);
      else if((prev_x<0.0f && x>0.0f)||(prev_x>0.0f && x<0.0f)) {
        // Stable fraction even for large opposite-sign reactances.
        float a=fabsf(prev_x),b=fabsf(x),t=a>=b?1.0f/(1.0f+b/a):(a/b)/(1.0f+a/b);
        uint32_t span=hz-fa;
        float offset=t*(float)span+0.5f;
        uint32_t f=offset>=(float)span?hz:fa+(uint32_t)offset;
        antenna_res_candidate(&out->res,f,i-1,(1.0f-t)*prev_r+t*r,z0);
      }
    }
    prev=true;prev_r=r;prev_x=x;
  }
  if(out->min.hz) {
    float rho=sqrtf(best);
    // Stable denominator near |Gamma|=1.
    out->min.swr=(1.0f+rho)*(1.0f+rho)/(1.0f-best);
  }
}
#pragma GCC pop_options
bool breeze_response_memory_at(const breeze_response_workspace_t *w,uint32_t f,
                               float *value) {
  const breeze_response_sweep_t *s=&w->stored;
  if (s->graph==BR_GRAPH_SMITH || !w->memory_valid || !w->memory_visible || !valid_sweep(s) ||
      f<s->range.start || f>s->range.stop || !value) return false;
  /* A saved second trace is meaningful only on the matching vertical scale.
   * S21 LogMag always has the same scale in all Frequency Response modes. */
  if (!breeze_response_memory_compatible(s->graph,w->live.graph,w->stored_trace)) return false;
  unsigned lo=0,hi=s->points-1;
  while (lo<hi) {
    unsigned mid=(lo+hi)/2;
    if (breeze_response_frequency(s,mid)<f) lo=mid+1;
    else hi=mid;
  }
  uint32_t upper=breeze_response_frequency(s,lo);
  float b=w->memory[lo];
  if (!finite_value(b)) return false;
  if (upper==f || !lo) {*value=b;return true;}
  uint32_t lower=breeze_response_frequency(s,lo-1);
  float a=w->memory[lo-1];
  if (!finite_value(a) || upper<=lower) return false;
  float t=(float)(f-lower)/(float)(upper-lower);
  if (breeze_response_kind(s->graph,w->stored_trace)==BR_VALUE_PHASE) {
    float d=b-a;
    if (d>180.0f) d-=360.0f;
    if (d<-180.0f) d+=360.0f;
    float v=a+t*d;
    if (v>180.0f) v-=360.0f;
    if (v<-180.0f) v+=360.0f;
    *value=v;
  } else *value=(1.0f-t)*a+t*b;
  return true;
}
#pragma GCC push_options
#pragma GCC optimize ("Os")
bool breeze_response_zoom_range(h4_range_t base,uint32_t center,unsigned zoom,
                                h4_range_t *out) {
  if (!out || base.start>=base.stop || (zoom!=1 && zoom!=2 && zoom!=4)) return false;
  uint32_t width=(base.stop-base.start)/zoom;
  if (!width) return false;
  if (center<base.start) center=base.start;
  if (center>base.stop) center=base.stop;
  uint32_t start=center-base.start>=width/2 ? center-width/2 : base.start;
  if (start>base.stop-width) start=base.stop-width;
  *out=(h4_range_t){start,start+width};
  return true;
}

/* UI display limit only: absurd finite values are not useful axis bounds.
 * Actual measured samples and marker readings are never modified. */
#define BR_AXIS_LIMIT 1000000.0f
breeze_value_kind_t breeze_response_kind(unsigned g,unsigned c) {
  static const uint8_t kinds[BR_GRAPH_TOTAL][2]={
    {BR_VALUE_DB,BR_VALUE_SWR},{BR_VALUE_DB,BR_VALUE_DB},{BR_VALUE_DB,BR_VALUE_PHASE},{BR_VALUE_DB,BR_VALUE_DB},
    {BR_VALUE_R,BR_VALUE_X},{BR_VALUE_SWR,BR_VALUE_X},{BR_VALUE_Z,BR_VALUE_PHASE},{BR_VALUE_R,BR_VALUE_X},
    {BR_VALUE_LOSS,BR_VALUE_LOSS},{BR_VALUE_LOSS,BR_VALUE_LOSS}
  };
  return g<BR_GRAPH_TOTAL && c<2?kinds[g][c]:BR_VALUE_DB;
}
bool breeze_response_memory_compatible(unsigned stored,unsigned live,unsigned c) {
  if(stored>=BR_GRAPH_TOTAL || live>=BR_GRAPH_TOTAL || c>=2)return false;
  if(c && (stored==BR_GRAPH_S21_ONLY || live==BR_GRAPH_S21_ONLY))return false;
  if(stored>=BR_GRAPH_LOSS_S11 || live>=BR_GRAPH_LOSS_S11)return stored==live && c==0;
  if(stored==BR_GRAPH_SMITH || live==BR_GRAPH_SMITH)return stored==live && c==0;
  return stored==live || (stored<BR_GRAPH_COUNT && live<BR_GRAPH_COUNT && c==0);
}
static void axis_defaults(unsigned kind,float *lo,float *hi,float *span) {
  static const float limits[][3]={{-60,0,6},{1,5,0.6f},{-180,180,60},
                                  {0,300,30},{-150,150,30},{0,300,30},{0,12,1.2f}};
  *lo=limits[kind][0];*hi=limits[kind][1];*span=limits[kind][2];
}
static bool axis_sample(float v,unsigned kind) {
  return finite_value(v) && (kind!=1 || v>=1.0f) &&
         (kind!=2 || (v>=-180.0f && v<=180.0f)) && (kind!=BR_VALUE_Z || v>=0.0f);
}
static float nice_step(float v) {
  float decade=1.0f;
  if (v<=0.0f) return 1.0f;
  while (v>10.0f*decade) decade*=10.0f;
  while (v<=decade) decade*=0.1f;
  float f=v/decade;
  return decade*(f<=1.00001f?1.0f:f<=2.00001f?2.0f:f<=2.50001f?2.5f:f<=3.00001f?3.0f:f<=4.00001f?4.0f:f<=5.00001f?5.0f:f<=6.00001f?6.0f:f<=8.00001f?8.0f:10.0f);
}
void breeze_response_scale_reset(breeze_response_workspace_t *w,unsigned c) {
  if(c>=2 || (w->manual_scale & (1u<<c))) return;
  unsigned kind=breeze_response_kind(w->live.graph,c);
  float lo,hi,span;axis_defaults(kind,&lo,&hi,&span);
  w->axis[c]=(breeze_response_axis_t){lo,hi,0,false};
}
bool breeze_response_scale_update(breeze_response_workspace_t *w,unsigned c,unsigned policy) {
  if(c>=2) return false;
  if(w->manual_scale & (1u<<c)){w->axis[c].valid=true;return false;}
  unsigned kind=breeze_response_kind(w->live.graph,c);
  float dlo,dhi,minspan;axis_defaults(kind,&dlo,&dhi,&minspan);
  float lo=dlo,hi=dhi, mn=BR_AXIS_LIMIT,mx=-BR_AXIS_LIMIT;
  bool any=false;
  bool amin=policy==BR_SCALE_AUTO_MIN || policy==BR_SCALE_AUTO_BOTH;
  bool amax=policy==BR_SCALE_AUTO_MAX || policy==BR_SCALE_AUTO_BOTH;
  if((amin||amax) && w->ready && valid_sweep(&w->live)) for(unsigned i=0;i<w->live.points;++i) {
    float v=w->value[c][i];if(!axis_sample(v,kind)) continue;
    v=fmaxf(-BR_AXIS_LIMIT,fminf(BR_AXIS_LIMIT,v));
    mn=fminf(mn,v);mx=fmaxf(mx,v);any=true;
  }
  if(any && (amin||amax)) {
    float pad=fmaxf((mx-mn)*0.05f,minspan/12.0f);
    if(amin && amax) {
      lo=mn-pad;hi=mx+pad;
      if(hi-lo<minspan) {float mid=(hi+lo)*0.5f;lo=mid-minspan*0.5f;hi=mid+minspan*0.5f;}
      if(kind==1 && lo<1.0f) {hi+=1.0f-lo;lo=1.0f;}
      if(kind==BR_VALUE_Z && lo<0.0f) {hi-=lo;lo=0.0f;}
      if(kind==2) {lo=fmaxf(-180.0f,lo);hi=fminf(180.0f,hi);if(hi-lo<minspan){if(lo<=-180.0f)hi=lo+minspan;else lo=hi-minspan;}}
      float step=nice_step((hi-lo)/6.0f), bottom;
      for(;;) {
        bottom=floorf(lo/step+0.00001f)*step;
        if(kind==1) bottom=fmaxf(1.0f,bottom);
        if(kind==BR_VALUE_Z) bottom=fmaxf(0.0f,bottom);
        if(kind==2) bottom=fmaxf(-180.0f,bottom);
        if(bottom+6.0f*step>=hi-0.00001f) break;
        step=nice_step(step*1.1f);
      }
      lo=bottom;hi=bottom+6.0f*step;
      if(kind==2 && hi>180.0f){hi=180.0f;lo=fmaxf(-180.0f,hi-6.0f*step);}
    } else if(amax) {
      hi=lo+6.0f*nice_step(fmaxf(minspan,mx+pad-lo)/6.0f);
      if(kind==2) hi=fminf(180.0f,hi);
    } else {
      lo=hi-6.0f*nice_step(fmaxf(minspan,hi-mn+pad)/6.0f);
      if(kind==1) lo=fmaxf(1.0f,lo);
      if(kind==BR_VALUE_Z) lo=fmaxf(0.0f,lo);
      if(kind==2) lo=fmaxf(-180.0f,lo);
    }
  }
  breeze_response_axis_t *a=&w->axis[c];
  if(a->valid && !any && (amin||amax)) return false;
  if(a->valid && any && (amin||amax)) {
    float span=a->hi-a->lo;
    // Expand immediately only if data cross an automatic edge; contract
    // after three consecutive frames with a meaningful reduction/shift.
    bool expand=(amin && mn<a->lo && lo<a->lo) || (amax && mx>a->hi && hi>a->hi);
    bool change=(amin && fabsf(lo-a->lo)>=span/6.0f) || (amax && fabsf(hi-a->hi)>=span/6.0f);
    if(!expand) {
      if(!change){a->shrink=0;return false;}
      if(++a->shrink<3) return false;
    }
  }
  bool changed=!a->valid || lo!=a->lo || hi!=a->hi;
  *a=(breeze_response_axis_t){lo,hi,0,true};return changed;
}
#pragma GCC pop_options
bool breeze_response_clip(const breeze_response_axis_t *axis,float *x0,float *a,float *x1,float *b) {
  if(!finite_value(*a)||!finite_value(*b)) return false;
  float lo=axis->lo,hi=axis->hi;
  if((*a<lo && *b<lo)||(*a>hi && *b>hi)) return false;
  if(*a>=lo && *a<=hi && *b>=lo && *b<=hi) return true;
  // Scale very large finite samples before computing intersections to
  // avoid overflow in the difference, without creating an edge plateau.
  float m=fmaxf(1.0f,fmaxf(fabsf(*a),fabsf(*b)));
  float aa=*a/m,bb=*b/m,dx=*x1-*x0,ox=*x0;
  if(*a<lo||*a>hi){float v=*a<lo?lo:hi;*x0=ox+dx*((v/m-aa)/(bb-aa));*a=v;}
  if(*b<lo||*b>hi){float v=*b<lo?lo:hi;*x1=ox+dx*((v/m-aa)/(bb-aa));*b=v;}
  return true;
}

#include "breeze_cable_adaptive.h"

#pragma GCC push_options
#pragma GCC optimize ("Os")
static bool adaptive_read(breeze_cable_read_fn read,void *ctx,unsigned band,uint32_t hz,
                          float s[2],uint16_t *samples) {
  ++*samples;
  return read(ctx,band,hz,s);
}
static unsigned adaptive_band(uint32_t hz) {return hz>=BR_CABLE_SD_SWITCH;}

/* Search the first clockwise half-turn, not a later periodic crossing.
 * Returns false only on acquisition failure; a rejected cable is a valid
 * search outcome with no measurement flags. No sample history or allocation. */
bool breeze_cable_adaptive(breeze_cable_read_fn read,void *ctx,bool measure_vf,
                           float known,breeze_cable_result_t *out,uint16_t *samples) {
  *samples=0;*out=(breeze_cable_result_t){.status=BR_CABLE_BAD_INPUT};
  if(!read || !finite_value(known) || known<=0 || (!measure_vf && known>100))return true;
  uint32_t fa=BR_CABLE_SD_START;
  float a[2],b[2];
  if(!adaptive_read(read,ctx,0,fa,a,samples))return false;
  out->status=BR_CABLE_CHECK_REFLECTION;
  if(!cable_sample(a))return true;
  float sign=a[0]<0?-1.0f:1.0f;
  a[0]*=sign;a[1]*=sign;
  // Port mismatch can rotate a shorted 93-ohm, 120 m cable beyond
  // 45 degrees at 50 kHz. Permit up to 60 degrees, then still enforce
  // start <= quarter-wave / 4 and the first-half-turn checks below.
  if(a[0]<=0 || fabsf(a[1])>1.7320508f*a[0]) {out->status=BR_CABLE_CHECK_RANGE;return true;}
  float phase=atan2f(a[1],a[0]);
  for(;;) {
    uint32_t fb=fa+(fa+8u)/16u; // 6.25%, nearest integer Hz
    if(fb>BR_CABLE_SD_STOP)fb=BR_CABLE_SD_STOP;
    if(fb<=fa){out->status=BR_CABLE_CHECK_RANGE;return true;}
    if(!adaptive_read(read,ctx,adaptive_band(fb),fb,b,samples))return false;
    if(!cable_sample(b))return true;
    b[0]*=sign;b[1]*=sign;
    float d=atan2f(a[0]*b[1]-a[1]*b[0],a[0]*b[0]+a[1]*b[1]);
    phase+=d;
    if(!finite_value(d)||fabsf(d)>.8f||phase>.2f||phase< -3.8f)return true;
    if(a[1]<0 && b[1]>=0 && b[0]<-.1f && phase< -2.7f) {
      // Repeat the entire bracket under ONE calibration. The overlap covers
      // the 6.25% step and the 2% margin even at the 4.5 MHz switch.
      uint32_t lo=fa-fa/50u,hi=fb+fb/50u;
      if(hi>BR_CABLE_SD_STOP)hi=BR_CABLE_SD_STOP;
      uint32_t mid=lo+(hi-lo)/2u;
      unsigned band=adaptive_band(mid);
      if(!band && hi>BR_CABLE_SD_LOW_STOP)band=1;
      if(band && lo<BR_CABLE_SD_HIGH_START)band=0;
      if((!band && hi>BR_CABLE_SD_LOW_STOP)||(band && lo<BR_CABLE_SD_HIGH_START))return true;
      float sx=0,sy=0,sxx=0,sxy=0,syy=0,first=0,last=0;
      for(unsigned j=0;j<9;++j) {
        uint32_t f=lo+(uint32_t)(((uint64_t)(hi-lo)*j+4)/8);
        if(!adaptive_read(read,ctx,band,f,b,samples))return false;
        if(!cable_sample(b)||sign*b[0]>=-.08f)return true;
        float x=((float)f-(float)mid)/(float)mid,y=sign*b[1];
        if(j==0)first=y;
        if(j==8)last=y;
        sx+=x;sy+=y;sxx+=x*x;sxy+=x*y;syy+=y*y;
      }
      float xx=sxx-sx*sx/9.0f,xy=sxy-sx*sy/9.0f;
      if(!(xx>0)||!(xy>0)||first>=0||last<=0)return true;
      float slope=xy/xx,offset=(sy-slope*sx)/9.0f;
      float root=(float)mid*(1.0f-offset/slope);
      float variance=(syy-sy*sy/9.0f-xy*slope)/9.0f;
      float tolerance=fmaxf(.025f,.15f*fabsf(slope*(float)(hi-lo)/(float)mid));
      if(!finite_value(root)||!finite_value(variance)||root<(float)lo||root>(float)hi||
         root<4.0f*BR_CABLE_SD_START||variance>tolerance*tolerance)return true;
      uint32_t post=(uint32_t)(root*1.07f+.5f);
      if(post>BR_CABLE_SD_STOP||post<=(uint32_t)root){out->status=BR_CABLE_CHECK_RANGE;return true;}
      if(!adaptive_read(read,ctx,adaptive_band(post),post,b,samples))return false;
      if(!cable_sample(b)||sign*b[0]>=-.08f||sign*b[1]<=0)return true;
      // Eighth-wave impedance estimate, using the same model as Quick mode.
      uint32_t fz=(uint32_t)(root*.5f+.5f);
      if(!adaptive_read(read,ctx,adaptive_band(fz),fz,b,samples))return false;
      out->quarter_hz=root;out->delay_ns=250000000.0f/root;
      out->valid=BR_CABLE_QUARTER;out->termination=sign<0?BR_CABLE_TERM_SHORT:BR_CABLE_TERM_OPEN;
      out->status=BR_CABLE_OK;
      float electrical=74948114.5f/root;
      if(measure_vf) {
        out->length_m=known;out->valid|=BR_CABLE_LENGTH;
        float vf=100.0f*known/electrical;
        if(finite_value(vf)&&vf>0&&vf<=100){out->vf_percent=vf;out->valid|=BR_CABLE_VF;}
        else out->status=BR_CABLE_CHECK_VF;
      } else {
        out->length_m=electrical*known*.01f;out->vf_percent=known;
        out->valid|=BR_CABLE_LENGTH|BR_CABLE_VF;
      }
      if(cable_sample(b)&&sign*b[1]<0) {
        float den=(1-b[0])*(1-b[0])+b[1]*b[1];
        if(den>1e-6f){float z=fabsf(100.0f*b[1]/den);if(finite_value(z)&&z>0){out->z0_ohm=z;out->valid|=BR_CABLE_Z0;}}
      }
      return true;
    }
    fa=fb;a[0]=b[0];a[1]=b[1];
  }
}
#pragma GCC pop_options
