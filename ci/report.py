#!/usr/bin/env python3
"""Reads the JSON files in a directory; writes a Markdown summary to stdout and report.json there."""
import json
import os
import sys

ENGINES = ("lemus", "mz101")
ARCHES = ("arm64", "x86_64")


def load(path):
    try:
        with open(path) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def table(head, rows):
    print("| " + " | ".join(head) + " |")
    print("|" + "---|" * len(head))
    for row in rows:
        print("| " + " | ".join(str(c) for c in row) + " |")
    print()


def main():
    out = sys.argv[1]
    here = os.path.dirname(os.path.abspath(__file__))
    devices = load(os.path.join(here, "devices.json"))
    bench = {(a, e): load(os.path.join(out, f"bench-{a}-{e}.json")) for a in ARCHES for e in ENGINES}
    check = {(a, e): load(os.path.join(out, f"check-{a}-{e}.json")) for a in ARCHES for e in ENGINES}
    sound = {e: load(os.path.join(out, f"sound-arm64-{e}.json")) for e in ENGINES}
    report = {"devices": devices, "bench": {}, "ratio": [], "estimate": [], "check": {}, "sound": []}

    rows = {}
    for (a, e), data in bench.items():
        if data:
            report["bench"][f"{a}-{e}"] = data
            for r in data["rows"]:
                rows[(a, e, r["name"], r["voices"])] = r
    deadline = 1e6 * 256 / 48000

    print("# MONO: lemus (present) and Mz101\n")
    print("Deadline: 256 frames at 48 kHz = 5333 us. n = timed blocks. lemus runs 2x oversampled, Mz101 4x.\n")
    missing = [f"{a}-{e}" for (a, e), d in bench.items() if not d]
    if missing:
        print(f"**No timing for: {', '.join(missing)}.**\n")

    print("## Time per block, default patch (measured)\n")
    table(["arch", "engine", "voices", "n", "runs", "mean us", "sd us", "run means us", "p99 us", "worst us"],
          [[a, e, v, r["n"], r["runs"], f"{r['mean_us']:.1f}", f"{r['sd_us']:.1f}",
            f"{r['run_mean_min_us']:.1f} to {r['run_mean_max_us']:.1f}", f"{r['p99_us']:.1f}", f"{r['worst_us']:.1f}"]
           for (a, e, name, v), r in rows.items() if name == "default"])

    print("## Ratio lemus / Mz101, mean time (measured)\n")
    ratio = []
    for (a, e, name, v), r in rows.items():
        other = rows.get((a, "mz101", name, v))
        if e == "lemus" and other and other["mean_us"] > 0:
            value = r["mean_us"] / other["mean_us"]
            report["ratio"].append({"arch": a, "patch": name, "voices": v, "ratio": value})
            ratio.append([a, name, v, f"{value:.2f}"])
    table(["arch", "patch", "voices", "ratio"], ratio)

    print("## Estimate on devices (inferred: arm64 VM time x an ASSUMED factor), percent of the deadline\n")
    est = []
    for (a, e, name, v), r in rows.items():
        if a != "arm64" or name != "default":
            continue
        for d in devices["devices"]:
            p = {k: 100 * r[k + "_us"] * d["time_factor"] / deadline for k in ("mean", "p99", "worst")}
            report["estimate"].append({"engine": e, "voices": v, "device": d["id"], **p})
            est.append([e, v, d["name"], f"{p['mean']:.1f}", f"{p['p99']:.1f}", f"{p['worst']:.1f}"])
    table(["engine", "voices", "device", "mean %", "p99 %", "worst %"], est)

    t = devices["target"]
    print(f"**Target: {t['voices']} voices <= {t['mean_pct']:.0f} % on the {t['device']} estimate (mean).**\n")
    for x in report["estimate"]:
        if x["device"] == t["device"] and x["voices"] == t["voices"]:
            met = "met" if x["mean"] <= t["mean_pct"] else "NOT met"
            print(f"- {x['engine']}: {x['mean']:.1f} %, {met}")
    print()

    print("## 8 voices, each typical patch (measured, 1 run)\n")
    patches = [[a, e, name, r["n"], f"{r['mean_us']:.1f}", f"{r['sd_us']:.1f}", f"{r['worst_us']:.1f}"]
               for (a, e, name, v), r in rows.items() if name != "default"]
    table(["arch", "engine", "patch", "n", "mean us", "sd us", "worst us"], patches)

    print("## Checks over the parameter extremes\n")
    checks = []
    for (a, e), c in check.items():
        if not c:
            checks.append([a, e, "NOT RUN", "", "", "", ""])
            continue
        report["check"][f"{a}-{e}"] = c
        checks.append([a, e, "pass" if c["pass"] else "FAIL", c["cases"],
                       f"{c['alloc_lock_wait_calls']} {c['first_call']}",
                       f"{c['nonfinite_samples']} {c['first_nonfinite_case']}",
                       f"{c['max_abs']:.3f}, {'yes' if c['reset_repeats'] else 'no'}"])
    table(["arch", "engine", "result", "cases", "alloc/lock/wait calls", "non-finite samples",
           "max abs sample, same after reset"], checks)

    print("## Sound (measured on arm64). The models differ by design. -1: not reached. 0 Hz: no period.\n")
    values = {e: {r["name"]: r for r in d["rows"]} for e, d in sound.items() if d}
    names = []
    for d in values.values():
        names += [n for n in d if n not in names]
    lines = []
    for n in names:
        a = values.get("lemus", {}).get(n)
        b = values.get("mz101", {}).get(n)
        unit = (a or b)["unit"]
        report["sound"].append({"name": n, "unit": unit, "lemus": a and a["value"], "mz101": b and b["value"]})
        diff = f"{b['value'] - a['value']:+.3f}" if a and b else ""
        lines.append([n, unit, f"{a['value']:.3f}" if a else "", f"{b['value']:.3f}" if b else "", diff])
    table(["measure", "unit", "lemus", "Mz101", "Mz101 - lemus"], lines)

    with open(os.path.join(out, "report.json"), "w") as f:
        json.dump(report, f, indent=1)


main()
