#!/usr/bin/env python3
# Runs the SDL2 gallery on every stage under a virtual X server, drives it with the real X input (XTest): the pointer over a grid, clicks,
# double clicks, right clicks, drags, the wheel, keys and text. Then asks it to quit (SIGTERM, which SDL turns into a quit event) and reads
# its exit code and what the sanitizers wrote. Used as:
#
#   xvfb-run -a -s "-screen 0 1280x800x24" python3 tarefas/G3/gallery_stages.py build/igui_sdl2_original_widgets_demo [stage...]
#
# The build is the one with the sanitizers on (ASan, UBSan, LSan, IGUI_FAIL_ON_SANITIZER_REPORT).

import os
import re
import signal
import subprocess
import sys
import time
from ctypes import CDLL, c_int, c_ulong, c_void_p

STAGES = ["menu", "demo", "basic", "controls", "scroll", "inputs", "menus", "dialogs", "dock", "properties", "editor", "nodes", "timeline",
          "gizmos", "tools", "gallery", "specialty", "video", "sidetabs", "collapsible", "filedialog"]

x11 = CDLL("libX11.so.6")
xtst = CDLL("libXtst.so.6")
x11.XOpenDisplay.restype = c_void_p
x11.XOpenDisplay.argtypes = [c_void_p]
x11.XFlush.argtypes = [c_void_p]
x11.XKeysymToKeycode.argtypes = [c_void_p, c_ulong]
x11.XKeysymToKeycode.restype = c_int
xtst.XTestFakeMotionEvent.argtypes = [c_void_p, c_int, c_int, c_int, c_ulong]
xtst.XTestFakeButtonEvent.argtypes = [c_void_p, c_int, c_int, c_ulong]
xtst.XTestFakeKeyEvent.argtypes = [c_void_p, c_int, c_int, c_ulong]
display = x11.XOpenDisplay(None)


def move(x, y):
    xtst.XTestFakeMotionEvent(display, -1, x, y, 0)
    x11.XFlush(display)


def button(n, down):
    xtst.XTestFakeButtonEvent(display, n, 1 if down else 0, 0)
    x11.XFlush(display)


def click(x, y, n=1, times=1):
    move(x, y)
    for _ in range(times):
        button(n, True)
        time.sleep(0.03)
        button(n, False)
        time.sleep(0.03)


def wheel(x, y, up):
    move(x, y)
    button(4 if up else 5, True)
    button(4 if up else 5, False)


def key(sym, shift=False, ctrl=False):
    code = x11.XKeysymToKeycode(display, sym)
    mods = []
    if ctrl:
        mods.append(x11.XKeysymToKeycode(display, 0xFFE3))
    if shift:
        mods.append(x11.XKeysymToKeycode(display, 0xFFE1))
    for m in mods:
        xtst.XTestFakeKeyEvent(display, m, 1, 0)
    xtst.XTestFakeKeyEvent(display, code, 1, 0)
    xtst.XTestFakeKeyEvent(display, code, 0, 0)
    for m in reversed(mods):
        xtst.XTestFakeKeyEvent(display, m, 0, 0)
    x11.XFlush(display)


def window_origin(pid_name="iGUI SDL2"):
    tree = subprocess.check_output(["xwininfo", "-root", "-tree"], text=True)
    m = re.search(r'(0x[0-9a-f]+) "iGUI SDL2', tree)
    if not m:
        return None
    info = subprocess.check_output(["xwininfo", "-id", m.group(1)], text=True)
    return (int(re.search(r"Absolute upper-left X:\s+(-?\d+)", info)[1]), int(re.search(r"Absolute upper-left Y:\s+(-?\d+)", info)[1]),
            int(re.search(r"Width:\s+(\d+)", info)[1]), int(re.search(r"Height:\s+(\d+)", info)[1]))


def drive(ox, oy, w, h):
    for gy in range(40, h - 10, 70):
        for gx in range(30, w - 10, 130):
            move(ox + gx, oy + gy)
            time.sleep(0.004)
    for gy in range(50, h - 20, 90):
        for gx in range(40, w - 20, 170):
            click(ox + gx, oy + gy)
            time.sleep(0.01)
    for gy in range(60, h - 20, 160):
        click(ox + 200, oy + gy, 1, 2)
        click(ox + 400, oy + gy, 3)
        click(ox + 600, oy + gy, 2)
    for gy in range(80, h - 40, 120):
        move(ox + 100, oy + gy)
        button(1, True)
        for step in range(10):
            move(ox + 100 + step * 60, oy + gy + step * 8)
            time.sleep(0.01)
        button(1, False)
    for _ in range(6):
        wheel(ox + w // 2, oy + h // 2, True)
        wheel(ox + w // 3, oy + h // 3, False)
    for sym in (0xFF09, 0xFF0D, 0x20, 0xFF51, 0xFF53, 0xFF52, 0xFF54, 0xFF50, 0xFF57, 0xFF55, 0xFF56, 0xFF1B, 0xFFFF, 0xFF08, 0x61, 0x62):
        key(sym)
    key(0x61, ctrl=True)
    key(0x63, ctrl=True)
    key(0x76, ctrl=True)
    key(0x7A, ctrl=True)
    key(0xFF51, shift=True)
    for sym in range(0x61, 0x7B):
        key(sym)
    time.sleep(0.2)


def shot():
    return subprocess.check_output(["import", "-window", "root", "rgb:-"])


def run(binary, stage):
    env = dict(os.environ)
    env["ASAN_OPTIONS"] = env.get("ASAN_OPTIONS", "detect_leaks=1:abort_on_error=0")
    env["UBSAN_OPTIONS"] = env.get("UBSAN_OPTIONS", "print_stacktrace=1")
    app = subprocess.Popen([binary, stage], stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    origin = None
    for _ in range(100):
        origin = window_origin()
        if origin or app.poll() is not None:
            break
        time.sleep(0.1)
    if not origin:
        app.kill()
        out, err = app.communicate()
        return False, "the window did not appear: " + err.decode(errors="replace")[-400:]
    time.sleep(0.8)
    try:
        before = shot()
        drive(*origin)
        changed = shot() != before
        if app.poll() is not None:
            out, err = app.communicate()
            return False, "it quit by itself, exit code %s: %s" % (app.returncode, err.decode(errors="replace")[-600:])
        app.send_signal(signal.SIGTERM)
        out, err = app.communicate(timeout=60)
    except subprocess.TimeoutExpired:
        app.kill()
        return False, "it did not quit when asked"
    err = err.decode(errors="replace")
    bad = re.search(r"runtime error|AddressSanitizer|LeakSanitizer|SUMMARY:", err)
    if app.returncode != 0 or bad:
        return False, "exit code %s: %s" % (app.returncode, err[-900:])
    return True, "" if changed else "(the screen did not change)"


def main():
    binary = sys.argv[1]
    stages = sys.argv[2:] or STAGES
    failed = 0
    for stage in stages:
        t0 = time.time()
        ok, why = run(binary, stage)
        print("%-12s %s (%.1f s) %s" % (stage, "ok" if ok else "FAILED", time.time() - t0, why if ok else ""), flush=True)
        if not ok:
            failed += 1
            print("    " + why.replace("\n", "\n    "), flush=True)
    print("%d of %d stages failed" % (failed, len(stages)))
    return 1 if failed else 0


sys.exit(main())
