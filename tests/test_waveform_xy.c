#include "waveform_xy.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)
#define CLOSE(x,y,tol) CHECK(fabs((x)-(y)) <= (tol))
#define TWO_PI 6.2831853071795864769

static waveform_xy_model_t model;
static waveform_display_t display;
static waveform_data_t data;

static void initialize(void)
{
    model = (waveform_xy_model_t){0};
    waveform_display_init(&display);
    waveform_data_init(&data);
    display.channels[1].visible = true;
    data.channels[0].valid = true;
    data.channels[1].valid = true;
    data.sample_count = 4096;
    data.sample_interval_s = 1e-6;
    for (uint32_t i = 0; i < data.sample_count; ++i) {
        const double phase = TWO_PI*i/data.sample_count;
        data.channels[0].samples[i] = (float)sin(phase);
        data.channels[1].samples[i] = (float)cos(phase);
    }
}

static void test_circle(void)
{
    initialize();
    CHECK(waveform_xy_update(&model,&data,&display,1,0,1,true));
    CHECK(model.status == WAVEFORM_XY_READY && model.sample_count == 4096);
    CLOSE(model.volts_per_div_x,.5,1e-12);
    CLOSE(model.volts_per_div_y,.5,1e-12);
    CLOSE(model.x[0],0,1e-12);
    CLOSE(model.y[0],1,1e-12);
    for (unsigned i=0; i<4096; ++i)
        CLOSE(hypot(model.x[i],model.y[i]),1,1e-7);
    CHECK(!waveform_xy_update(&model,&data,&display,1,0,1,true));
    puts("PASS: quadrature sine circle and cache");
}

static void test_probes_and_scale(void)
{
    initialize();
    display.channels[0].probe_factor = 10;
    display.channels[1].probe_factor = 100;
    display.channels[0].volts_per_div = .2;
    display.channels[1].volts_per_div = .05;
    display.channels[0].zero_position_div = 3;
    display.channels[1].zero_position_div = -3;
    CHECK(waveform_xy_update(&model,&data,&display,1,0,1,false));
    CLOSE(model.volts_per_div_x,2,1e-12);
    CLOSE(model.volts_per_div_y,5,1e-12);
    CLOSE(model.x[1024],10,1e-12);
    CLOSE(model.y[0],100,1e-12);
    CHECK(waveform_xy_update(&model,&data,&display,1,0,1,true));
    CLOSE(model.volts_per_div_x,5,1e-12);
    CLOSE(model.volts_per_div_y,50,1e-12);
    CHECK(waveform_xy_update(&model,&data,&display,1,1,0,true));
    CLOSE(model.x[0],100,1e-12);
    CLOSE(model.y[1024],10,1e-12);
    CHECK(waveform_xy_update(&model,&data,&display,1,0,0,true));
    for (unsigned i=0; i<4096; ++i)
        CLOSE(model.x[i],model.y[i],0);
    puts("PASS: probes, manual/auto scales, swapped and identical axes");
}

static void test_errors(void)
{
    initialize();
    data.sample_count=0;
    CHECK(waveform_xy_update(&model,&data,&display,0,0,1,true));
    CHECK(model.status==WAVEFORM_XY_WAITING && model.sample_count==0);
    data.sample_count=4096;
    display.channels[1].visible=false;
    CHECK(waveform_xy_update(&model,&data,&display,1,0,1,true));
    CHECK(model.status==WAVEFORM_XY_SOURCE_DISABLED && model.sample_count==0);
    display.channels[1].visible=true;
    data.channels[1].valid=false;
    CHECK(waveform_xy_update(&model,&data,&display,2,0,1,true));
    CHECK(model.status==WAVEFORM_XY_NO_DATA);
    data.channels[1].valid=true;
    data.channels[0].samples[0]=NAN;
    CHECK(waveform_xy_update(&model,&data,&display,3,0,1,true));
    CHECK(model.status==WAVEFORM_XY_INVALID_INPUT && model.sample_count==0);
    data.channels[0].samples[0]=0;
    CHECK(waveform_xy_update(&model,&data,&display,4,0,4,true));
    CHECK(model.status==WAVEFORM_XY_INVALID_INPUT);
    CHECK(waveform_xy_update(&model,&data,&display,4,0,1,true));
    CHECK(model.status==WAVEFORM_XY_READY);
    data.sample_count=4097;
    CHECK(waveform_xy_update(&model,&data,&display,5,0,1,true));
    CHECK(model.status==WAVEFORM_XY_INVALID_INPUT && model.sample_count==0);
    data.sample_count=4096;
    CHECK(waveform_xy_update(&model,&data,&display,6,0,1,true));
    CHECK(model.status==WAVEFORM_XY_READY);
    puts("PASS: unavailable channels, invalid frames and recovery");
}

static void test_dc_and_cache(void)
{
    initialize();
    for(unsigned i=0;i<4096;++i) {
        data.channels[0].samples[i]=0;
        data.channels[1].samples[i]=.25;
    }
    CHECK(waveform_xy_update(&model,&data,&display,1,0,1,true));
    CHECK(model.volts_per_div_x>0);
    CLOSE(model.volts_per_div_y,.1,1e-12);
    for(unsigned i=0;i<4096;++i) {
        CLOSE(model.x[i],0,0);
        CLOSE(model.y[i],.25,0);
    }
    data.channels[0].samples[0]=1;
    CHECK(!waveform_xy_update(&model,&data,&display,1,0,1,true));
    CLOSE(model.x[0],0,0);
    CHECK(waveform_xy_update(&model,&data,&display,2,0,1,true));
    CLOSE(model.x[0],1,0);
    puts("PASS: DC point, zero axis and new sequence");
}

int main(void)
{
    test_circle();
    test_probes_and_scale();
    test_errors();
    test_dc_and_cache();
    puts("All waveform XY tests passed.");
    return 0;
}
