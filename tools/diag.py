#!/usr/bin/env python3
# DragonBreath heater diagnostic logger.
#
# Run this on any machine on the same network as the DragonBreath while a print /
# heat cycle is running. It samples the device at 2 Hz over the read-only API v3 and
# logs chamber + PTC-element temperature, the SSR output state, the mode, and any
# fault (with its code), while tracking the running peak element temperature. It
# both prints live and writes a CSV you can send back for analysis.
#
# It is READ-ONLY — it never commands the heater, so it is safe to run at any time.
#
# Usage:
#   python3 tools/diag.py                       # uses http://dragonbreath.local
#   python3 tools/diag.py 10.0.0.42             # explicit IP/hostname
#   python3 tools/diag.py dragonbreath.local mytoken   # if reads need the control token
#
# Stop with Ctrl-C. Output CSV: dragonbreath_diag.csv in the current directory.
#
# What the columns mean:
#   ptc_c        PTC heater-element temperature (the one the 105 C cutoff watches)
#   chamber_c    chamber air temperature (the set-point sensor); empty if no valid value
#   out          1 = SSR energized this sample, 0 = off
#   mode         off / heat / auto / dry  (a fault forces mode=off)
#   fault        1 = a safety fault is latched (see reason), 0 = healthy
#   reason       safety.code of API v3 (for example ptc_overtemp), empty if none
#   peak_c       running maximum ptc_c since the log started
import json
import sys
import time
import urllib.request

CSV = "dragonbreath_diag.csv"


def get(base, token, path):
    req = urllib.request.Request(base + path)
    req.add_header("X-DragonBreath-Auth", token)
    with urllib.request.urlopen(req, timeout=4) as r:
        return json.load(r)


def temp(sensor):
    """The temperature of a v3 sensor, or None: v3 sends null if the value is not valid."""
    t = sensor.get("temperature_c")
    return t if sensor.get("status") == "ok" and isinstance(t, (int, float)) else None


def fmt(t, width):
    return f"{t:{width}.1f}" if t is not None else f"{'--':>{width}}"


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    host = argv[0] if argv else "dragonbreath.local"
    token = argv[1] if len(argv) > 1 else "web"   # control-token value, or "web" if none set
    base = host if host.startswith("http") else "http://" + host
    try:
        info = get(base, token, "/api/v3/info")
        print(f"# device={info.get('device_id')} fw={info.get('firmware')} rref_kohm={info.get('rref_kohm')}")
    except Exception as e:  # noqa: BLE001 - any error: print the hint and stop
        print(f"# could not reach {base}/api/v3/info : {e}")
        print("# check the host/IP (and token if you set one) and that you're on the same network.")
        return
    t0 = time.time()
    peak = 0.0
    last_fault = False
    with open(CSV, "w") as f:
        f.write("t_s,chamber_c,ptc_c,ptc_status,out,mode,fault,reason,peak_c\n")
    print(" t(s) chamber  ptc(elem) out    mode      peak   note", flush=True)
    try:
        while True:
            try:
                s = get(base, token, "/api/v3/state")
            except Exception as e:  # noqa: BLE001 - a lost sample: try again
                print(f"  err {e}", flush=True)
                time.sleep(1)
                continue
            ch, pt = temp(s["sensors"]["chamber"]), temp(s["sensors"]["ptc"])
            pt_status = s["sensors"]["ptc"]["status"]
            o, m, saf = s["heater"]["output"], s["mode"], s.get("safety", {})
            faulted = bool(saf.get("fault_latched"))
            code = saf.get("code") if faulted else ""
            if pt is not None and pt > peak:
                peak = pt
            note = ""
            if pt is not None and pt >= 100:
                note += "BAND "
            if faulted and not last_fault:
                note += f"*** FAULT {code} ***"
            last_fault = faulted
            t = time.time() - t0
            print(f" {t:4.0f} {fmt(ch, 6)} {fmt(pt, 8)}  {o!s:5} {m:8} {peak:5.1f}  {note}", flush=True)
            with open(CSV, "a") as f:
                f.write(f"{t:.1f},{'' if ch is None else f'{ch:.1f}'},{'' if pt is None else f'{pt:.1f}'},"
                        f"{pt_status},{int(bool(o))},{m},{int(faulted)},{code},{peak:.1f}\n")
            time.sleep(0.5)
    except KeyboardInterrupt:
        print("\n# stopped. CSV written to", CSV)


if __name__ == "__main__":
    main()
