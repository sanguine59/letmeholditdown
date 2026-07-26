#include <windows.h>
#include <stdbool.h>
#include <stdio.h>

#define TOGGLE_KEY VK_DOWN
#define EXIT_KEY   VK_F9

static bool macro_on = false;
static bool latched[256]   = { false };
static bool phys_down[256] = { false };

static HHOOK g_hook = NULL;

static void inject(WORD vk, bool key_up) {
    INPUT in = {0};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.dwFlags = key_up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &in, sizeof(INPUT));
}

static void release_all(void) {
    for (int i = 0; i < 256; i++) {
        if (latched[i]) {
            inject((WORD)i, true);
            latched[i] = false;
        }
    }
}

LRESULT CALLBACK keyboard_proc(int code, WPARAM wParam, LPARAM lParam) {
    if (code != HC_ACTION) {
        return CallNextHookEx(g_hook, code, wParam, lParam);
    }

    KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)lParam;

    if (k->flags & LLKHF_INJECTED) {
        return CallNextHookEx(g_hook, code, wParam, lParam);
    }

    int vk = (int)k->vkCode;
    bool is_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    bool is_up   = (wParam == WM_KEYUP   || wParam == WM_SYSKEYUP);

    if (vk == EXIT_KEY && is_down) {
        release_all();
        PostQuitMessage(0);
        return 1;
    }

    if (vk == TOGGLE_KEY) {
        if (is_down && !phys_down[vk]) {
            phys_down[vk] = true;
            macro_on = !macro_on;
            if (!macro_on) release_all();
            printf(macro_on ? "[MACRO ON]\n" : "[MACRO OFF]\n");
        } else if (is_up) {
            phys_down[vk] = false;
        }
        return 1;
    }

    if (!macro_on) {
        return CallNextHookEx(g_hook, code, wParam, lParam);
    }

    if (is_down) {
        if (!phys_down[vk]) {
            phys_down[vk] = true;
            latched[vk] = !latched[vk];
            if (latched[vk]) {
                inject((WORD)vk, false);
                printf("[HOLD ] key %d\n", vk);
            } else {
                inject((WORD)vk, true);
                printf("[FREE ] key %d\n", vk);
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
    printf("Toggle-hold macro (Windows)\n");
    printf("Down arrow : turn macro on/off\n");
    printf("F9         : quit (releases all held keys)\n");
    printf("When ON, tap a key to hold it, tap the same key again to release.\n\n");

    g_hook = SetWindowsHookEx(WH_KEYBOARD_LL, keyboard_proc, GetModuleHandle(NULL), 0);
    if (!g_hook) {
        printf("Failed to install hook (error %lu)\n", GetLastError());
        return 1;
    }

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    release_all();
    UnhookWindowsHookEx(g_hook);
    printf("Stopped.\n");
    return 0;
}
