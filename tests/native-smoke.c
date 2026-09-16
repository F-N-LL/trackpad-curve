#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

/* Minimal declarations of the public opaque libinput ABI, as in curve.c. */
struct interface {
    int (*open_restricted)(const char *, int, void *);
    void (*close_restricted)(int, void *);
};
extern void *libinput_path_create_context(const struct interface *, void *);
extern void *libinput_path_add_device(void *, const char *);
extern int libinput_dispatch(void *);
extern void *libinput_get_event(void *);
extern void libinput_event_destroy(void *);
extern void *libinput_unref(void *);

static int open_device(const char *path, int flags, void *data)
{
    (void)data;
    int fd = open(path, flags);
    return fd < 0 ? -errno : fd;
}
static void close_device(int fd, void *data) { (void)data; close(fd); }

int main(void)
{
    struct interface interface = {open_device, close_device};
    void *context = libinput_path_create_context(&interface, NULL);
    if (!context || !libinput_path_add_device(context, "/dev/input/event4")) {
        fputs("Could not read trackpad for native ABI smoke check\n", stderr);
        if (context) libinput_unref(context);
        return 1;
    }
    libinput_dispatch(context);
    int count = 0;
    void *event;
    while ((event = libinput_get_event(context))) {
        libinput_event_destroy(event);
        count++;
    }
    libinput_unref(context);
    printf("PASS: adapter loaded with installed libinput; processed %d real device events\n", count);
    return count ? 0 : 1;
}
