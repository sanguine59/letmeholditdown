# Toggle-Hold Macro

A small key-latching macro. Turn the macro on with a master key,
then tap any key to make the game treat it as held down. Tap the same key again,
or turn the macro off, to release it.


```
windows/macro.c   Windows build
linux/macro.c     Linux build 
```

## How it works

Both versions share the same idea and the same key layout:

- **Down arrow** turns the macro on or off.
- **F9** quits the program and releases everything it was holding.
- While the macro is **on**, tapping a key latches it down. Tapping the same
  key again releases it. Turning the macro off releases all latched keys at once.
- While the macro is **off**, the keyboard behaves completely normally.

The important detail is that each build reads real key presses and injects its
own synthetic ones, and it can tell the two apart. That is what makes "tap again
to release" work reliably, which a simple polling loop cannot do because it would
react to its own injected presses.

## Windows

### Build

Use any of these toolchains from the `windows` folder.

MinGW:

```
gcc macro.c -o macro.exe
```

MSVC (Developer Command Prompt):

```
cl macro.c user32.lib
```

### Run

Double-click `macro.exe` or run it from a terminal. No administrator rights are
needed for normal desktop use. If you play Minecraft as administrator, run the
macro as administrator too, otherwise the hook cannot see the game's keys.

### Notes

- This build handles keyboard keys only. Mouse buttons (attack and use) are not
  covered.
- Modifier keys such as Shift (sneak) and Ctrl (sprint) can be latched.

## Linux

### Build

From the `linux` folder:

```
gcc macro.c -o macro
```

### Run

The program needs access to the raw input devices, so run it with root or with
the right group membership.

Auto-detect the keyboard:

```
sudo ./macro
```

Or pass the device explicitly if auto-detect picks the wrong one:

```
sudo ./macro /dev/input/event3
```

To find your keyboard device, list the inputs by name:

```
ls -l /dev/input/by-id/
```

Look for an entry ending in `-kbd` and follow it to its `eventX` number, or use
`sudo evtest` to watch which device reacts when you type.

### Permissions without sudo

To avoid `sudo`, add yourself to the `input` group and allow access to uinput:

```
sudo usermod -aG input $USER
echo 'KERNEL=="uinput", MODE="0660", GROUP="input"' | sudo tee /etc/udev/rules.d/99-uinput.rules
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Log out and back in for the group change to take effect. Make sure the `uinput`
kernel module is loaded (`sudo modprobe uinput`).

### Important safety note

While running, this build grabs your keyboard exclusively. That grab is what
suppresses the physical keys, but it also means the keyboard does nothing except
feed this program. Always keep a way out:

- **F9** quits cleanly and releases the grab.
- Keep a second keyboard, or an SSH session, or a spare TTY open while testing,
  in case the program hangs before you can press F9.

The kernel releases the grab automatically when the process exits, so killing
the program from another terminal also restores the keyboard.

