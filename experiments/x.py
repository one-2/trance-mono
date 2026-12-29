#!/usr/bin/env python3
"""Trial variants of the lemus engine: make them, build them, time them, compare their sound.

The engine in src/ is not changed. Each variant is a copy of src/ with exact text replacements.
A replacement that does not match its count fails that variant, so a variant cannot silently be the base.

    x.py gen OUT
    x.py build OUT SET [--cmake ARG ...]     SET: time, sound, stats
    x.py time BIN_DIR OUT.json [--rounds N]
    x.py sound OUT
    x.py stats OUT
    x.py time-report OUT.json
"""
import json
import math
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

SAFE = "-fno-math-errno -fno-trapping-math"
CONTRACT = SAFE + " -ffp-contract=fast"
ASSOC = CONTRACT + " -fassociative-math -freciprocal-math -fno-signed-zeros"
LIBM = ("exp", "expm1", "log", "log1p", "tanh", "cbrt")
HOT = ("vcf_ir3109.cpp", "filter.cpp", "env_gen.cpp", "vca_ba662.cpp", "osc_circuit.cpp")


def sub(path, old, new, count=1):
    with open(path, encoding="utf-8") as f:
        text = f.read()
    found = text.count(old)
    if found != count:
        raise ValueError(f"{os.path.basename(path)}: {old!r} found {found} times, expected {count}")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text.replace(old, new))


def include(path, header):
    with open(path, encoding="utf-8") as f:
        text = f.read()
    at = text.index("#include")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text[:at] + f'#include "{header}"\n' + text[at:])


# --- source patches -----------------------------------------------------------------------------

def p_fastmath(d):
    """libm calls in the engine -> inline series (xfastmath.h), double precision."""
    for name in HOT:
        path = os.path.join(d, "sh101", name)
        with open(path, encoding="utf-8") as f:
            text = f.read()
        hits = 0
        for fn in LIBM:
            hits += text.count(f"std::{fn}(")
            text = text.replace(f"std::{fn}(", f"fm::{fn}(")
        if not hits:
            raise ValueError(f"{name}: no libm call found")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        include(path, "xfastmath.h")


def p_pade(d):
    """The prewarp's tan(x)/x -> a Pade [5/4] approximant (relative error up to 2.1e-5 for x up to 1.4, computed)."""
    sub(os.path.join(d, "sh101", "vcf_ir3109.cpp"),
        "pw[i] = wT2 > 1e-6 ? std::tan(std::min(wT2, 1.4)) / std::min(wT2, 1.4) : 1.0;",
        "{ const double a_ = std::min(wT2, 1.4), q_ = a_ * a_;\n"
        "\t\t\t\t\tpw[i] = (945 - 105 * q_ + q_ * q_) / (945 - 420 * q_ + 15 * q_ * q_); }")


def p_hold8(d):
    """The I_ABC coefficients of the VCF at most every 8th internal sample (12 kHz at 96 kHz)."""
    cpp = os.path.join(d, "sh101", "vcf_ir3109.cpp")
    sub(cpp, "if (iAbc != m_kIabc) {", "if (m_kIabc < 0 || (iAbc != m_kIabc && (++m_hold & 7u) == 0)) {")
    sub(cpp, "m_v45 = m_v52 = m_v53 = m_v3 = 0;", "m_v45 = m_v52 = m_v53 = m_v3 = 0;\n\tm_kIabc = -1;\n\tm_hold = 0;")
    sub(os.path.join(d, "sh101", "vcf_ir3109.h"), "int m_iters = 0;", "int m_iters = 0;\n\tunsigned m_hold = 0;")


def p_cache(d):
    """Work that repeats or that no output reads: the bender board, the portamento, the unused noise, the mixer."""
    s = os.path.join(d, "sh101")
    cpp = os.path.join(s, "osc_circuit.cpp")
    hdr = os.path.join(s, "osc_circuit.h")
    # Bender: with no tail current only IC3a moves. Same operations in the same order: same bits.
    sub(cpp, "\t// TR2's left base sees the triangle",
        "\tif (o.tail == 0 && m_xValid) {\n"
        "\t\tOut c = m_xOut;\n"
        "\t\tconst double i = into(vcoModIn, kVref, kR1) + m_xLfo + m_xVco;\n"
        "\t\tc.ic3a = opampClamp(kVref - kR3 * i, 0, kV14);\n"
        "\t\treturn c;\n"
        "\t}\n"
        "\t// TR2's left base sees the triangle")
    sub(cpp, "o.ic3a = opampClamp(kVref - kR3 * i, 0, kV14);\n",
        "o.ic3a = opampClamp(kVref - kR3 * i, 0, kV14);\n"
        "\tm_xValid = o.tail == 0;\n"
        "\tm_xOut = o;\n"
        "\tm_xLfo = into(lfo, kVref, kR2);\n"
        "\tm_xVco = into(vco, kVref, kR4);\n")
    sub(cpp, "void Bender::reset() { m_v9 = 0; }", "void Bender::reset() { m_v9 = 0; m_xValid = false; }")
    sub(cpp, "m_kLfo = taperA(c.lfoModDepth);", "m_kLfo = taperA(c.lfoModDepth);\n\tm_xValid = false;")
    sub(hdr, "double m_vr3 = 0;       // LFO MOD OFFSET trim",
        "bool m_xValid = false;\n\tOut m_xOut;\n\tdouble m_xLfo = 0, m_xVco = 0;\n\tdouble m_vr3 = 0;       // LFO MOD OFFSET trim")
    # Portamento Off and settled: nothing left to integrate.
    sub(cpp, "double Portamento::tick(double kcv, bool gate, bool portaOff)\n{\n",
        "double Portamento::tick(double kcv, bool gate, bool portaOff)\n{\n"
        "\tif (m_mode == PortaMode::Off && m_v == kcv)\n\t\treturn m_v;\n")
    # The noise generator only when the mixer or the modulator reads it.
    osc = os.path.join(s, "osc.cpp")
    sub(osc, "const double noise = s.noise.tick();\n\tconst double modNoise = s.modNoise(noise);",
        "const bool used = s.gNoise != 0 || s.c.lfoWave == LfoWave::Noise;\n"
        "\tconst double noise = used ? s.noise.tick() : kVref;\n"
        "\tconst double modNoise = used ? s.modNoise(noise) : kVref;")
    # The mixer's conductances: one division per source only when a resistance changes.
    flt = os.path.join(s, "filter.cpp")
    sub(flt, "\tvoid applyCalibration()\n",
        "\tdouble xOhms[4] = {0, 0, 0, 0}, xInv[4] = {0, 0, 0, 0};\n\n\tvoid applyCalibration()\n")
    sub(flt, "\tfor (const auto &src : osc.mix) {\n\t\tif (src.ohms <= 0)\n\t\t\tcontinue;\n\t\tg += 1 / src.ohms;\n"
             "\t\tgv += src.volts / src.ohms;\n\t}\n",
        "\tfor (int k = 0; k < 4; ++k) {\n\t\tconst auto &src = osc.mix[k];\n\t\tif (src.ohms <= 0)\n\t\t\tcontinue;\n"
        "\t\tif (src.ohms != s.xOhms[k]) {\n\t\t\ts.xOhms[k] = src.ohms;\n\t\t\ts.xInv[k] = 1 / src.ohms;\n\t\t}\n"
        "\t\tg += s.xInv[k];\n\t\tgv += src.volts * s.xInv[k];\n\t}\n")


def p_float(d):
    """The VCF and its Newton in single precision. The rest of the engine stays double."""
    helpers = (
        "#include <type_traits>\n"
        "namespace {\n"
        "template <class A, class B> using xT = std::conditional_t<std::is_integral<A>::value && "
        "std::is_integral<B>::value, int, float>;\n"
        "template <class A, class B> inline xT<A, B> xmax(A a, B b) { using R = xT<A, B>; return R(a) < R(b) ? R(b) : R(a); }\n"
        "template <class A, class B> inline xT<A, B> xmin(A a, B b) { using R = xT<A, B>; return R(b) < R(a) ? R(b) : R(a); }\n"
        "template <class V, class L, class H> inline float xclamp(V v, L lo, H hi)\n"
        "{ return xmin(xmax(float(v), float(lo)), float(hi)); }\n"
        "} // namespace\n"
    )
    cpp = os.path.join(d, "sh101", "vcf_ir3109.cpp")
    hdr = os.path.join(d, "sh101", "vcf_ir3109.h")
    sub(cpp, "big < 1e-7 ||", "big < 2e-6 ||")  # float cannot resolve 0.1 uV at 3 V
    for path in (cpp, hdr):
        with open(path, encoding="utf-8") as f:
            text = f.read()
        text = re.sub(r"\bdouble\b", "float", text)
        if path == cpp:
            for fn in ("max", "min", "clamp"):
                text = text.replace(f"std::{fn}(", f"x{fn}(")
            text = text.replace("namespace sh101 {\n", helpers + "namespace sh101 {\n", 1)
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)


def p_iter(n):
    def patch(d):
        cpp = os.path.join(d, "sh101", "vcf_ir3109.cpp")
        sub(cpp, "for (; it < 32; ++it) {", f"for (; it < {n}; ++it) {{")
        sub(cpp, "tq[4], dx[6];", "tq[4], dx[6] = {};")
        sub(cpp, "\tm_iters = it + 1;\n", "\tconverged = true; // accept after the cap\n\tm_iters = it + 1;\n")
    patch.__doc__ = f"At most {n} Newton iteration(s) per sample, no retry."
    return patch


def p_os(stages):
    def patch(d):
        sub(os.path.join(d, "sh101", "voice.cpp"), "m->dec.setStages(hostRate < 60e3 ? 1 : 0);",
            f"m->dec.setStages({stages});")
    patch.__doc__ = f"{1 << stages}x oversampling."
    return patch


def p_stats(d):
    """Counters in the solvers."""
    s = os.path.join(d, "sh101")
    cpp = os.path.join(s, "vcf_ir3109.cpp")
    sub(cpp, "\tm_iters = it + 1;\n", "\tm_iters = it + 1;\n\t++xstats().solves;\n\t++xstats().hist[m_iters > 33 ? 33 : m_iters];\n")
    sub(cpp, "m_kIabc = iAbc;\n", "m_kIabc = iAbc;\n\t\t++xstats().coefs;\n")
    sub(cpp, "++m_stats.retried;", "++m_stats.retried;\n\t++xstats().retried;")
    sub(cpp, "\t\t++m_stats.failures;\n", "\t{ ++m_stats.failures; ++xstats().failures; }\n")
    sub(cpp, "solveSample(std::max(iAbc, 0.0), aEff, mixVolts, gmix);",
        "++xstats().samples;\n\tsolveSample(std::max(iAbc, 0.0), aEff, mixVolts, gmix);")
    sub(cpp, "otaOut(th, x[i], g, gt, gx);", "otaOut(th, x[i], g, gt, gx);\n\t\t\t\t++xstats().knee;")
    vca = os.path.join(s, "vca_ba662.cpp")
    sub(vca, "for (int k = 0; k < 20; ++k) {", "for (int k = 0; k < 20; ++k) {\n\t\t++xstats().vcaIters;")
    sub(vca, "\t++m_stats.solves;\n", "\t++m_stats.solves;\n\t++xstats().vcaSolves;\n")
    for path in (cpp, vca):
        include(path, "xstats.h")


SOURCES = {
    "base": [],
    "fastmath": [p_fastmath],
    "pade": [p_pade],
    "hold8": [p_hold8],
    "cache": [p_cache],
    "float": [p_float],
    "iter1": [p_iter(1)],
    "iter2": [p_iter(2)],
    "os1": [p_os(0)],
    "os4": [p_os(2)],
    "stack": [p_cache, p_pade, p_fastmath],
    "stats-os2": [p_stats],
    "stats-os1": [p_stats, p_os(0)],
    "stats-os4": [p_stats, p_os(2)],
}

# name -> (source, compiler flags, link-time optimisation)
VARIANTS = {
    "base": ("base", "", False),
    "f-safe": ("base", SAFE, False),
    "f-contract": ("base", CONTRACT, False),
    "f-assoc": ("base", ASSOC, False),
    "f-fast-finite": ("base", "-ffast-math -fno-finite-math-only", False),
    "f-fast": ("base", "-ffast-math", False),
    "f-lto": ("base", "", True),
    "cache": ("cache", "", False),
    "pade": ("pade", "", False),
    "fastmath": ("fastmath", "", False),
    "float": ("float", "", False),
    "hold8": ("hold8", "", False),
    "iter1": ("iter1", "", False),
    "iter2": ("iter2", "", False),
    "os1": ("os1", "", False),
    "os4": ("os4", "", False),
    "stack": ("stack", CONTRACT, True),
}
SETS = {
    "time": list(VARIANTS),
    "sound": ["base", "f-assoc", "f-fast", "cache", "pade", "fastmath", "float", "hold8", "iter1", "iter2", "os1",
              "os4", "stack"],
    "stats": ["stats-os2", "stats-os1", "stats-os4"],
}


def gen(out):
    bad = {}
    for name, patches in SOURCES.items():
        d = os.path.join(out, "src", name)
        shutil.rmtree(d, ignore_errors=True)
        shutil.copytree(os.path.join(ROOT, "src"), d, ignore=shutil.ignore_patterns("mz101"))
        for header in ("xfastmath.h", "xstats.h"):
            shutil.copy(os.path.join(HERE, header), os.path.join(d, "sh101", header))
        try:
            for patch in patches:
                patch(d)
        except ValueError as e:
            bad[name] = str(e)
            shutil.rmtree(d)
            print(f"PATCH FAILED {name}: {e}")
    with open(os.path.join(out, "patch-failures.json"), "w") as f:
        json.dump(bad, f)
    return 1 if bad else 0


def build(out, which, cmake_args):
    bins = os.path.join(out, "bin")
    failed = []
    for name in SETS[which]:
        source, flags, lto = (name, "", False) if which == "stats" else VARIANTS[name]
        src = os.path.join(out, "src", source)
        if not os.path.isdir(src):
            failed.append(name)
            continue
        b = os.path.join(out, "build", name)
        conf = ["cmake", "-S", HERE, "-B", b, f"-DSRC_DIR={os.path.abspath(src)}", f"-DXFLAGS={flags}",
                f"-DCMAKE_INTERPROCEDURAL_OPTIMIZATION={'ON' if lto else 'OFF'}"] + cmake_args
        if which == "stats":
            conf.append("-DXSTATS=ON")
        if which == "sound":
            conf.append("-DXCHECK=ON")
        targets = {"time": ["xbench"], "sound": ["xrender", "xcheck"], "stats": ["xstats"]}[which]
        steps = [conf, ["cmake", "--build", b, "-j", str(os.cpu_count() or 4), "--target"] + targets]
        for cmd in steps:
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode:
                print(f"BUILD FAILED {name}\n" + "\n".join((r.stdout + r.stderr).splitlines()[-30:]))
                failed.append(name)
                break
        else:
            os.makedirs(os.path.join(bins, name), exist_ok=True)
            for t in targets:
                shutil.copy(os.path.join(b, t), os.path.join(bins, name, t))
            print(f"built {name}")
    with open(os.path.join(out, f"build-failures-{which}.txt"), "w") as f:
        f.write("\n".join(failed))
    return 1 if failed else 0


def time_all(bins, out, rounds):
    names = [n for n in VARIANTS if os.path.isfile(os.path.join(bins, n, "xbench"))]
    rows = {}
    rc = 0
    for r in range(rounds):
        # Every variant once per round, in turn: a slow stretch of the machine reaches them all.
        for name in names:
            exe = os.path.join(bins, name, "xbench")
            os.chmod(exe, 0o755)
            p = subprocess.run([exe, "--seconds", "2"], capture_output=True, text=True, timeout=300)
            if p.returncode:
                print(f"{name}: exit {p.returncode}")
                rc = 1
            for line in p.stdout.split("\n"):
                f = line.split()
                if len(f) != 5:
                    continue
                rows.setdefault(name, {}).setdefault(f[0], []).append(
                    {"mean_us": float(f[1]), "sd_us": float(f[2]), "n": int(f[3]), "rms": float(f[4])})
        print(f"round {r + 1} of {rounds} done", flush=True)
        with open(out, "w") as fh:
            json.dump(rows, fh, indent=1)
    return rc


def time_report(path):
    with open(path) as f:
        rows = json.load(f)
    base = rows["base"]
    patches = list(base)
    mean = lambda runs: sum(x["mean_us"] for x in runs) / len(runs)
    print("8 voices, us per 256-frame block at 48 kHz (deadline 5333 us). Mean of the runs, then min..max of the runs.\n")
    print("| variant | " + " | ".join(patches) + " | speed-up vs base, geometric mean (min..max over patches) | "
          "default on A16 estimate, % (ASSUMED factor 2.163) |")
    print("|---|" + "---|" * (len(patches) + 2))
    for name, data in rows.items():
        cells, ratios = [], []
        for p in patches:
            runs = data.get(p)
            if not runs:
                cells.append("-")
                continue
            values = [x["mean_us"] for x in runs]
            cells.append(f"{mean(runs):.0f} ({min(values):.0f}..{max(values):.0f})")
            ratios.append(mean(base[p]) / mean(runs))
        g = math.exp(sum(map(math.log, ratios)) / len(ratios))
        a16 = 100 * mean(data["default"]) * 2.163 / (1e6 * 256 / 48000) if "default" in data else float("nan")
        print(f"| {name} | " + " | ".join(cells) + f" | {g:.3f} ({min(ratios):.2f}..{max(ratios):.2f}) | {a16:.1f} |")
    one = base["default"][0]
    print(f"\nRuns per cell: {len(base['default'])}. Blocks per run: {one['n']}.")


def sound(out):
    bins, wav = os.path.join(out, "bin"), os.path.join(out, "wav")
    names = [n for n in SETS["sound"] if os.path.isfile(os.path.join(bins, n, "xrender"))]
    rc = 0
    for name in names:
        os.makedirs(os.path.join(wav, name), exist_ok=True)
        rc |= subprocess.run([os.path.join(bins, name, "xrender"), "render", os.path.join(wav, name)]).returncode
    tool = os.path.join(bins, "base", "xrender")
    for ref in ("base", "os4"):
        print(f"\n## Sound against `{ref}`" + (" (the present engine)" if ref == "base" else " (4x, as upstream lemus)"))
        print("\n| variant | phrase | level diff dB | residual dB | lag | spectrum mean diff dB | third-octave max diff dB |")
        print("|---|---|---|---|---|---|---|")
        for name in names:
            if name == ref:
                continue
            p = subprocess.run([tool, "compare", os.path.join(wav, ref), os.path.join(wav, name)],
                               capture_output=True, text=True)
            rc |= p.returncode
            for line in p.stdout.split("\n"):
                f = line.split()
                if f:
                    print(f"| {name} | " + " | ".join(f) + " |")
    print("\n## Checks (ci/check.cpp: 1135 cases, non-finite output, allocation, locks)\n")
    print("| variant | exit | result |")
    print("|---|---|---|")
    for name in names:
        p = subprocess.run([os.path.join(bins, name, "xcheck")], capture_output=True, text=True, timeout=300)
        print(f"| {name} | {p.returncode} | {p.stderr.strip().splitlines()[-1] if p.stderr.strip() else ''} |")
        rc |= p.returncode if name == "base" else 0
    return rc


def stats(out):
    for name in SETS["stats"]:
        exe = os.path.join(out, "bin", name, "xstats")
        print(f"\n## Solver counts, {name[-3:]} (1 voice, 4 s held + 1 s released, 48 kHz host)\n", flush=True)
        if os.path.isfile(exe):
            subprocess.run([exe], check=False)
        else:
            print("not built")
    return 0


def main(a):
    if len(a) >= 2 and a[0] == "gen":
        os.makedirs(a[1], exist_ok=True)
        return gen(a[1])
    if len(a) >= 3 and a[0] == "build":
        rest = a[3:]
        if rest and rest[0] == "--cmake":
            rest = rest[1:]
        return build(a[1], a[2], rest)
    if len(a) >= 3 and a[0] == "time":
        return time_all(a[1], a[2], int(a[4]) if len(a) > 4 and a[3] == "--rounds" else 3)
    if len(a) == 2 and a[0] == "time-report":
        time_report(a[1])
        return 0
    if len(a) == 2 and a[0] == "sound":
        return sound(a[1])
    if len(a) == 2 and a[0] == "stats":
        return stats(a[1])
    print(__doc__)
    return 64


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
