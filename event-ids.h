#ifndef TRACKPAD_EVENT_IDS_H
#define TRACKPAD_EVENT_IDS_H
/* Public libinput ABI IDs, checked against the upstream header:
 * https://wayland.freedesktop.org/libinput/doc/latest/api/libinput_8h_source.html
 * POINTER_AXIS precedes the three modern scroll types; finger scrolling is 405.
 */
enum {
    LIBINPUT_EVENT_DEVICE_REMOVED = 2,
    LIBINPUT_EVENT_POINTER_MOTION = 400,
    LIBINPUT_EVENT_POINTER_SCROLL_WHEEL = 404,
    LIBINPUT_EVENT_POINTER_SCROLL_FINGER = 405,
    LIBINPUT_EVENT_POINTER_SCROLL_CONTINUOUS = 406
};
#endif
