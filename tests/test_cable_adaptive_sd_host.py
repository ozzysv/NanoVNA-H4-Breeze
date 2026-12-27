"""Compile the production SD reader and adaptive estimator with mocked RF/FatFs.
No physical SD, hardware calibration, or internal flash is accessed."""
from pathlib import Path
import os, re, shlex, subprocess, tempfile, sys

root = Path(__file__).resolve().parents[1]
h = (root/'nanovna.h').read_text()
storage = (root/'data_storage.c').read_text()
def part(s,a,b):
    start=s.index(a); return s[start:s.index(b,start)]
header = '#include <stdint.h>\n#include <stddef.h>\n#include <stdbool.h>\n#include <string.h>\n#include <math.h>\n#include <assert.h>\n#include <stdio.h>\n#include <stdlib.h>\n'
header += 'typedef uint32_t freq_t;\n'
for name in ['SWEEP_POINTS_MAX','CAL_TYPE_COUNT','MAX_PALETTE','PROPERTIES_MAGIC']:
    header += re.search(r'^#define '+name+r'\s+.*$',h,re.M).group()+'\n'
header += '\n'.join(re.findall(r'^#define CALSTAT_.*$',h,re.M))+'\n'
header += part(h,'#define STORED_TRACES','void set_trace_type(')
header += 'static inline uint32_t __ROR(uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));}\n'
header += part(storage,'uint32_t caldata_checksum_update(', '\nstatic uint32_t checksum(')
# Real structures and checksum, stand-ins for the hardware only.
test = r'''
#include "breeze_cable_adaptive.h"
properties_t current_props;
static properties_t files[3], snapshot;
float measured[2][SWEEP_POINTS_MAX][2];
typedef unsigned UINT;
typedef enum {FR_OK,FR_NO_FILE,FR_DISK_ERR,FR_NOT_READY} FRESULT;
#define FA_OPEN_EXISTING 0
#define FA_READ 1
static unsigned fs_obj,fs_file_obj;
#define fs_volume (&fs_obj)
#define fs_file (&fs_file_obj)
static bool mounted,present[3]={true,true,true},mount_error,usb,error_read,short_read,close_error;
static int active=-1;
static unsigned pos,opens,reads,bytes,points,finishes,abort_at,harmonic_threshold=300000000;
static unsigned operation_requested;
static double length=.4,vf=.66,z0=50,loss=0;
static bool shorted,matched,mode_jump,real_cal;
static unsigned strategy;
static const uint32_t strategy_edges[][7]={{100000000,130000000,180000000,300000000,460000000,600000000,900000000},{120000000,300000000,400000000,588000000,900000000,0,0},{130000000,300000000,588000000,900000000,0,0,0}};
static int band_for(const char *p){if(!strcmp(p,"/CalibrationAdv/CABLOW.CAL"))return 0;if(!strcmp(p,"/CalibrationAdv/CABHIGH.CAL"))return 1;assert(!strcmp(p,"/CalibrationAdv/CABUHF.CAL"));return 2;}
static bool breeze_usb_storage_active(void){return usb;}
static void lcd_bulk_finish(void){assert(!mounted);}
static FRESULT f_mount(void *obj,const char *path,int now){(void)path;(void)now;assert(active<0);mounted=obj!=NULL;return obj&&mount_error?FR_NOT_READY:FR_OK;}
static FRESULT f_stat(const char *p,void *info){(void)info;assert(mounted&&active<0);return present[band_for(p)]?FR_OK:FR_NO_FILE;}
static FRESULT f_open(void *f,const char *p,int flags){(void)f;assert(mounted&&active<0&&flags==FA_READ);int b=band_for(p);if(!present[b])return FR_NO_FILE;active=b;pos=0;++opens;return FR_OK;}
static FRESULT f_close(void *f){(void)f;assert(active>=0);active=-1;return close_error?FR_DISK_ERR:FR_OK;}
static unsigned f_size(void *f){(void)f;assert(active>=0);return sizeof(properties_t);}
static FRESULT f_lseek(void *f,unsigned off){(void)f;assert(active>=0&&off<=sizeof(properties_t));pos=off;return FR_OK;}
static FRESULT f_read(void *f,void *dst,unsigned n,unsigned *got){(void)f;assert(active>=0&&pos+n<=sizeof(properties_t));++reads;bytes+=n;if(error_read)return FR_DISK_ERR;if(short_read)--n;memcpy(dst,(char *)&files[active]+pos,n);pos+=n;*got=n;return FR_OK;}
static unsigned si5351_get_harmonic_lvl(uint32_t f){
    if(!strategy)return f>harmonic_threshold;
    unsigned n=0;while(strategy_edges[strategy-1][n] && f>strategy_edges[strategy-1][n])++n;return n;
}
static bool breeze_measure_sd_s11(freq_t hz,float terms[CAL_TYPE_COUNT][2],float out[2],bool first){
    assert(active>=0&&mounted&&first==(points==0));
    // Coefficients are deliberately linear, distinct by term and band.
    for(unsigned t=0;t<3;++t)for(unsigned c=0;c<2;++c){
        double expected=active*10.0+t*2.0+c+hz*1e-8+(mode_jump && hz>harmonic_threshold?.5:0);
        if(!real_cal)assert(fabs(terms[t][c]-expected)<.00001);
        else assert(fabs(terms[t][c])<1000);
    }
    ++points;if(abort_at&&points>=abort_at){operation_requested=1;return false;}
    if(matched){out[0]=out[1]=0;return true;}
    double q=-4*3.14159265358979323846*hz*length/(299792458.0*vf);
    double a=pow(10.,-loss*sqrt(hz/1e7)*length/100./10.)*(shorted?-1:1);
    double x=a*cos(q),y=a*sin(q),k=(z0-50)/(z0+50),den=(1+k*x)*(1+k*x)+k*k*y*y;
    out[0]=((k+x)*(1+k*x)+k*y*y)/den;out[1]=y*(1-k*k)/den;
    return true;
}
static void breeze_measure_sd_finish(void){++finishes;memset(measured,0,sizeof measured);}
static const char *const cable_sd_names[]={"/CalibrationAdv/CABLOW.CAL","/CalibrationAdv/CABHIGH.CAL","/CalibrationAdv/CABUHF.CAL"};
static bool cable_cal_recover(void){return true;} // transaction fault tests are separate
#include "cable_adaptive_sd.inc"
#define FFT_SIZE 512
static float spi_buffer[FFT_SIZE][2];
#include "cable_tdr_sd.inc"
void native_fft(float a[][2],uint8_t dir);
void fft(float a[][2],uint8_t dir){assert(!mounted && active<0);native_fft(a,dir);}
static void file_sum(unsigned b){files[b].checksum=caldata_checksum_update(0,&files[b],offsetof(properties_t,checksum));}
static void fixture(void){
    memset(files,0,sizeof files);
    for(unsigned b=0;b<3;++b){properties_t *p=&files[b];p->magic=PROPERTIES_MAGIC;
        p->_cal_frequency0=cable_cal_start(b);
        p->_cal_frequency1=cable_cal_stop(b);
        p->_cal_sweep_points=SWEEP_POINTS_MAX;p->_cal_power=current_props._power;p->_cal_load_r=50;
        p->_cal_status=CALSTAT_APPLY|CALSTAT_ED|CALSTAT_ES|CALSTAT_ER;
        for(unsigned t=0;t<CAL_TYPE_COUNT;++t)for(unsigned i=0;i<SWEEP_POINTS_MAX;++i)for(unsigned c=0;c<2;++c){
            double f=p->_cal_frequency0+(double)(p->_cal_frequency1-p->_cal_frequency0)*i/(SWEEP_POINTS_MAX-1);
            p->_cal_data[t][i][c]=b*10.0+t*2.0+c+f*1e-8+(mode_jump && f>harmonic_threshold?.5:0);
        }
        file_sum(b);
        uint32_t check=0;const uint32_t *p32=(const uint32_t*)p;
        for(unsigned i=0;i<offsetof(properties_t,checksum)/4;++i)check=(check<<1|check>>31)+p32[i];
        assert(check==p->checksum);
    }
}
static unsigned run(bool measure_vf,float known,breeze_cable_result_t *r,uint16_t *n){
    points=opens=reads=bytes=finishes=operation_requested=0;
    unsigned s=breeze_sd_cable_search(measure_vf,known,r,n);
    assert(!mounted&&active<0);assert(!memcmp(&current_props,&snapshot,sizeof snapshot));
    assert(finishes==(s!=BR_SD_ABSENT&&!usb));
    return s;
}
static double oracle_weight(unsigned k,unsigned beta){
    double x=(double)k/BR_TDR_BINS,z=beta*beta*(1-x*x)/4.,term=1.,sum=1.;
    for(unsigned n=1;n<40;++n){term*=z/(n*n);sum+=term;}
    return sum;
}
static double oracle_at(const breeze_tdr_workspace_t *w,unsigned idx,unsigned window){
    unsigned beta=window==0?0:window==1?6:13;
    double sum=oracle_weight(0,beta),y=sum*w->dc;
    for(unsigned k=1;k<=BR_TDR_BINS;++k){
        double wt=oracle_weight(k,beta),a=2*3.14159265358979323846*k*idx/BR_TDR_FFT;
        y+=2*wt*(w->spectrum[k-1][0]*cos(a)-w->spectrum[k-1][1]*sin(a));sum+=2*wt;
    }
    return y/sum;
}
static unsigned tdr_run(breeze_tdr_workspace_t *w,unsigned range,unsigned vf_tenth,unsigned window){
    points=opens=reads=bytes=finishes=operation_requested=0;
    unsigned s=breeze_sd_tdr_scan(w,range,vf_tenth,window);
    assert(!mounted&&active<0);assert(!memcmp(&current_props,&snapshot,sizeof snapshot));
    assert(w->ready==(s==BR_SD_USED));
    return s;
}
static void tdr_tests(void){
    breeze_tdr_workspace_t w={0};
    const unsigned ranges[]={5,10,20,50,100,120},vfs[]={500,660,695,820,950,1000};
    unsigned cases=0;double worst=0,oracle_error=0,dc_error=0;
    z0=50;loss=0;matched=false;mode_jump=false;harmonic_threshold=300000000;fixture();
    for(unsigned r=0;r<6;++r)for(unsigned v=0;v<6;++v)for(unsigned u=0;u<2;++u)for(unsigned t=0;t<2;++t) {
        unsigned range=ranges[r],vf_tenth=vfs[v];vf=vf_tenth/1000.;shorted=t;present[2]=u;
        assert(breeze_tdr_plan(&w.plan,range,vf_tenth,u));
        assert(w.plan.step_hz*BR_TDR_BINS<=(u?900000000u:250000000u));
        assert(w.plan.last<=256&&w.plan.last*w.plan.spacing_m+1e-5>=range);
        assert(256*w.plan.spacing_m+1e-5>=range);
        // Use an off-grid reflection well inside the requested range.
        length=range*.713;
        assert(tdr_run(&w,range,vf_tenth,BR_TDR_NORMAL)==BR_SD_USED);
        assert(points==203);assert(w.collected);
        dc_error=fmax(dc_error,fabs(w.dc-(shorted?-1:1)));
        for(unsigned window=0;window<3;++window){
            assert(breeze_tdr_transform(&w,spi_buffer,window));
            unsigned peak=0;
            for(unsigned k=0;k<=w.plan.last;++k){
                if(fabs(w.impulse[k])>fabs(w.impulse[peak]))peak=k;
                if(k%17==0){double e=fabs(w.impulse[k]-oracle_at(&w,k,window));oracle_error=fmax(oracle_error,e);if(e>.0003){fprintf(stderr,"oracle error %g actual %g expected %g window %u k %u range %u vf %u u %u t %u\n",e,w.impulse[k],oracle_at(&w,k,window),window,k,range,vf_tenth,u,t);abort();}}
            }
            assert((w.impulse[peak]>0)==!shorted);
            double e=fabs(peak*w.plan.spacing_m-length)/w.plan.spacing_m;
            worst=fmax(worst,e);assert(e<.56);
            ++cases;
        }
    }
    printf("TDR: %u range/VF/UHF/OPEN/SHORT/window cases, worst peak %.4f bins, DFT max error %.8g, DC max error %.6g: PASS\n",cases,worst,oracle_error,dc_error);
    // Exact-bin unit impulse and two resolved reflections, independently of SD.
    assert(breeze_tdr_plan(&w.plan,20,695,true));w.collected=true;
    for(unsigned variant=0;variant<2;++variant){
        const double a=variant?.6:1.,b=variant?-.3:0.;w.dc=a+b;
        for(unsigned k=1;k<=BR_TDR_BINS;++k){
            double p=-2*3.14159265358979323846*k*40/BR_TDR_FFT;
            double q=-2*3.14159265358979323846*k*100/BR_TDR_FFT;
            w.spectrum[k-1][0]=a*cos(p)+b*cos(q);w.spectrum[k-1][1]=a*sin(p)+b*sin(q);
        }
        for(unsigned window=0;window<3;++window){
            assert(breeze_tdr_transform(&w,spi_buffer,window));
            assert(fabs(w.impulse[40]-a)<(variant?.01:.00001));
            assert(fabs(w.impulse[100]-b)<.01);
        }
    }
    puts("TDR: exact-bin normalization and separated positive/negative reflections: PASS");
    present[2]=true;shorted=false;vf=.695;length=2.1;
    matched=true;assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_USED);
    for(unsigned i=0;i<BR_TDR_SAMPLES;++i)assert(w.impulse[i]==0);
    matched=false;
    assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_USED && w.plan.uhf && !w.plan.reduced);
    files[2]._cal_data[4][300][1]+=1;
    assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_USED && !w.plan.uhf && w.plan.reduced);fixture();
    files[1]._cal_data[4][300][1]+=1;
    assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_ERROR && points==0);fixture();
    present[0]=false;assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_ERROR && points==0);present[0]=true;
    abort_at=20;assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_ABORTED && !w.collected);abort_at=0;
    assert(!breeze_tdr_transform(&w,spi_buffer,BR_TDR_NORMAL));
    short_read=true;assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_ERROR);short_read=false;
    close_error=true;assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_ERROR);close_error=false;
    usb=true;assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_ERROR);usb=false;
    assert(!breeze_tdr_plan(&w.plan,0,695,true));assert(!breeze_tdr_plan(&w.plan,120,10,true));
    assert(!breeze_tdr_plan(&w.plan,121,695,true));assert(!breeze_tdr_plan(&w.plan,5,1001,true));
    // Synthetic generator boundary: exercise every sample in each TDR sweep.
    mode_jump=true;
    const unsigned edges[]={130000000,300000000,588000000};
    for(unsigned i=0;i<3;++i){harmonic_threshold=edges[i];fixture();assert(tdr_run(&w,5,695,BR_TDR_NORMAL)==BR_SD_USED);}
    mode_jump=false;harmonic_threshold=300000000;fixture();
    puts("TDR: matched load, optional UHF, corrupt/missing LOW/HIGH, cancellation, SD faults, generator boundaries: PASS");
}
// 0058d graph UI is exercised by the shared renderer selftest.
static void real_tdr_tests(char **names){
    real_cal=true;
    for(unsigned b=0;b<3;++b){
        FILE *f=fopen(names[b],"rb");assert(f);
        assert(fread(&files[b],1,sizeof files[b],f)==sizeof files[b]);assert(fgetc(f)==EOF);fclose(f);
        assert(files[b].checksum==caldata_checksum_update(0,&files[b],offsetof(properties_t,checksum)));
    }
    current_props._power=files[0]._cal_power;snapshot=current_props;
    breeze_tdr_workspace_t w={0};vf=.695;z0=50;shorted=false;loss=0;
    const unsigned ranges[]={5,10,20,50,100,120};
    for(strategy=1;strategy<=3;++strategy)for(unsigned r=0;r<6;++r){
        length=ranges[r]*.713;
        assert(tdr_run(&w,ranges[r],695,BR_TDR_NORMAL)==BR_SD_USED && points==203);
        assert(!w.plan.reduced);
    }
    strategy=0;
    puts("TDR: optional actual CAL files, checksums + reader/interpolation, 18 sweeps across 3 nominal generator strategies: PASS (RF simulated)");
}
int main(int argc,char **argv){
    memset(&current_props,0xa5,sizeof current_props);current_props._power=2;snapshot=current_props;fixture();
    breeze_cable_result_t r;uint16_t n;unsigned successes=0;
    const double lengths[]={.4,.5,1,2,5,10,20,50,100,120};
    const double vfs[]={.5,.66,.695,.78,.85,.95};
    for(unsigned i=0;i<10;++i)for(unsigned j=0;j<6;++j)for(unsigned z=0;z<3;++z)for(unsigned t=0;t<2;++t){
        length=lengths[i];vf=vfs[j];z0=z==0?50:z==1?75:93;shorted=t;loss=0;
        assert(run(false,vf*100,&r,&n)==BR_SD_USED);if(r.valid!=15){fprintf(stderr,"fail L=%g VF=%g Z=%g short=%d valid=%u status=%u n=%u opens=%u\n",length,vf,z0,shorted,r.valid,r.status,n,opens);abort();}
        assert(r.termination==(shorted?BR_CABLE_TERM_SHORT:BR_CABLE_TERM_OPEN));
        assert(fabs(r.length_m/length-1)<.01);assert(n==points&&n<180);
        assert(opens<=4&&reads<48);++successes;
    }
    printf("Adaptive S11: %u lossless length/VF/Z0/OPEN/SHORT combinations, <1%% error: PASS\n",successes);
    unsigned accepted=0,rejected=0;
    for(unsigned i=0;i<10;++i)for(unsigned j=0;j<6;++j)for(unsigned z=0;z<3;++z)for(unsigned t=0;t<2;++t)for(unsigned a=0;a<2;++a){
        length=lengths[i];vf=vfs[j];z0=z==0?50:z==1?75:93;shorted=t;loss=a?20:5;
        assert(run(false,vf*100,&r,&n)==BR_SD_USED);
        if(r.valid&BR_CABLE_LENGTH){assert(fabs(r.length_m/length-1)<.01);++accepted;}
        else {assert(!r.valid);++rejected;}
    }
    printf("Adaptive lossy model: %u accepted (<1%% error), %u safely rejected\n",accepted,rejected);
    vf=.66;z0=50;shorted=false;loss=0;
    for(unsigned i=0;i<5;++i){double fq=4250000+i*125000;length=299792458.*vf/(4*fq);assert(run(false,66,&r,&n)==BR_SD_USED&&r.valid==15);assert(fabs(r.length_m/length-1)<.01);}
    length=120;assert(run(false,66,&r,&n)==BR_SD_USED&&r.valid==15&&opens==2);printf("120 m: %u RF points, %u file opens, %u bytes read\n",n,opens,bytes);
    length=.4;assert(run(false,66,&r,&n)==BR_SD_USED&&r.valid==15&&opens>=2);printf("0.4 m: %u RF points, %u file opens, %u bytes read\n",n,opens,bytes);
    assert(run(true,.4,&r,&n)==BR_SD_USED&&r.valid==15&&fabs(r.vf_percent-66)<.5);
    matched=true;assert(run(false,66,&r,&n)==BR_SD_USED&&!r.valid);matched=false;
    present[0]=present[1]=false;assert(run(false,66,&r,&n)==BR_SD_ABSENT&&!r.valid);present[0]=true;
    assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);present[1]=true;
    mount_error=true;assert(run(false,66,&r,&n)==BR_SD_ABSENT);mount_error=false;
    files[0]._cal_data[4][300][1]+=1;assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid&&points==0);fixture();
    files[1]._cal_data[4][300][1]+=1;length=120;
    assert(!breeze_sd_cal_check());assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid&&points==0);fixture();
    assert(breeze_sd_cal_check());assert(!memcmp(&current_props,&snapshot,sizeof snapshot));length=.4;
    files[0]._cal_power=1;file_sum(0);assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);fixture();
    files[0]._cal_status&=~CALSTAT_ER;file_sum(0);assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);fixture();
    files[0]._cal_frequency0++;file_sum(0);assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);fixture();
    files[0]._cal_sweep_points=201;file_sum(0);assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);fixture();
    error_read=true;assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);error_read=false;
    short_read=true;assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);short_read=false;
    close_error=true;assert(run(false,66,&r,&n)==BR_SD_ERROR&&!r.valid);close_error=false;
    abort_at=20;assert(run(false,66,&r,&n)==BR_SD_ABORTED&&!r.valid);abort_at=0;
    harmonic_threshold=100000000;assert(run(false,66,&r,&n)==BR_SD_ERROR || r.valid==15);harmonic_threshold=300000000;
    // Check synthetic discontinuities at all relevant H4 generator boundaries,
    // plus 588 MHz used by alternate strategies. Each side must use its own mode.
    mode_jump=true;
    const uint32_t edges[]={100000000,130000000,180000000,300000000,460000000,588000000,600000000};
    for(unsigned e=0;e<sizeof edges/sizeof *edges;++e){
        harmonic_threshold=edges[e];fixture();
        assert(f_mount(fs_volume,"",1)==FR_OK);cable_sd_reader_t reader={.first=true};points=0;
        unsigned b=e<3?1:2;float out[2];
        const int32_t offsets[]={-100000,-1,0,1,100000};
        for(unsigned i=0;i<sizeof offsets/sizeof *offsets;++i)
            assert(cable_sd_sample(&reader,b,(uint32_t)((int32_t)harmonic_threshold+offsets[i]),out));
        assert(cable_sd_sample(&reader,b,cable_cal_stop(b),out));
        assert(cable_sd_close(&reader));f_mount(NULL,"",0);
    }
    mode_jump=false;harmonic_threshold=300000000;fixture();
    puts("SD reader: 7 synthetic generator-mode boundaries, signed same-mode extrapolation, exact endpoint: PASS");
    usb=true;assert(run(false,66,&r,&n)==BR_SD_ERROR);usb=false;
    puts("SD adaptive: original checksum / block interpolation / boundary / missing, corrupt and wrong-power files / cancellation / read-only / unchanged active properties: PASS");
    tdr_tests();
    if(argc==4)real_tdr_tests(argv+1);
}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d); (d/'test.c').write_text(header+test)
    # Use the actual target FFT tables/butterflies and Kaiser code, with only
    # the portable bit reversal branch on the host. No substitute FFT.
    math=(root/'vna_math.c').read_text()
    fft=part(math,'const float sin_table_2048','// Return sin/cos value')
    main=(root/'main.c').read_text()
    kaiser=part(main,'float bessel_I0_ext(', '\nstatic void\ntransform_domain(')
    (d/'native.c').write_text('#include <stdint.h>\n#define FFT_SIZE 512\n#define NANOVNA_F303 1\n#define SWAP(t,a,b) do {t tmp=(a);(a)=(b);(b)=tmp;}while(0)\n#define fft native_fft\n'+fft+kaiser)
    cc=shlex.split(os.environ.get('CC','cc'))
    subprocess.run(cc+['-std=c11','-O2','-Wall','-Wextra','-ffast-math','-fno-strict-aliasing','-I'+str(root),str(d/'test.c'),str(root/'breeze_response.c'),str(root/'breeze_tdr.c'),str(d/'native.c'),'-lm','-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test')]+sys.argv[1:],check=True)
