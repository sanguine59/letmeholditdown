#include <windows.h>
#include <stdbool.h>
#include <stdio.h>

#define TOGGLE_KEY VK_DOWN
#define EXIT_KEY   VK_F9

#define REPEAT_DELAY_MS  30
#define REPEAT_RATE_MS   30

static volatile bool macro_on = false;
static volatile bool running  = true;

static volatile bool latched[256]    = { false };
static bool          phys_down[256]  = { false };
static DWORD         latched_at[256] = { 0 };

static bool never_latch[256] = { false };

static HHOOK  g_hook = NULL;
static HANDLE g_repeat_thread = NULL;
static HANDLE g_log_thread    = NULL;

static void init_never_latch(void) {
    never_latch[VK_UP]    = true;
    never_latch[VK_DOWN]  = true;
    never_latch[VK_LEFT]  = true;
    never_latch[VK_RIGHT] = true;
}

enum { LOG_ON, LOG_OFF, LOG_HOLD, LOG_FREE, LOG_QUIT };

typedef struct {
    int kind;
    int vk;
} LogEvent;

#define LOG_CAP 512
static LogEvent      log_ring[LOG_CAP];
static volatile LONG log_head = 0;
static volatile LONG log_tail = 0;

static void log_push(int kind, int vk) {
    LONG idx = InterlockedIncrement(&log_head) - 1;
    log_ring[idx & (LOG_CAP - 1)].kind = kind;
    log_ring[idx & (LOG_CAP - 1)].vk   = vk;
}

static const char *key_name(int vk, char *buf, size_t n) {
    UINT sc = MapVirtualKey((UINT)vk, MAPVK_VK_TO_VSC);
    switch (vk) {
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
        case VK_PRIOR: case VK_NEXT: case VK_END: case VK_HOME:
        case VK_INSERT: case VK_DELETE: case VK_DIVIDE: case VK_NUMLOCK:
            sc |= 0x100;                /* extended key flag */
            break;
        default: break;
    }
    if (sc && GetKeyNameTextA((LONG)(sc << 16), buf, (int)n) > 0) return buf;
    snprintf(buf, n, "VK_%d", vk);
    return buf;
}

static DWORD WINAPI log_thread(LPVOID unused) {
    (void)unused;
    char namebuf[64];

    for (;;) {
        while (log_tail != log_head) {
            LogEvent e = log_ring[log_tail & (LOG_CAP - 1)];
            log_tail++;

            switch (e.kind) {
                case LOG_ON:   printf("[MACRO ON]\n");  break;
                case LOG_OFF:  printf("[MACRO OFF]\n"); break;
                case LOG_HOLD:
                    printf("[HOLD ] key %d (%s)\n",
                           e.vk, key_name(e.vk, namebuf, sizeof namebuf));
                    break;
                case LOG_FREE:
                    printf("[FREE ] key %d (%s)\n",
                           e.vk, key_name(e.vk, namebuf, sizeof namebuf));
                    break;
                case LOG_QUIT:
                    printf("[QUIT ] releasing held keys\n");
                    break;
            }
            fflush(stdout);
        }
        if (!running) break;
        Sleep(10);
    }
    return 0;
}


static void inject(WORD vk, bool key_up) {
    INPUT in = {0};
    in.type       = INPUT_KEYBOARD;
    in.ki.wVk     = vk;
    in.ki.dwFlags = key_up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &in, sizeof(INPUT));
}

static void release_all(void) {
    for (int i = 0; i < 256; i++) {
        if (latched[i]) {
            latched[i] = false;
            inject((WORD)i, true);
            log_push(LOG_FREE, i);
        }
    }
}


static DWORD WINAPI repeat_thread(LPVOID unused) {
    (void)unused;
    while (running) {
        Sleep(REPEAT_RATE_MS);
        if (!macro_on) continue;

        DWORD now = GetTickCount();
        for (int i = 0; i < 256; i++) {
            if (!latched[i]) continue;
            if (now - latched_at[i] < REPEAT_DELAY_MS) continue;
            inject((WORD)i, false);
        }
    }
    return 0;
}

LRESULT CALLBACK keyboard_proc(int code, WPARAM wParam, LPARAM lParam) {
    if (code != HC_ACTION) {
        return CallNextHookEx(g_hook, code, wParam, lParam);
    }

    KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)lParam;

    if (k->flags & LLKHF_INJECTED) {
        return CallNextHookEx(g_hook, code, wParam, lParam);
    }

    int  vk      = (int)k->vkCode;
    bool is_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    bool is_up   = (wParam == WM_KEYUP   || wParam == WM_SYSKEYUP);

    if (vk == EXIT_KEY && is_down) {
        log_push(LOG_QUIT, 0);
        release_all();
        running = false;
        PostQuitMessage(0);
        return 1;
    }

    if (vk == TOGGLE_KEY) {
        if (is_down && !phys_down[vk]) {
            phys_down[vk] = true;
            macro_on = !macro_on;
            if (!macro_on) release_all();
            log_push(macro_on ? LOG_ON : LOG_OFF, 0);
        } else if (is_up) {
            phys_down[vk] = false;
        }
        return 1;
    }

    if (never_latch[vk]) {
        return CallNextHookEx(g_hook, code, wParam, lParam);
    }

    if (!macro_on) {
        return CallNextHookEx(g_hook, code, wParam, lParam);
    }

    if (is_down) {
        if (!phys_down[vk]) {
            phys_down[vk] = true;
            if (!latched[vk]) {
                latched_at[vk] = GetTickCount();
                latched[vk]    = true;
                inject((WORD)vk, false);
                log_push(LOG_HOLD, vk);
            } else {
                latched[vk] = false;
                inject((WORD)vk, true);
                log_push(LOG_FREE, vk);
            }
        }
        return 1;
    }

    if (is_up) {
        phys_down[vk] = false;
        return 1;
    }

    return CallNextHookEx(g_hook, code, wParam, lParam);
}

int main(void) {
    init_never_latch();

    printf("Toggle-hold macro (Windows)\n");
    printf("Down arrow : turn macro on/off\n");
    printf("F9         : quit (releases all held keys)\n");
    printf("Arrow keys : ignored by the macro, always pass through\n");
    printf("When ON, tap any other key to hold it, tap again to release.\n\n");
    fflush(stdout);

    g_hook = SetWindowsHookEx(WH_KEYBOARD_LL, keyboard_proc, GetModuleHandle(NULL), 0);
    if (!g_hook) {
        printf("Failed to install hook (error %lu)\n", GetLastError());
        return 1;
    }

    g_log_thread    = CreateThread(NULL, 0, log_thread,    NULL, 0, NULL);
    g_repeat_thread = CreateThread(NULL, 0, repeat_thread, NULL, 0, NULL);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    running = false;
    release_all();

    if (g_repeat_thread) {
        WaitForSingleObject(g_repeat_thread, 1000);
        CloseHandle(g_repeat_thread);
    }
    if (g_log_thread) {
        WaitForSingleObject(g_log_thread, 1000);
        CloseHandle(g_log_thread);
    }

    UnhookWindowsHookEx(g_hook);
    printf("Stopped.\n");
    return 0;
}       