#define _POSIX_C_SOURCE 200809L
#include "fake-input.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void near(double actual, double expected)
{
    if (fabs(actual - expected) > 0.000001) {
        fprintf(stderr, "expected %.9f, got %.9f\n", expected, actual);
        abort();
    }
}

static void pause_reload(void)
{
    struct timespec delay = {1, 100000000};
    nanosleep(&delay, NULL);
}

static void write_config(const char *path, const char *extra)
{
    FILE *file = fopen(path, "w");
    assert(file);
    fputs("enabled=1\ndevice_name=SYNA2BA6:00 06CB:CFD8 Touchpad\nunits_per_mm=12\nslow_gain=5\nfast_gain=28\nslow_speed=10\nfast_speed=150\n", file);
    fputs(extra, file);
    assert(fclose(file) == 0);
}

static void write_scroll_config(const char *path, const char *extra)
{
    FILE *file = fopen(path, "w");
    assert(file);
    fputs("enabled=1\nslow_multiplier=0.25\nfast_multiplier=0.9\nslow_speed=80\nfast_speed=1600\n", file);
    fputs(extra, file);
    assert(fclose(file) == 0);
}

int main(void)
{
    char path[] = "/tmp/niri-trackpad-curve-test-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    write_config(path, "");
    setenv("NIRI_TRACKPAD_CURVE_CONFIG", path, 1);
    char scroll_path[] = "/tmp/niri-trackpad-scroll-test-XXXXXX";
    fd = mkstemp(scroll_path);
    assert(fd >= 0);
    close(fd);
    write_scroll_config(scroll_path, "enabled=0\n");
    setenv("NIRI_TRACKPAD_SCROLL_CONFIG", scroll_path, 1);
    const char *preload = getenv("LD_PRELOAD");
    assert(preload && strstr(preload, "libfake-input.so"));
    assert(!strstr(preload, "libniri-trackpad-curve.so"));
    struct device pad = {"SYNA2BA6:00 06CB:CFD8 Touchpad"};
    struct device mouse = {"External Mouse"};
    struct event event = {.type=400, .device=&pad, .native_x=777, .native_y=888};

    double slow_distance = 0;
    for (int i = 0; i < 250; i++) {
        event.time = 1000000 + i * 8000;
        event.x = 0.08 * 12; /* 10 mm/s, total physical distance 20 mm. */
        near(libinput_event_pointer_get_dy(&event), 0);
        slow_distance += libinput_event_pointer_get_dx(&event);
        near(libinput_event_pointer_get_dx(&event), 0.4); /* Repeated getter: no reprocessing. */
        libinput_event_destroy(&event); /* Intentionally reuse the exact same address. */
    }
    near(slow_distance, 100);

    double fast_distance = 0;
    for (int i = 0; i < 10; i++) {
        event.time = 5000000 + i * 8000;
        event.x = 2 * 12; /* 250 mm/s, same total physical distance 20 mm. */
        fast_distance += libinput_event_pointer_get_dx(&event);
        near(libinput_event_pointer_get_dy(&event), 0);
        near(libinput_event_pointer_get_dx_unaccelerated(&event), 24);
        libinput_event_destroy(&event);
    }
    near(fast_distance, 560);
    printf("Same 20 mm travel: slow=%.0f px, fast=%.0f px (%.1fx)\n",
           slow_distance, fast_distance, fast_distance / slow_distance);

    /* Reversal must regain precision immediately instead of carrying fast gain. */
    event.time += 8000;
    event.x = -0.08 * 12;
    near(libinput_event_pointer_get_dx(&event), -0.4);
    libinput_event_destroy(&event);

    /* Both axes receive the same gain, even when dy is requested first. */
    event.time += 200000;
    event.x = 0.6 * 12;
    event.y = -0.8 * 12;
    double y = libinput_event_pointer_get_dy(&event);
    double x = libinput_event_pointer_get_dx(&event);
    near(y / x, -4.0 / 3.0);
    libinput_event_destroy(&event);

    event.device = &mouse;
    near(libinput_event_pointer_get_dx(&event), 777);
    near(libinput_event_pointer_get_dy(&event), 888);
    libinput_event_destroy(&event);

    event.device = &pad;
    write_config(path, "slow_gain=not-a-number\n");
    pause_reload();
    near(libinput_event_pointer_get_dx(&event), 777);
    libinput_event_destroy(&event);

    event.device = &pad;
    event.type = 405; /* Public libinput ABI: finger scrolling follows wheel (404). */
    event.scroll = 3.125;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 3.125);
    libinput_event_destroy(&event);

    event.type = 400;
    write_config(path, "enabled=0\n");
    pause_reload();
    near(libinput_event_pointer_get_dx(&event), 777);
    libinput_event_destroy(&event);

    write_config(path, "fast_gain=99999\n");
    pause_reload();
    near(libinput_event_pointer_get_dy(&event), 888);
    libinput_event_destroy(&event);

    write_config(path, "");
    pause_reload();
    event.time += 200000;
    event.x = 0.08 * 12;
    event.y = 0;
    near(libinput_event_pointer_get_dx(&event), 0.4);
    libinput_event_destroy(&event);

    unlink(path);
    pause_reload();
    near(libinput_event_pointer_get_dx(&event), 777);
    libinput_event_destroy(&event);
    puts("PASS: direction, event reuse, mouse/scroll isolation, live disable/re-enable, invalid/missing config");

    write_config(path, "fast_gain=28\n"); /* Preserve the user's accepted cursor tuning. */
    write_scroll_config(scroll_path, "");
    pause_reload();
    event.type = 405;
    event.vertical_axis = 1;
    event.horizontal_scroll = 7.125;
    double slow_scroll = 0;
    for (int i = 0; i < 400; i++) {
        event.time = 20000000 + i * 8000;
        event.scroll = 0.4; /* 50 native units/s; total input distance 160. */
        near(libinput_event_pointer_get_scroll_value(&event, 1), 7.125);
        double value = libinput_event_pointer_get_scroll_value(&event, 0);
        near(value, 0.1);
        near(libinput_event_pointer_get_scroll_value(&event, 0), value);
        slow_scroll += value;
        libinput_event_destroy(&event);
    }
    near(slow_scroll, 40);
    double fast_scroll = 0;
    for (int i = 0; i < 10; i++) {
        event.time = 30000000 + i * 8000;
        event.scroll = 16; /* 2000 native units/s; same total input distance 160. */
        fast_scroll += libinput_event_pointer_get_scroll_value(&event, 0);
        libinput_event_destroy(&event);
    }
    near(fast_scroll, 144);
    printf("Same scroll distance: slow=%.0f, fast=%.0f (%.2fx)\n",
           slow_scroll, fast_scroll, fast_scroll / slow_scroll);

    event.time += 8000;
    event.scroll = -0.4;
    near(libinput_event_pointer_get_scroll_value(&event, 0), -0.1);
    libinput_event_destroy(&event);
    event.time += 8000;
    event.scroll = 0;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0);
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0);
    libinput_event_destroy(&event);
    event.time += 8000;
    event.scroll = 0.4;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.1);
    libinput_event_destroy(&event);

    /* Horizontal-only events, wheels, and other devices must remain native. */
    event.vertical_axis = 0;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.4);
    libinput_event_destroy(&event);
    event.vertical_axis = 1;
    event.type = 404; /* Actual modern wheel-scroll event; must not be accelerated. */
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.4);
    libinput_event_destroy(&event);
    event.type = 405;
    event.device = &mouse;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.4);
    libinput_event_destroy(&event);
    event.device = &pad;

    write_scroll_config(scroll_path, "enabled=0\n");
    pause_reload();
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.4);
    libinput_event_destroy(&event);
    event.type = 400;
    event.time += 200000;
    event.x = 24;
    event.y = 0;
    near(libinput_event_pointer_get_dx(&event), 56); /* Fast cursor gain is still 28. */
    libinput_event_destroy(&event);

    write_scroll_config(scroll_path, "fast_multiplier=nan\n");
    pause_reload();
    event.type = 405;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.4);
    libinput_event_destroy(&event);

    /* Cursor rollback does not disable the independent scroll curve. */
    write_scroll_config(scroll_path, "");
    write_config(path, "enabled=0\n");
    pause_reload();
    event.time += 200000;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.1);
    libinput_event_destroy(&event);
    unlink(scroll_path);
    pause_reload();
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.4);
    libinput_event_destroy(&event);
    /* A second touchpad can be selected without rebuilding the adapter. */
    struct device other_pad = {"Example Touchpad"};
    write_config(path, "device_name=Example Touchpad\n");
    write_scroll_config(scroll_path, "");
    pause_reload();
    event.type = 400;
    event.device = &pad;
    near(libinput_event_pointer_get_dx(&event), 777);
    libinput_event_destroy(&event);
    event.device = &other_pad;
    event.time += 200000;
    event.x = 0.08 * 12;
    near(libinput_event_pointer_get_dx(&event), 0.4);
    libinput_event_destroy(&event);
    event.type = 405;
    event.time += 200000;
    event.scroll = 0.4;
    near(libinput_event_pointer_get_scroll_value(&event, 0), 0.1);
    libinput_event_destroy(&event);
    unlink(scroll_path);
    unlink(path); /* Remove only the two temporary fixtures created above. */
    puts("PASS: vertical scroll acceleration, horizontal/wheel isolation, zero end markers, reversal, independent rollback");
    return 0;
}
