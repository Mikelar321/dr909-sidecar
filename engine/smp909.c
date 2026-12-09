#include "smp909.h"
#include <math.h>
#include "dr_math.h"
#include <string.h>
#include "smp_data.h"
#define FADE_N 48
static void pos17(float x,int*j,float*w){int k=0;while(k<15&&x>SMP_V17[k+1])k++;float ww=(x-SMP_V17[k])/(SMP_V17[k+1]-SMP_V17[k]);*j=k;*w=ww<0?0:(ww>1?1:ww);}
static void pos9(float x,int*j,float*w){int k=0;while(k<7&&x>SMP_V9[k+1])k++;float ww=(x-SMP_V9[k])/(SMP_V9[k+1]-SMP_V9[k]);*j=k;*w=ww<0?0:(ww>1?1:ww);}
static float vg17(const float*t,float v){int j;float w;pos17(v,&j,&w);return t[j]*(1-w)+t[j+1]*w;}
/* Lanczos-4 interpolation (8 points) over an int16 sample */
#include "dr_interp.h"
static float lz(const short*s,int L,float sc,double p){ return lz_tab(s,L,sc,p); }
void smp909__lzinit(void){ lz_init(); }
void smp909_init(smp909*v,int kind,uint32_t seed){lz_init();memset(v,0,sizeof(*v));v->kind=kind;v->tune=v->decay=64;v->rng=seed?seed:1;}
void smp909_set(smp909*v,float t,float d){v->tune=t;v->decay=d;}
/* measured on the TR-1000 (OH cut by CH, 30-300 ms apart): exponential fall ~17 dB/ms (tau 0.5 ms) */
#define XF_K 0.959189f
void smp909_choke(smp909*v){ for(int l=0;l<4;l++) if(v->L[l].active&&v->L[l].xf>=1) v->L[l].xf=XF_K; }
void smp909_note_on(smp909*v,float vel){
    int hat=(v->kind==SMP_CH||v->kind==SMP_OH), cym=(v->kind==SMP_CC||v->kind==SMP_RC);
    if(hat) smp909_choke(v);
    if(cym) for(int l=0;l<4;l++) if(v->L[l].active&&v->L[l].fade>=1) v->L[l].fade=0.999f;   /* single channel: cuts in 1 ms */
    v->cur=(v->cur+1)&3; smp_layer*L=&v->L[v->cur]; memset(L,0,sizeof(*L));
    L->kind=v->kind; L->active=1; L->fade=1; L->xf=1; L->pos=0; L->rate=1;
    switch(v->kind){
    case SMP_RS: pos9(vel,&L->vel_j,&L->vel_w); L->gain=1; break;
    case SMP_HC: { uint32_t x=v->rng; x^=x<<13;x^=x>>17;x^=x<<5; v->rng=x; L->node=x%HC_NP; L->gain=vg17(HC_K,vel); L->vel_w=vg17(HC_P,vel)-1.0f; } break;
    case SMP_CH: pos17(v->decay,&L->env_j,&L->env_w); L->gain=vg17(CH_VG,vel); break;
    case SMP_OH: pos17(v->decay,&L->env_j,&L->env_w); L->gain=vg17(OH_VG,vel); break;
    case SMP_CC: case SMP_RC: { int j; float w; pos9(v->tune,&j,&w); const float*R=v->kind==SMP_CC?CC_R:RC_R;
        if(w<0.5f){ L->node=j; L->rate=powf(R[j],w);} else { L->node=j+1; L->rate=powf(R[j],w-1.0f);}
        L->gain=vg17(v->kind==SMP_CC?CC_VG:RC_VG,vel); } break;
    }
}
static float layer(smp_layer*L){
    float y=0; float p=L->pos; int i=(int)p;
    switch(L->kind){
    case SMP_RS: if(i>=RS_L){L->active=0;return 0;}
        y=(RS_VN[L->vel_j*RS_L+i]*(1-L->vel_w)+RS_VN[(L->vel_j+1)*RS_L+i]*L->vel_w)*RS_VN_SC; break;
    case SMP_HC: { if(i>=HC_L){L->active=0;return 0;} y=HC_POOL[L->node*HC_L+i]*HC_POOL_SC;
        float m=i/48.0f; int k=(int)m; float fr=m-k; if(k>=HC_NN0-1){k=HC_NN0-2;fr=1;}
        float n0=HC_N0[k]*(1-fr)+HC_N0[k+1]*fr; if(n0<1e-3f) n0=1e-3f; y*=powf(n0,L->vel_w); } break;
    case SMP_CH: case SMP_OH: { int oh=L->kind==SMP_OH; int Lb=oh?OH_L:CH_L, nms=oh?OH_NMS:CH_NMS, nlf=oh?OH_NLF:CH_NLF;
        if(i>=Lb){L->active=0;return 0;}
        const float*E=oh?OH_ENV:CH_ENV; float m=i/48.0f; int k=(int)m; float fr=m-k; if(k>=nms-1){k=nms-2;fr=1;}
        float e0=E[L->env_j*nms+k]*(1-fr)+E[L->env_j*nms+k+1]*fr, e1=E[(L->env_j+1)*nms+k]*(1-fr)+E[(L->env_j+1)*nms+k+1]*fr;
        float g=expf((1-L->env_w)*logf(e0+1e-9f)+L->env_w*logf(e1+1e-9f));
        y=(oh?OH_BASE[i]*OH_BASE_SC:CH_BASE[i]*CH_BASE_SC)*g;
        float q=i/4.0f; int kq=(int)q; if(kq<nlf-1){ float fq=q-kq; const short*LF=oh?OH_LF:CH_LF; float sc=oh?OH_LF_SC:CH_LF_SC;
            float a=(LF[L->env_j*nlf+kq]*(1-fq)+LF[L->env_j*nlf+kq+1]*fq)*(1-L->env_w)+(LF[(L->env_j+1)*nlf+kq]*(1-fq)+LF[(L->env_j+1)*nlf+kq+1]*fq)*L->env_w;
            y+=a*sc; } } break;
    case SMP_CC: case SMP_RC: { int cc=L->kind==SMP_CC; int Ln=cc?CC_L:RC_L; double src=48+(p-48)*L->rate; if(p<48) src=p;
        if(src>=Ln-4){L->active=0;return 0;}
        y=lz((cc?CC_N:RC_N)+L->node*Ln,Ln,cc?CC_N_SC:RC_N_SC,src); } break;
    }
    L->pos+=1;
    y*=L->gain;
    if(L->xf<1){ y*=L->xf; L->xf*=XF_K; if(L->xf<1e-5f) L->active=0; }
    if(L->fade<1){ float c=0.5f*(1+cosf((1-L->fade)*3.14159265f)); y*=c; L->fade-=1.0f/FADE_N; if(L->fade<=0) L->active=0; }
    return y;
}
void smp909_render(smp909*v,float*out,int n){
    for(int i=0;i<n;i++){ float s=0; for(int l=0;l<4;l++) if(v->L[l].active) s+=layer(&v->L[l]); out[i]+=s; }
}
