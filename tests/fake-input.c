#include "fake-input.h"
double libinput_event_pointer_get_dx(void *e) { return ((struct event *)e)->native_x; }
double libinput_event_pointer_get_dy(void *e) { return ((struct event *)e)->native_y; }
double libinput_event_pointer_get_dx_unaccelerated(void *e) { return ((struct event *)e)->x; }
double libinput_event_pointer_get_dy_unaccelerated(void *e) { return ((struct event *)e)->y; }
double libinput_event_pointer_get_scroll_value(void *e, int axis)
{ return axis == 0 ? ((struct event *)e)->scroll : ((struct event *)e)->horizontal_scroll; }
int libinput_event_pointer_has_axis(void *e, int axis)
{ return axis == 0 ? ((struct event *)e)->vertical_axis : 1; }
uint64_t libinput_event_pointer_get_time_usec(void *e) { return ((struct event *)e)->time; }
void *libinput_event_pointer_get_base_event(void *e) { return e; }
void *libinput_event_get_device(void *e) { return ((struct event *)e)->device; }
const char *libinput_device_get_name(void *d) { return ((struct device *)d)->name; }
int libinput_event_get_type(void *e) { return ((struct event *)e)->type; }
void libinput_event_destroy(void *e) { (void)e; }
