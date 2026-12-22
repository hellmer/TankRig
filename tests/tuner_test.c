/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* The tuner on synthetic notes, 31 Hz to 1.3 kHz, with five sets of harmonics and some noise:
 *   gcc -O2 -Iexamples/tankg_fx tests/tuner_test.c -lm -o /tmp/tuner_test && /tmp/tuner_test
 * A set may miss the 4 notes at most that the full-rate search missed too. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "fx_tuner.c"
int main(void){ int bad=0; static float x[128]; int kind; double f; 
 for(kind=0;kind<5;kind++){ int n=0,miss=0,oct=0; double worst=0;
  for(f=31;f<1300;f*=1.0137){ double sr=44118; tuner_chz=0; long k=0; uint32_t now=0; srand(1);
   int ok=0,tot=0;double e=0;
   for(int b=0;b<350;b++){ for(int i=0;i<128;i++,k++){ double t=k/sr,v=0; int h;
     static const double am[5][8]={{1},{1,.5,.33,.25,.2,.16,.14,.12},{.2,1,.8,.5,.4,.3,.2,.1},{.05,.6,1,.7,.3,.5,.2,.3},{1,.1,.9,.1,.8,.1,.7}};
     for(h=0;h<8;h++) if((h+1)*f<9000) v+=am[kind][h]*sin(2*M_PI*(h+1)*f*(1+.0003*h*h*(kind==1))*t+h*1.3);
     x[i]=.1*v+.002*(rand()/(double)RAND_MAX-.5);} tuner_feed(x,128); now+=3; tuner_detect(now);
     if(b>200&&b%14==0){tot++; double c=tuner_chz?1200*log2(tuner_chz/100./f):9999; if(fabs(c)<50){ok++; if(fabs(c)>e)e=fabs(c);} else if(tuner_chz) oct++;}}
   n++; if(ok<tot) miss++; if(f<700&&e>worst)worst=e; }
  printf("kind %d: %d notes, %d with misses (%d wrong readings), worst %.2f cents\n",kind,n,miss,oct,worst); bad|=miss>4; } return bad; }
