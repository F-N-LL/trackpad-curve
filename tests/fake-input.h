#include <stdint.h>
struct device { const char *name; };
struct event {
    int type;
    struct device *device;
    uint64_t time;
    double x, y, native_x, native_y, scroll, horizontal_scroll;
    int vertical_axis;
};
double libinput_event_pointer_get_dx(void *);
double libinput_event_pointer_get_dy(void *);
double libinput_event_pointer_get_dx_unaccelerated(void *);
double libinput_event_pointer_get_dy_unaccelerated(void *);
double libinput_event_pointer_get_scroll_value(void *, int);
void libinput_event_destroy(void *);
