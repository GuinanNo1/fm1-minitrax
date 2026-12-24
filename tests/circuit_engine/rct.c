/* SPDX-License-Identifier: MPL-2.0 */
/* renders notes on a patch: lines o FILE, b BPM, x PATCH (680 hex digits), n NOTE ON OFF VEL (seconds), g SECONDS;
 * FILE is raw 32-bit float stereo at 44.1 kHz */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "circuit.h"
#define NV 6
typedef struct{int note,vel;double on,off;int st;}nt;
static ct_patch_t P;static ct_fx_t F;static ct_voice_t V[NV];static int vn[NV];static uint32_t va[NV];
int main(void){static char ln[4096],out[400];nt q[600];int nq=0,last=-1;double bpm=120;uint8_t b[340];uint32_t age=1;
 while(fgets(ln,4096,stdin)){ if(ln[0]=='o'){ln[strcspn(ln,"\n")]=0;strcpy(out,ln+2);nq=0;}
  else if(ln[0]=='b')bpm=atof(ln+2); else if(ln[0]=='x'){for(int i=0;i<340;i++){unsigned u;sscanf(ln+2+2*i,"%2x",&u);b[i]=u;}}
  else if(ln[0]=='n'){sscanf(ln+2,"%d %lf %lf %d",&q[nq].note,&q[nq].on,&q[nq].off,&q[nq].vel);q[nq++].st=0;}
  else if(ln[0]=='g'){long n=(long)(atof(ln+2)*44100),i;int j,k;FILE*f=fopen(out,"wb");ct_patch_set(&P,b,(float)bpm);memset(&F,0,sizeof F);memset(V,0,sizeof V);last=-1;
   for(i=0;i<n;i+=CT_BLK){double t=i/44100.;float m[CT_BLK]={0},L[CT_BLK],R[CT_BLK],o[2*CT_BLK];
    for(j=0;j<nq;j++)if(q[j].st==1&&t>=q[j].off){for(k=0;k<NV;k++)if(V[k].on&&vn[k]==j&&!V[k].rel)ct_off(&V[k]);q[j].st=2;}
    for(j=0;j<nq;j++)if(!q[j].st&&t>=q[j].on){int bst=0,held=0;for(k=0;k<NV;k++)held|=V[k].on&&!V[k].rel;
      if(P.poly<2)for(k=0;k<NV;k++)if(V[k].on){V[k].rel=1;V[k].reltau=.006f;}
      for(k=0;k<NV;k++){if(!V[k].on){bst=k;break;}if(va[k]<va[bst])bst=k;}
      ct_on(&P,&F,&V[bst],q[j].note,q[j].vel,P.poly<2&&last>=0&&(P.poly==0||held)?last:-1);last=q[j].note;vn[bst]=j;va[bst]=age++;q[j].st=1;}
    for(k=0;k<NV;k++)if(V[k].on)ct_render(&P,&F,&V[k],m,CT_BLK);
    ct_fx(&P,&F,m,L,R,CT_BLK);for(j=0;j<CT_BLK;j++){o[2*j]=L[j];o[2*j+1]=R[j];}fwrite(o,4,2*CT_BLK,f);}
   fclose(f);}}return 0;}
