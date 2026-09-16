#define _GNU_SOURCE
#include <ctype.h>
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "event-ids.h"

/* Only opaque pointers cross this adapter: these are libinput's public ABI.
 * https://wayland.freedesktop.org/libinput/doc/latest/api/group__event__pointer.html
 * Unaccelerated touchpad deltas use the touchpad's X resolution, NOT 1000 dpi.
 */
static const char default_target[] = "SYNA2BA6:00 06CB:CFD8 Touchpad";
static double (*native_dx)(void *), (*native_dy)(void *);
static double (*raw_dx)(void *), (*raw_dy)(void *);
static double (*native_scroll)(void *, int);
static int (*has_axis)(void *, int);
static uint64_t (*event_time)(void *);
static void *(*base_event)(void *), *(*event_device)(void *);
static const char *(*device_name)(void *);
static int (*event_type)(void *);
static void (*native_destroy)(void *);
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int available;

struct settings {
    int enabled;
    double units_per_mm, slow_gain, fast_gain, slow_speed, fast_speed;
    char device_name[128];
};
static struct settings config = {1, 12.0, 5.0, 28.0, 10.0, 150.0,
                                 "SYNA2BA6:00 06CB:CFD8 Touchpad"};
static char config_path[4096];
static char scroll_config_path[4096];
static _Thread_local uint64_t checked_at;
static _Thread_local struct settings local_config;
static _Thread_local int loaded_config;
static _Thread_local struct {
    void *base, *device;
    uint64_t last_time;
    double dx, dy, filtered_speed, previous_x, previous_y;
    int valid;
} motion;

struct scroll_settings {
    int enabled;
    double slow_multiplier, fast_multiplier, slow_speed, fast_speed;
};
static _Thread_local struct {
    void *base, *device;
    uint64_t last_time;
    double value, filtered_speed, previous_value;
    int valid;
} scrolling;
static _Thread_local struct scroll_settings scroll_config;
static _Thread_local uint64_t scroll_checked_at;
static _Thread_local int scroll_loaded_config;
static _Thread_local int scroll_seen;

static void initialize(void)
{
#define LOAD(name, symbol) *(void **)(&name) = dlsym(RTLD_NEXT, symbol)
    LOAD(native_dx, "libinput_event_pointer_get_dx");
    LOAD(native_dy, "libinput_event_pointer_get_dy");
    LOAD(raw_dx, "libinput_event_pointer_get_dx_unaccelerated");
    LOAD(raw_dy, "libinput_event_pointer_get_dy_unaccelerated");
    LOAD(native_scroll, "libinput_event_pointer_get_scroll_value");
    LOAD(has_axis, "libinput_event_pointer_has_axis");
    LOAD(event_time, "libinput_event_pointer_get_time_usec");
    LOAD(base_event, "libinput_event_pointer_get_base_event");
    LOAD(event_device, "libinput_event_get_device");
    LOAD(device_name, "libinput_device_get_name");
    LOAD(event_type, "libinput_event_get_type");
    LOAD(native_destroy, "libinput_event_destroy");
#undef LOAD
    available = native_dx && native_dy && raw_dx && raw_dy && event_time &&
                base_event && event_device && device_name && event_type && native_destroy;
    const char *path = getenv("NIRI_TRACKPAD_CURVE_CONFIG");
    if (path) snprintf(config_path, sizeof(config_path), "%s", path);
    path = getenv("NIRI_TRACKPAD_SCROLL_CONFIG");
    if (path) snprintf(scroll_config_path, sizeof(scroll_config_path), "%s", path);
    fprintf(stderr, "trackpad-curve: %s; default-target=%s; config=%s\n",
            available ? "ready" : "unavailable (native motion retained)", default_target, config_path);
    fprintf(stderr, "trackpad-curve: vertical-scroll=%s; config=%s\n",
            available && native_scroll && has_axis ? "ready" : "unavailable (native scrolling retained)",
            scroll_config_path);
}

static struct scroll_settings read_scroll_settings(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    uint64_t tick = (uint64_t)now.tv_sec;
    if (scroll_loaded_config && tick == scroll_checked_at) return scroll_config;
    scroll_checked_at = tick;
    scroll_loaded_config = 1;
    struct scroll_settings next = {0, 0.25, 0.9, 80.0, 1600.0};
    FILE *file = scroll_config_path[0] ? fopen(scroll_config_path, "r") : NULL;
    if (file) {
        char line[256], key[64];
        double value;
        int invalid = 0;
        while (fgets(line, sizeof(line), file)) {
            char *start = line;
            while (isspace((unsigned char)*start)) start++;
            if (!*start || *start == '#') continue;
            if (sscanf(line, " %63[^= ] = %lf", key, &value) != 2 || !isfinite(value)) {
                invalid = 1;
                continue;
            }
            if (!strcmp(key, "enabled")) next.enabled = value == 1.0;
            else if (!strcmp(key, "slow_multiplier")) next.slow_multiplier = value;
            else if (!strcmp(key, "fast_multiplier")) next.fast_multiplier = value;
            else if (!strcmp(key, "slow_speed")) next.slow_speed = value;
            else if (!strcmp(key, "fast_speed")) next.fast_speed = value;
            else invalid = 1;
        }
        fclose(file);
        if (invalid || next.slow_multiplier < 0.05 || next.fast_multiplier < next.slow_multiplier ||
            next.fast_multiplier > 10 || next.slow_speed < 0 ||
            next.fast_speed <= next.slow_speed || next.fast_speed > 100000)
            next.enabled = 0;
    }
    scroll_config = next;
    return next;
}

/* Do not pass the preload adapter to applications launched by the compositor. */
__attribute__((constructor)) static void startup(void)
{
    const char *preload = getenv("LD_PRELOAD");
    if (!preload || !strstr(preload, "libniri-trackpad-curve.so")) return;
    char *copy = strdup(preload);
    char *remaining = malloc(strlen(preload) + 1);
    if (!copy || !remaining) {
        free(copy);
        free(remaining);
        return;
    }
    remaining[0] = '\0';
    char *save = NULL;
    for (char *entry = strtok_r(copy, " \t\n:", &save); entry;
         entry = strtok_r(NULL, " \t\n:", &save)) {
        if (strstr(entry, "libniri-trackpad-curve.so")) continue;
        if (*remaining) strcat(remaining, ":");
        strcat(remaining, entry);
    }
    if (*remaining) setenv("LD_PRELOAD", remaining, 1);
    else unsetenv("LD_PRELOAD");
    free(remaining);
    free(copy);
}

static struct settings read_settings(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    uint64_t tick = (uint64_t)now.tv_sec;
    if (loaded_config && tick == checked_at) return local_config;
    checked_at = tick;
    loaded_config = 1;
    struct settings next = config;
    FILE *file = config_path[0] ? fopen(config_path, "r") : NULL;
    if (!file) {
        next.enabled = 0; /* Missing config is a safe rollback to native movement. */
    } else {
        char line[256], key[64];
        double value;
        int invalid = 0;
        while (fgets(line, sizeof(line), file)) {
            char *start = line;
            while (isspace((unsigned char)*start)) start++;
            if (!*start || *start == '#') continue;
            if (!strncmp(start, "device_name=", 12)) {
                char *name = start + 12;
                name[strcspn(name, "\r\n")] = '\0';
                size_t length = strlen(name);
                if (!length || length >= sizeof(next.device_name)) invalid = 1;
                else memcpy(next.device_name, name, length + 1);
                continue;
            }
            if (sscanf(line, " %63[^= ] = %lf", key, &value) != 2 || !isfinite(value)) {
                invalid = 1;
                continue;
            }
            if (!strcmp(key, "enabled")) next.enabled = value == 1.0;
            else if (!strcmp(key, "units_per_mm")) next.units_per_mm = value;
            else if (!strcmp(key, "slow_gain")) next.slow_gain = value;
            else if (!strcmp(key, "fast_gain")) next.fast_gain = value;
            else if (!strcmp(key, "slow_speed")) next.slow_speed = value;
            else if (!strcmp(key, "fast_speed")) next.fast_speed = value;
            else invalid = 1;
        }
        fclose(file);
        if (invalid || next.units_per_mm < 1 || next.units_per_mm > 2000 ||
            next.slow_gain < 1 || next.fast_gain < next.slow_gain || next.fast_gain > 60 ||
            next.slow_speed < 0 || next.fast_speed <= next.slow_speed || next.fast_speed > 2000)
            next.enabled = 0;
    }
    local_config = next;
    return next;
}

static int transform(void *event)
{
    pthread_once(&once, initialize);
    if (!available) return 0;
    void *base = base_event(event);
    if (event_type(base) != LIBINPUT_EVENT_POINTER_MOTION) return 0;
    void *device = event_device(base);
    struct settings cfg = read_settings();
    const char *name = device_name(device);
    if (!name || strcmp(name, cfg.device_name)) return 0;
    if (motion.valid && motion.base == base) return 1;
    if (!cfg.enabled) {
        memset(&motion, 0, sizeof(motion));
        return 0;
    }
    uint64_t time = event_time(event);
    int reset = motion.device != device || !motion.last_time || time <= motion.last_time ||
                time - motion.last_time > 80000;
    double dt = reset ? 0.008 : (time - motion.last_time) / 1000000.0;
    double x = raw_dx(event) / cfg.units_per_mm;
    double y = raw_dy(event) / cfg.units_per_mm;
    double speed = hypot(x, y) / dt;
    if (!isfinite(speed)) return 0;
    /* Smooth gain over 12 ms, without delaying or interpolating cursor position.
     * Reset on a new swipe or a reversal to recover precise corrections quickly.
     */
    if (reset || x * motion.previous_x + y * motion.previous_y < 0)
        motion.filtered_speed = speed;
    else
        motion.filtered_speed += (speed - motion.filtered_speed) * (1.0 - exp(-dt / 0.012));
    double u = (motion.filtered_speed - cfg.slow_speed) / (cfg.fast_speed - cfg.slow_speed);
    u = fmax(0.0, fmin(1.0, u));
    double gain = cfg.slow_gain + (cfg.fast_gain - cfg.slow_gain) * u * u * (3.0 - 2.0 * u);
    motion.dx = x * gain;
    motion.dy = y * gain;
    motion.base = base;
    motion.device = device;
    motion.last_time = time;
    motion.previous_x = x;
    motion.previous_y = y;
    motion.valid = 1;
    return 1;
}

double libinput_event_pointer_get_dx(void *event)
{
    return transform(event) ? motion.dx : (native_dx ? native_dx(event) : 0.0);
}

double libinput_event_pointer_get_dy(void *event)
{
    return transform(event) ? motion.dy : (native_dy ? native_dy(event) : 0.0);
}

double libinput_event_pointer_get_scroll_value(void *event, int axis)
{
    pthread_once(&once, initialize);
    double value = native_scroll ? native_scroll(event, axis) : 0.0;
    if (!available || !native_scroll || !has_axis || axis != 0) return value;
    void *base = base_event(event);
    if (event_type(base) != LIBINPUT_EVENT_POINTER_SCROLL_FINGER || !has_axis(event, axis)) return value;
    void *device = event_device(base);
    struct settings device_cfg = read_settings();
    const char *name = device_name(device);
    if (!name || strcmp(name, device_cfg.device_name)) return value;
    if (scrolling.valid && scrolling.base == base) return scrolling.value;
    struct scroll_settings cfg = read_scroll_settings();
    if (!cfg.enabled || !isfinite(value)) {
        memset(&scrolling, 0, sizeof(scrolling));
        return value;
    }
    /* Preserve libinput's exact zero end marker for application kinetic scrolling. */
    if (value == 0.0) {
        memset(&scrolling, 0, sizeof(scrolling));
        scrolling.base = base;
        scrolling.valid = 1;
        return value;
    }
    if (!scroll_seen) {
        fprintf(stderr, "trackpad-curve: vertical scroll active (finger event %d)\n",
                LIBINPUT_EVENT_POINTER_SCROLL_FINGER);
        scroll_seen = 1;
    }
    uint64_t time = event_time(event);
    int reset = scrolling.device != device || !scrolling.last_time || time <= scrolling.last_time ||
                time - scrolling.last_time > 80000;
    double dt = reset ? 0.008 : (time - scrolling.last_time) / 1000000.0;
    /* Scroll deltas are native relative scroll units, not raw touchpad coordinates.
     * Speed thresholds therefore use native scroll units/s, before our multiplier.
     */
    double speed = fabs(value) / dt;
    if (reset || value * scrolling.previous_value < 0)
        scrolling.filtered_speed = speed;
    else
        scrolling.filtered_speed += (speed - scrolling.filtered_speed) * (1.0 - exp(-dt / 0.012));
    double u = (scrolling.filtered_speed - cfg.slow_speed) / (cfg.fast_speed - cfg.slow_speed);
    u = fmax(0.0, fmin(1.0, u));
    double multiplier = cfg.slow_multiplier +
                        (cfg.fast_multiplier - cfg.slow_multiplier) * u * u * (3.0 - 2.0 * u);
    scrolling.value = value * multiplier;
    scrolling.base = base;
    scrolling.device = device;
    scrolling.last_time = time;
    scrolling.previous_value = value;
    scrolling.valid = 1;
    return scrolling.value;
}

void libinput_event_destroy(void *event)
{
    pthread_once(&once, initialize);
    if (available && event_type(event) == LIBINPUT_EVENT_DEVICE_REMOVED && event_device(event) == motion.device)
        memset(&motion, 0, sizeof(motion));
    else if (motion.base == event) {
        motion.valid = 0;
        motion.base = NULL; /* libinput can reuse this address for the next event. */
    }
    if (available && event_type(event) == LIBINPUT_EVENT_DEVICE_REMOVED && event_device(event) == scrolling.device)
        memset(&scrolling, 0, sizeof(scrolling));
    else if (scrolling.base == event) {
        scrolling.valid = 0;
        scrolling.base = NULL;
    }
    if (native_destroy) native_destroy(event);
}
