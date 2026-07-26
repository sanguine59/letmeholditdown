#define _GNU_SOURCE
#include <linux/input.h>
#include <linux/uinput.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <errno.h>
#include <sys/ioctl.h>

#define TOGGLE_KEY KEY_DOWN
#define EXIT_KEY   KEY_F9

static bool macro_on = false;
static bool latched[KEY_MAX + 1] = { false };

static void emit(int fd, int type, int code, int val) {
    struct input_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type  = (unsigned short)type;
    ev.code  = (unsigned short)code;
    ev.value = val;
    (void)!write(fd, &ev, sizeof(ev));
}

static void emit_key(int fd, int code, int val) {
    emit(fd, EV_KEY, code, val);
    emit(fd, EV_SYN, SYN_REPORT, 0);
}

static void release_all(int ufd) {
    for (int i = 0; i <= KEY_MAX; i++) {
        if (latched[i]) {
            emit_key(ufd, i, 0);
            latched[i] = false;
        }
    }
}

static int test_bit(const unsigned long *arr, int bit) {
    return (arr[bit / (8 * sizeof(long))] >> (bit % (8 * sizeof(long)))) & 1;
}

static int looks_like_keyboard(int fd) {
    unsigned long keys[(KEY_MAX / (8 * sizeof(long))) + 1];
    memset(keys, 0, sizeof(keys));
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0) return 0;
    return test_bit(keys, KEY_A) && test_bit(keys, KEY_Z) &&
           test_bit(keys, KEY_SPACE) && test_bit(keys, KEY_ENTER);
}

static int find_keyboard(char *out, size_t n) {
    for (int i = 0; i < 32; i++) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        int ok = looks_like_keyboard(fd);
        close(fd);
        if (ok) { snprintf(out, n, "%s", path); return 0; }
    }
    return -1;
}

static int make_uinput(void) {
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) { perror("open /dev/uinput"); return -1; }

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);
    for (int i = 0; i <= KEY_MAX; i++) ioctl(fd, UI_SET_KEYBIT, i);

    struct uinput_user_dev uidev;
    memset(&uidev, 0, sizeof(uidev));
    snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "toggle-hold-macro");
    uidev.id.bustype = BUS_USB;
    uidev.id.vendor  = 0x1234;
    uidev.id.product = 0x5678;
    uidev.id.version = 1;

    if (write(fd, &uidev, sizeof(uidev)) < 0) { perror("write uinput"); close(fd); return -1; }
    if (ioctl(fd, UI_DEV_CREATE) < 0) { perror("UI_DEV_CREATE"); close(fd); return -1; }
    return fd;
}

int main(int argc, char **argv) {
    char devpath[128];

    if (argc >= 2) {
        snprintf(devpath, sizeof(devpath), "%s", argv[1]);
    } else if (find_keyboard(devpath, sizeof(devpath)) < 0) {
        fprintf(stderr, "Could not auto-detect a keyboard. Pass the device path:\n");
        fprintf(stderr, "  sudo %s /dev/input/eventX\n", argv[0]);
        return 1;
    }

    int kfd = open(devpath, O_RDONLY);
    if (kfd < 0) { perror("open keyboard"); return 1; }

    int ufd = make_uinput();
    if (ufd < 0) { close(kfd); return 1; }

    if (ioctl(kfd, EVIOCGRAB, 1) < 0) {
        perror("EVIOCGRAB");
        close(kfd); close(ufd);
        return 1;
    }

    printf("Toggle-hold macro (Linux)\n");
    printf("Device: %s\n", devpath);
    printf("Down arrow : turn macro on/off\n");
    printf("F9         : quit (releases all held keys)\n");
    printf("When ON, tap a key to hold it, tap the same key again to release.\n\n");

    struct input_event ev;
    bool running = true;
    while (running) {
        ssize_t rd = read(kfd, &ev, sizeof(ev));
        if (rd != (ssize_t)sizeof(ev)) {
            if (errno == EINTR) continue;
            break;
        }

        if (ev.type != EV_KEY) {
            if (!macro_on) emit(ufd, ev.type, ev.code, ev.value);
            continue;
        }

        int code = ev.code;
        int val  = ev.value;

        if (code == EXIT_KEY && val == 1) {
            release_all(ufd);
            running = false;
            continue;
        }

        if (code == TOGGLE_KEY) {
            if (val == 1) {
                macro_on = !macro_on;
                if (!macro_on) release_all(ufd);
                printf(macro_on ? "[MACRO ON]\n" : "[MACRO OFF]\n");
                fflush(stdout);
            }
            continue;
        }

        if (!macro_on) {
            emit(ufd, ev.type, ev.code, ev.value);
            continue;
        }

        if (val == 1) {
            latched[code] = !latched[code];
            emit_key(ufd, code, latched[code] ? 1 : 0);
            printf(latched[code] ? "[HOLD ] code %d\n" : "[FREE ] code %d\n", code);
            fflush(stdout);
        }
    }

    release_all(ufd);
    ioctl(kfd, EVIOCGRAB, 0);
    ioctl(ufd, UI_DEV_DESTROY);
    close(kfd);
    close(ufd);
    printf("Stopped.\n");
    return 0;
}
