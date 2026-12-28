#include "../runtime/nvn/vulkan/world_air.h"
#include <assert.h>
#include <stdio.h>

static double flux(WorldSky sky, int c) {
    double sum=0;
    for (int i=1;i<AIR_WIDTH;i++)
        sum+=(i==AIR_WIDTH-1 ? .5 : 1.)*i*sky[0][i][c];
    return 2.*3.141592653589793*sum/((AIR_WIDTH-1)*(AIR_WIDTH-1));
}

int main(void) {
    float last=0;
    for (int i=0;i<=720;i++) {
        float a=i*.00872664626f;
        float beam[3]={.8f*sinf(a),.6f,.8f*cosf(a)};
        float dir[3];
        memcpy(dir,beam,sizeof dir);
        world_light_arc(dir,0);
        assert(!memcmp(dir,beam,sizeof dir));
        world_light_arc(dir,1);
        assert(fabsf(dir[0]*beam[2]-dir[2]*beam[0])<1e-6f);
        assert(dir[0]*beam[0]+dir[2]*beam[2]>0.f);
        assert(fabsf(dir[0]*dir[0]+dir[1]*dir[1]+dir[2]*dir[2]-1.f)<1e-6f);
        assert(dir[1]>=.0849f && dir[1]<=.8401f);
        if (i) assert(fabsf(dir[1]-last)<.008f);
        last=dir[1];
        float rgb[3]={1.f,1.f,1.f};
        world_twilight(rgb,dir[1],1.f);
        assert(fabsf(.2126f*rgb[0]+.7152f*rgb[1]+.0722f*rgb[2]-1.f)<1e-6f);
        if (dir[1]>=.39f) assert(rgb[0]==1.f && rgb[1]==1.f && rgb[2]==1.f);
        if (dir[1]<.12f) assert(rgb[0]>1.f && rgb[1]<1.f && rgb[2]>1.f);
        if (i%720==0) assert(fabsf(dir[1]-.84f)<1e-5f);
        if (i%720==360) assert(fabsf(dir[1]-.64f)<1e-5f);
        if (i%360==180) assert(fabsf(dir[1]-.085f)<1e-5f);
    }
    WorldSky first, multi, reference;
    float air[7]={1,1,1,0,.043f,.1f,.244f};
    world_sky(multi,air,5);
    for (int c=0;c<3;c++) assert(!flux(multi,c));
    for (int sample=1;sample<=20;sample++) {
        air[3]=sample*.05f;
        world_sky(first,air,1);
        world_sky(multi,air,5);
        world_sky(reference,air,12);
        for (int c=0;c<3;c++) {
            double sun=air[3], b=air[4+c]/sun;
            double f=flux(first,c), g=flux(multi,c), r=flux(reference,c);
            assert(f<g && g<=r+1e-7 && r+sun*exp(-b)<=sun);
            assert(r-g<.003*r);
            if (sample==10) printf("sky channel %d: single %.6f multi %.6f reference %.6f\n",c,f,g,r);
            for (int i=0;i<AIR_WIDTH;i++) {
                double mu=i/(double)(AIR_WIDTH-1), a=air[4+c]/fmax(mu,1.e-5);
                double d=fabs(a-b), scale=a*exp(-fmin(a,b))*(d>0 ? -expm1(-d)/d : 1);
                for (int k=-8;k<=8;k++) {
                    double x=k/8., y=2*x*x-1;
                    double dot=mu*sun+sqrt((1-mu*mu)*(1-sun*sun))*x;
                    double expected=scale*3./(16.*3.141592653589793)*(1+dot*dot);
                    double one=first[0][i][c]+x*first[1][i][c]+y*first[2][i][c];
                    double all=multi[0][i][c]+x*multi[1][i][c]+y*multi[2][i][c];
                    assert(fabs(one-expected)<1e-6 && all>=one && one>=0);
                }
            }
        }
    }
    memcpy(reference,multi,sizeof multi);
    world_sky_palette(reference,0);
    assert(!memcmp(reference,multi,sizeof multi));
    world_sky_palette(reference,1);
    assert(reference[0][AIR_WIDTH-1][0]<multi[0][AIR_WIDTH-1][0]);
    for (int m=0;m<3;m++) {
        assert(!memcmp(reference[m][0],multi[m][0],sizeof multi[m][0]));
        for (int i=0;i<AIR_WIDTH;i++) {
            const float *a=multi[m][i], *b=reference[m][i];
            assert(fabs(.2126*(a[0]-b[0])+.7152*(a[1]-b[1])+.0722*(a[2]-b[2]))<1e-7);
        }
    }
    air[0]=air[1]=air[2]=0;
    world_sky(multi,air,5);
    world_sky_palette(multi,1);
    for (int c=0;c<3;c++) assert(!flux(multi,c));
    return 0;
}
