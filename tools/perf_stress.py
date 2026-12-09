"""Windows CPU/memory stress sampling, explicitly invoked; not a regression/CTest runner.

Build: python tools/cl_one.py tools/probe/perf_stress.cpp build/performance/perf_stress.exe
Run:   python tools/perf_stress.py --exe build/performance/perf_stress.exe --out build/performance
"""
import argparse
import ctypes
from ctypes import wintypes as wt
import datetime
import hashlib
import json
import math
from pathlib import Path
import subprocess
import time

import psutil
import verify_render as vr

ROOT = Path(__file__).resolve().parent.parent
u = vr.user32
u.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
u.PostMessageW.restype = wt.BOOL
u.SetWindowPos.argtypes = [wt.HWND, wt.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wt.UINT]
u.WindowFromPoint.argtypes = [wt.POINT]
u.WindowFromPoint.restype = wt.HWND
u.GetGuiResources.argtypes = [wt.HANDLE, wt.DWORD]
u.GetGuiResources.restype = wt.DWORD
kernel = ctypes.WinDLL("kernel32")
kernel.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
kernel.OpenProcess.restype = wt.HANDLE
kernel.CloseHandle.argtypes = [wt.HANDLE]
frequency = ctypes.c_longlong()
kernel.QueryPerformanceFrequency(ctypes.byref(frequency))


def ticks_us():
    value = ctypes.c_longlong()
    kernel.QueryPerformanceCounter(ctypes.byref(value))
    return int(value.value * 1e6 / frequency.value)


def cases(suite):
    if suite == "extended":
        return [(scene, n, "render", 960, 640, 0) for scene, counts in {
            "rects": [1000, 10000], "rects_large": [10, 100], "lines_long": [10, 100],
            "blur": [1, 4], "image_native": [100, 1000], "image_scaled": [100, 1000],
            "list_lazy": [100000, 1000000],
        }.items() for n in counts]
    render = [("empty", 1, "render", w, h, 0) for w, h in [(640, 420), (960, 640), (1180, 760), (1600, 1000)]]
    for scene, sizes in {
        "primitives": [100, 1000, 5000, 10000], "rounded": [1000, 5000],
        "alpha": [1000, 5000], "shadows": [100, 1000],
        "text_ascii": [100, 500, 1000], "text_cjk": [100, 500, 1000],
        "text_unique": [100, 500, 512, 600, 1000, 2000], "text_dynamic": [100, 500, 1000],
        "list_naive": [1000, 10000, 100000], "list_virtual": [1000, 10000, 100000, 1000000],
        "textarea": [100, 1000, 20000, 100000], "controls": [10],
    }.items():
        render.extend((scene, n, "render", 960, 640, 0) for n in sizes)
    interactive = [("controls", 10, "idle", 960, 640, 0),
                   ("controls", 10, "same", 960, 640, 120),
                   ("controls", 10, "hover", 960, 640, 60),
                   ("controls", 10, "hover", 960, 640, 120),
                   ("controls", 10, "hover", 960, 640, 240),
                   ("controls", 10, "drag", 960, 640, 120),
                   ("controls", 10, "click", 960, 640, 20),
                   ("textarea", 20000, "focus", 960, 640, 0),
                   ("textarea", 20000, "type", 960, 640, 10),
                   ("list_virtual", 100000, "idle", 960, 640, 0),
                   ("list_virtual", 100000, "scroll", 960, 640, 60),
                   ("list_virtual", 1000000, "scroll", 960, 640, 120),
                   ("list_naive", 100000, "scroll", 960, 640, 60),
                   ("primitives", 1000, "animate", 960, 640, 0)]
    return render if suite == "render" else interactive if suite == "interaction" else render + interactive + cases("extended")


def memory(ps, handle):
    m = ps.memory_info()
    return {"rss_mib": m.rss / 1048576, "private_mib": m.private / 1048576,
            "peak_rss_mib": m.peak_wset / 1048576, "page_faults": m.num_page_faults,
            "handles": ps.num_handles(), "gdi": u.GetGuiResources(handle, 0),
            "user": u.GetGuiResources(handle, 1)}


def wait_file(path, proc, timeout=30):
    start = time.perf_counter()
    while not path.exists():
        if proc.poll() is not None:
            raise RuntimeError(f"fixture exited {proc.returncode}: {path.name}")
        if time.perf_counter() - start > timeout:
            raise TimeoutError(path.name)
        time.sleep(.01)


def sample(exe, directory, case, repetition, duration):
    scene, count, mode, width, height, hz = case
    key = f"{scene}-{count}-{mode}-{width}x{height}-{hz}hz-r{repetition}"
    output = directory / (key + ".json")
    # Refuse reused results/handshakes: a stale .start can include warmup in the
    # sample, and a stale .ready/.go can bypass synchronization entirely.
    occupied = [p for p in [output, directory / (key + ".log"),
                           *[Path(str(output) + suffix) for suffix in (".start", ".ready", ".go")]]
                if p.exists()]
    if occupied:
        raise FileExistsError(f"sample path already used; choose a fresh directory: {occupied[0]}")
    log = (directory / (key + ".log")).open("x", encoding="utf-8")
    proc = subprocess.Popen([str(exe), scene, str(count), mode, str(output), str(width), str(height)],
                            stdout=subprocess.DEVNULL, stderr=log, creationflags=0x08000000)
    handle = None
    try:
        hwnd = vr.find_window_by_pid(proc.pid)
        if not hwnd:
            raise RuntimeError("window did not appear")
        if mode == "render":
            # Slow warmup frames can delay cross-thread positioning messages. The fixture pumps
            # messages while awaiting .go after .ready, so position/visibility checks are reliable here.
            wait_file(Path(str(output) + ".ready"), proc, timeout=120)
        u.SetWindowPos(hwnd, wt.HWND(-1), 40, 40, 0, 0, 0x4051)
        u.SetForegroundWindow(hwnd)
        time.sleep(.2)
        rect, origin = wt.RECT(), wt.POINT()
        u.GetClientRect(hwnd, ctypes.byref(rect))
        u.ClientToScreen(hwnd, ctypes.byref(origin))
        scale = rect.right / width
        def lp(x, y):
            return (round(y * scale) << 16) | (round(x * scale) & 65535)
        def post(msg, wp=0, param=0):
            if not u.PostMessageW(hwnd, msg, wp, param):
                raise ctypes.WinError()
        def move(x, y):
            u.SetCursorPos(origin.x + round(x * scale), origin.y + round(y * scale))
        # Verify that screen presentation has a real visible region; never interpret occlusion as a speedup.
        visible = []
        blockers = []
        for x, y in [(.1, .1), (.5, .5), (.9, .9)]:
            point = wt.POINT(origin.x + round(rect.right * x), origin.y + round(rect.bottom * y))
            hit = u.WindowFromPoint(point)
            visible.append(hit == hwnd)
            title = ctypes.create_unicode_buffer(256)
            u.GetWindowTextW(hit, title, len(title))
            blockers.append([point.x, point.y, title.value, hit])
        if not all(visible):
            raise RuntimeError(f"benchmark window occluded or outside desktop: client={rect.right}x{rect.bottom}, origin={origin.x},{origin.y}, hits={blockers}")
        ps = psutil.Process(proc.pid)
        handle = kernel.OpenProcess(0x0400, False, proc.pid)
        if mode != "render":
            move(100, 58) if mode in ("same", "hover", "click") else move(450, 118) if mode == "drag" else move(400, 200)
            if mode == "scroll":
                # Wheel messages do not update the client's pointer position.
                # Seed WM_MOUSEMOVE before the sampling handshake so the real
                # scroll hit test has an in-viewport cursor.
                post(0x200, 0, lp(400, 200))
            if mode in ("focus", "type"):
                post(0x201, 1, lp(100, 100)); time.sleep(.04); post(0x202, 0, lp(100, 100))
            time.sleep(1.6)
            Path(str(output) + ".start").touch()
            post(0x8000 + 73)
        wait_file(Path(str(output) + ".ready"), proc)
        base = memory(ps, handle)
        samples = [base]
        c0 = ps.cpu_times()
        t0 = time.perf_counter()
        if mode == "render":
            Path(str(output) + ".go").touch()
            while not output.exists():
                samples.append(memory(ps, handle))
                if time.perf_counter() - t0 > 300:
                    raise TimeoutError("render sample exceeded 300 seconds")
                time.sleep(.05)
        else:
            if mode == "drag":
                post(0x201, 1, lp(450, 118))
            n = 0
            next_event, next_memory = t0, t0
            while time.perf_counter() - t0 < duration:
                now = time.perf_counter()
                if hz and now >= next_event:
                    # Latest marker -> next draw completion; coalesced markers are not individual input latencies.
                    if mode != "same": post(0x8000 + 74, 0, ticks_us())
                    if mode == "same": move(100 + 3 * math.sin(n), 58)
                    elif mode == "hover": move(100, 58 + (n % 8) * 48)
                    elif mode == "drag": move(300 + 320 * ((n % 100) / 99), 118)
                    elif mode == "click": post(0x201 if n % 2 == 0 else 0x202, n % 2 == 0, lp(100, 58))
                    elif mode == "scroll":
                        delta = -120 if (n // max(1, hz * 2)) % 2 == 0 else 120
                        screen_point = ((origin.y + round(200 * scale)) << 16) | ((origin.x + round(400 * scale)) & 65535)
                        post(0x20A, (delta & 65535) << 16, screen_point)
                    elif mode == "type":
                        if n % 2 == 0: post(0x102, ord("a"))
                        else: post(0x100, 8, 1); post(0x101, 8, 1)
                    n += 1
                    next_event += 1 / hz
                    if now - next_event > .1: next_event = now + 1 / hz
                if now >= next_memory:
                    samples.append(memory(ps, handle)); next_memory += .05
                time.sleep(.001)
            if mode == "drag": post(0x202, 0, lp(450, 118))
        t1, c1 = time.perf_counter(), ps.cpu_times()
        samples.append(memory(ps, handle))
        cpu = (c1.user + c1.system - c0.user - c0.system) / (t1 - t0) * 100
        if mode != "render":
            post(0x10)
        wait_file(output, proc)
        proc.wait(timeout=10)
        stats = json.loads(output.read_text(encoding="utf-8"))
        if mode == "render":
            cpu = stats["cpu_ms"] / stats["wall_ms"] * 100
        if proc.returncode:
            raise RuntimeError(f"fixture exited {proc.returncode}")
        row = {"scene": scene, "count": count, "mode": mode, "hz": hz, "repetition": repetition,
               "logical_size": [width, height], "client_px": [rect.right, rect.bottom],
               "cpu_one_core_pct": cpu, "cpu_machine_pct": cpu / psutil.cpu_count(),
               "sample_wall_s": stats["wall_ms"] / 1000 if mode == "render" else t1 - t0,
               "memory_start": base, "memory_end": samples[-1],
               "memory_max": {k: max(m[k] for m in samples) for k in base},
               "memory_samples": samples, "visible_points": visible, **stats}
        if mode != "render": row["input_events_sent"] = n
        row["interaction_effective"] = (stats["changes"] > 0 if mode in ("drag", "click", "type")
                                        else stats["scroll_max"] > stats["scroll_min"] if mode == "scroll"
                                        else None)
        output.write_text(json.dumps(row, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(f"{key}: CPU {cpu:.2f}% RSS {row['memory_max']['rss_mib']:.1f} MiB "
              f"draw {stats['draw']['mean_ms']:.3f} ms p95 {stats['draw']['p95_ms']:.3f} "
              f"frames {stats['frames']} changes {stats['changes']} scroll {stats['scroll_max']:.0f}", flush=True)
        return row
    finally:
        if handle: kernel.CloseHandle(handle)
        if proc.poll() is None: proc.kill(); proc.wait()
        log.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--out", type=Path, default=ROOT / "build" / "performance")
    parser.add_argument("--header", type=Path, help="source header used to build the fixture; defaults to sibling aino.hpp or repository header")
    parser.add_argument("--suite", choices=["all", "render", "interaction", "extended"], default="all")
    parser.add_argument("--only", help="comma separated scene names")
    parser.add_argument("--modes", help="comma separated modes")
    parser.add_argument("--counts", help="comma separated item counts")
    parser.add_argument("--repeat", type=int, default=3)
    parser.add_argument("--duration", type=float, default=6)
    args = parser.parse_args()
    if args.repeat < 1 or args.duration < 2:
        parser.error("repeat must be positive and duration at least two seconds")
    directory = args.out.resolve() / datetime.datetime.now().strftime("run-%Y%m%d-%H%M%S-%f")
    directory.mkdir(parents=True)
    selected = cases(args.suite)
    if args.only: selected = [c for c in selected if c[0] in args.only.split(",")]
    if args.modes: selected = [c for c in selected if c[2] in args.modes.split(",")]
    if args.counts: selected = [c for c in selected if c[1] in [int(n) for n in args.counts.split(",")]]
    if not selected: parser.error("no selected cases")
    result = {"source_commit": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
              "logical_processors": psutil.cpu_count(), "physical_cores": psutil.cpu_count(logical=False),
              "ram_bytes": psutil.virtual_memory().total, "date": datetime.datetime.now().isoformat(),
              "psutil_version": psutil.__version__, "rows": [], "errors": []}
    header = args.header or (args.exe.parent / "aino.hpp" if (args.exe.parent / "aino.hpp").exists() else ROOT / "aino.hpp")
    result["header_sha256"] = hashlib.sha256(header.read_bytes()).hexdigest()
    result["exe_sha256"] = hashlib.sha256(args.exe.read_bytes()).hexdigest()
    saved = wt.POINT()
    u.GetCursorPos(ctypes.byref(saved))
    try:
        for repetition in range(1, args.repeat + 1):
            # Rotate order each repetition to reduce systematic thermal/order bias; retain every sample.
            order = selected[repetition - 1:] + selected[:repetition - 1]
            for case in order:
                try: result["rows"].append(sample(args.exe.resolve(), directory, case, repetition, args.duration))
                except Exception as e:
                    result["errors"].append({"case": case, "repetition": repetition, "error": str(e)})
                    print("ERROR", case, str(e), flush=True)
                (directory / "results.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    finally:
        u.SetCursorPos(saved.x, saved.y)
    print("Results:", directory, flush=True)
    return 1 if result["errors"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
