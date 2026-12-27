// Minimal Linux `/dev/uinput` ioctl shim for pure-Blood virtual keyboard synthesis.
// All keycode mapping, Shift/Ctrl chords, and 24-byte `input_event` packet encoding live in pure Blood (`pkg/voice_os/uinput.blood`).

#include <errno.h>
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
    // Open blocking (not O_NONBLOCK) so EAGAIN never aborts mid-keystroke leaving Shift/Ctrl stuck!
    int fd = open("/dev/uinput", O_WRONLY);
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

static int write_exact_ev(int fd, const struct input_event *ev) {
    const uint8_t *p = (const uint8_t *)ev;
    size_t rem = sizeof(*ev);
    while (rem > 0) {
        ssize_t n = write(fd, p, rem);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        p += (size_t)n;
        rem -= (size_t)n;
    }
    return 0;
}

int32_t bv_uinput_write_events(const uint8_t *bytes, size_t len) {
    if (g_uinput_fd < 0 || bytes == NULL || len == 0 || (len % 24) != 0) {
        return -1;
    }
    // Deserialize 24-byte canonical Blood packet into native `struct input_event` (works on both 64-bit & 32-bit Linux!).
    for (size_t off = 0; off < len; off += 24) {
        struct input_event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = (uint16_t)bytes[off + 16] | ((uint16_t)bytes[off + 17] << 8);
        ev.code = (uint16_t)bytes[off + 18] | ((uint16_t)bytes[off + 19] << 8);
        uint32_t raw_v = (uint32_t)bytes[off + 20]
            | ((uint32_t)bytes[off + 21] << 8)
            | ((uint32_t)bytes[off + 22] << 16)
            | ((uint32_t)bytes[off + 23] << 24);
        ev.value = (int32_t)raw_v;
        if (write_exact_ev(g_uinput_fd, &ev) != 0) {
            return -1;
        }
        if (ev.type == EV_SYN) {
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
