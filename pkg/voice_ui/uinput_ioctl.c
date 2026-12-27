// Minimal Linux `/dev/uinput` ioctl shim for pure-Blood virtual keyboard synthesis.
// All keycode mapping, Shift/Ctrl chords, and 24-byte `input_event` packet encoding live in pure Blood (`pkg/voice_os/uinput.blood`).

#include <fcntl.h>
#include <linux/uinput.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int g_uinput_fd = -1;

int32_t bv_uinput_open(void) {
    if (g_uinput_fd >= 0) {
        return 0;
    }
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        return -1;
    }

    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0) {
        close(fd);
        return -1;
    }
    for (int code = 1; code <= 127; code++) {
        (void)ioctl(fd, UI_SET_KEYBIT, code);
    }

    struct uinput_setup usetup;
    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor = 0x1209;
    usetup.id.product = 0xB10D;
    strncpy(usetup.name, "Bloody Voice Virtual Keyboard", UINPUT_MAX_NAME_SIZE - 1);

    if (ioctl(fd, UI_DEV_SETUP, &usetup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        return -1;
    }

    // Brief kernel settle so Wayland/libinput registers the newly attached virtual keyboard.
    usleep(60000);
    g_uinput_fd = fd;
    return 0;
}

int32_t bv_uinput_write_events(const uint8_t *bytes, size_t len) {
    if (g_uinput_fd < 0 || bytes == NULL || len == 0 || (len % 24) != 0) {
        return -1;
    }
    // Emit one 24-byte `input_event` at a time with a brief pause after each EV_SYN/SYN_REPORT
    // so Wayland compositors and terminals never drop or reorder fast virtual keystrokes.
    for (size_t off = 0; off < len; off += 24) {
        ssize_t n = write(g_uinput_fd, bytes + off, 24);
        if (n != 24) {
            return -1;
        }
        uint16_t ev_type = (uint16_t)bytes[off + 16] | ((uint16_t)bytes[off + 17] << 8);
        if (ev_type == EV_SYN) {
            usleep(1600);
        }
    }
    return 0;
}

void bv_uinput_close(void) {
    if (g_uinput_fd >= 0) {
        (void)ioctl(g_uinput_fd, UI_DEV_DESTROY);
        close(g_uinput_fd);
        g_uinput_fd = -1;
    }
}
