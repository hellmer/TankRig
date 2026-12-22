/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/*   cc -O2 -Iexamples/tankg_fx tests/view_test.c examples/tankg_fx/fx_view.c -lm -o view_test && ./view_test */
/* the view's numbers on a computer: a -6 dBFS sine at 1 kHz */
#include <math.h>
#include <stdio.h>
#include "fx_view.h"
#include "fx_chain.h"
int main(void){ unsigned i; const uint8_t *f; view_watch(FX_EQ, 0);
 for(i=0;i<VIEW_N;i++){ view_pre[i]=(int16_t)(0.5*32767*sin(2*M_PI*1000*i/44118.0)); view_post[i]=view_pre[i]/2; }
 view_full=1; view_poll(100); unsigned n=view_frame(&f); int best=0; for(i=0;i<VIEW_BANDS;i++) if(f[i]>f[best]) best=i;
 double hz=30*pow(16000/30.0,(best+0.5)/VIEW_BANDS), db=f[best]*0.75-96, db2=f[VIEW_BANDS+best]*0.75-96;
 printf("len %u; peak band %d (~%.0f Hz) %.1f dB, after %.1f; peak in %.1f out %.1f rms in %.1f; band 0 %.1f\n", n, best, hz, db, db2,
  f[96]*0.75-96, f[97]*0.75-96, f[98]*0.75-96, f[0]*0.75-96);
 return !(n==99 && fabs(db+6)<1.5 && fabs(db2+12)<1.5 && fabs(f[96]*0.75-96+6)<1 && fabs(f[98]*0.75-96+6)<1.5); }
