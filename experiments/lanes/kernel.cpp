// Trial only: what do SIMD lanes gain on the VCF's Newton kernel? GPL-3.0-or-later.
//
// The kernel is a copy of the equations in Ir3109Vcf::solve() (AGPL-3.0, src/sh101/vcf_ir3109.cpp)
// for the normal case: four OTA stages with their buffers, the diode node and TR27, trapezoidal,
// a fixed 2 Newton iterations. It leaves out the rail knees, the step limits and the retries, so its
// absolute time is NOT the engine's. Only the ratios between the forms mean anything.
// Licence of this file: AGPL-3.0, as the code it copies.
//
// Forms: 8 notes as double, float, double x2 and float x4 vectors (GCC/Clang vector extensions), and
// double with libm (the engine's calls). Prints ns per note per sample and the largest output
// difference against the double scalar form.
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

typedef double D2 __attribute__((vector_size(16)));
typedef long long L2 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));

// --- the few operations that differ by type -----------------------------------------------------

template <class V> struct T;

template <> struct T<double> {
    static constexpr int W = 1;
    static double set(double x) { return x; }
    static double get(double v, int) { return v; }
    static void put(double &v, int, double x) { v = x; }
    static double gt(double a, double b, double x, double y) { return a > b ? x : y; }
    static double sqrt(double v) { return std::sqrt(v); }
    static double pow2n(double n)
    {
        const uint64_t u = uint64_t((long long)n + 1023) << 52;
        double d;
        std::memcpy(&d, &u, sizeof d);
        return d;
    }
    static double trunc(double v) { return double((long long)v); }
};
template <> struct T<float> {
    static constexpr int W = 1;
    static float set(double x) { return float(x); }
    static float get(float v, int) { return v; }
    static void put(float &v, int, double x) { v = float(x); }
    static float gt(float a, float b, float x, float y) { return a > b ? x : y; }
    static float sqrt(float v) { return std::sqrt(v); }
    static float pow2n(float n)
    {
        const uint32_t u = uint32_t((int)n + 127) << 23;
        float d;
        std::memcpy(&d, &u, sizeof d);
        return d;
    }
    static float trunc(float v) { return float((int)v); }
};
template <> struct T<D2> {
    static constexpr int W = 2;
    static D2 set(double x) { D2 v = {x, x}; return v; }
    static double get(D2 v, int i) { return v[i]; }
    static void put(D2 &v, int i, double x) { v[i] = x; }
    static D2 gt(D2 a, D2 b, D2 x, D2 y)
    {
        const L2 m = (L2)(a > b);
        return (D2)((m & (L2)x) | (~m & (L2)y));
    }
    static D2 sqrt(D2 v)
    {
#if defined(__aarch64__)
        return (D2)vsqrtq_f64((float64x2_t)v);
#elif defined(__SSE2__)
        return (D2)_mm_sqrt_pd((__m128d)v);
#else
        D2 r = {std::sqrt(v[0]), std::sqrt(v[1])};
        return r;
#endif
    }
    static D2 pow2n(D2 n)
    {
        const L2 k = __builtin_convertvector(n, L2);
        const L2 bias = {1023, 1023};
        return (D2)((k + bias) << 52);
    }
    static D2 trunc(D2 v) { return __builtin_convertvector(__builtin_convertvector(v, L2), D2); }
};
template <> struct T<F4> {
    static constexpr int W = 4;
    static F4 set(double x) { const float f = float(x); F4 v = {f, f, f, f}; return v; }
    static double get(F4 v, int i) { return v[i]; }
    static void put(F4 &v, int i, double x) { v[i] = float(x); }
    static F4 gt(F4 a, F4 b, F4 x, F4 y)
    {
        const I4 m = (I4)(a > b);
        return (F4)((m & (I4)x) | (~m & (I4)y));
    }
    static F4 sqrt(F4 v)
    {
#if defined(__aarch64__)
        return (F4)vsqrtq_f32((float32x4_t)v);
#elif defined(__SSE2__)
        return (F4)_mm_sqrt_ps((__m128)v);
#else
        F4 r = {std::sqrt(v[0]), std::sqrt(v[1]), std::sqrt(v[2]), std::sqrt(v[3])};
        return r;
#endif
    }
    static F4 pow2n(F4 n)
    {
        const I4 k = __builtin_convertvector(n, I4);
        const I4 bias = {127, 127, 127, 127};
        return (F4)((k + bias) << 23);
    }
    static F4 trunc(F4 v) { return __builtin_convertvector(__builtin_convertvector(v, I4), F4); }
};

template <class V> inline V vmax(V a, V b) { return T<V>::gt(a, b, a, b); }
template <class V> inline V vmin(V a, V b) { return T<V>::gt(a, b, b, a); }
template <class V> inline V vabs(V a) { return vmax(a, T<V>::set(0) - a); }

// e^x - 1 by range reduction and a series; the same code for every width.
template <class V> inline V expm1v(V x)
{
    x = vmin(vmax(x, T<V>::set(-80)), T<V>::set(80));
    const V t = x * T<V>::set(1.44269504088896340736);
    const V n = T<V>::trunc(t + T<V>::gt(t, T<V>::set(0), T<V>::set(0.5), T<V>::set(-0.5)));
    const V r = (x - n * T<V>::set(0.693145751953125)) - n * T<V>::set(1.42860682030941723212e-6);
    V p = T<V>::set(1.0 / 5040);
    p = p * r + T<V>::set(1.0 / 720);
    p = p * r + T<V>::set(1.0 / 120);
    p = p * r + T<V>::set(1.0 / 24);
    p = p * r + T<V>::set(1.0 / 6);
    p = p * r + T<V>::set(0.5);
    p = p * r + T<V>::set(1.0);
    const V s = T<V>::pow2n(n);
    return s * (p * r) + (s - T<V>::set(1));
}

struct Fast {
    template <class V> static V expm1(V x) { return expm1v(x); }
    template <class V> static V exp(V x) { return expm1v(x) + T<V>::set(1); }
};
struct Libm {
    static double expm1(double x) { return std::expm1(x); }
    static double exp(double x) { return std::exp(x); }
};

// --- the kernel ---------------------------------------------------------------------------------

template <class V> struct State {
    V x[6], f[4], prev[6], v52, phase, inc, k;
};

template <class V, class M>
__attribute__((noinline)) void run(State<V> &s, V *out, int samples)
{
    const auto c = [](double v) { return T<V>::set(v); };
    const double vt = 0.025693, nvt = 1.752 * vt, h = 1.0 / 96000, h2 = h / 2;
    const V one = c(1), half = c(0.5), two = c(2);
    const V kG68 = c(1 / 68e3), kG113 = c(1 / 15e3), kG129 = c(1 / 5.6e3), kG137 = c(1 / 33e3);
    const V g1 = c(1 / 330e3 + 1 / 15e3 + 1 / 68e3 + 1 / 560.0), rg1 = one / g1;
    const V dud = c(1 / (68e3 * (2 / 68e3 + 1 / 560.0)));
    const V rTwoVt = c(1 / (2 * vt)), rVt = c(1 / vt), rNvt = c(1 / nvt);
    const V g26 = c(1.58), follow = c(0.994), kJ = c(0.1), ie27 = c(0.218e-3), cSat = c(-3.29);
    const V kW = c(0.05), isd = c(2.52e-9);
    const V bufA[2] = {c(4.0 / 20e3), c(0.3687e-3)};
    const V bufB[2] = {c(2 / 68e3 + 1 / 20e3), c(2 / 68e3 + 1 / 123e3)};
    const V bufK0 = c(1.06e-3), bufKw = c(1e-5), vto = c(2.3);

    for (int n = 0; n < samples; ++n) {
        s.phase = s.phase + s.inc;
        s.phase = s.phase - T<V>::gt(s.phase, one, one, c(0));
        const V iMix = (s.phase - half) * c(5.0 / 330e3);
        V x[6], vPrev[4];
        for (int i = 0; i < 6; ++i)
            x[i] = two * s.x[i] - s.prev[i];
        for (int i = 0; i < 4; ++i)
            vPrev[i] = s.x[i];
        V y[4], f[4];
        for (int it = 0; it < 2; ++it) {
            V py[4], u[4], kf[4];
            for (int i = 0; i < 4; ++i) {
                const V a = bufA[i & 1], b = bufB[i & 1];
                const V w = x[i] + vto;
                const V q = a - b * w;
                const V k = bufK0 + bufKw * w;
                const V root = T<V>::sqrt(vmax(b * b + two * k * q, c(0)));
                const V sq = two * q / (b + root);
                y[i] = T<V>::gt(q, c(0), w + sq, a / b);
                py[i] = T<V>::gt(q, c(0), one - (b + half * bufKw * sq * sq) / root, c(0));
            }
            const V d = x[4], e = x[5];
            u[0] = (iMix + d * kG113 + y[0] * kG68) * rg1;
            for (int i = 1; i < 4; ++i)
                u[i] = (y[i - 1] + y[i]) * dud;
            for (int i = 0; i < 4; ++i) {
                const V em = M::expm1(two * u[i] * rTwoVt);
                const V th = em / (em + two);
                f[i] = c(0) - s.k * th;
                kf[i] = c(0) - s.k * (one - th * th) * rTwoVt;
            }
            // TR26's collector, held above saturation: a smooth max of width kW.
            const V clin = c(0) - g26 * c(0.3) * y[3] + kJ * s.v52;
            const V cmin = cSat + follow * c(0.3) * y[3];
            const V over = vmin((clin - cmin) / kW, c(20));
            const V ex = M::exp(over);
            const V cc = cmin + T<V>::gt(over, c(19.9), clin - cmin, kW * expm1v(c(0)) + kW * (ex / (one + ex * half)));
            const V dcdy4 = follow * c(0.3) + ex / (one + ex) * (c(0) - g26 * c(0.3) - follow * c(0.3));
            const V ez = M::exp(vmin((cc - e) * rVt, c(40)));
            const V ie = ie27 * ez, die = ie27 * ez * rVt;
            const V ed = M::exp(vmin(vmax(d * rNvt, c(-40)), c(40))), edi = one / ed;
            const V id = two * isd * half * (ed - edi), did = two * isd * half * (ed + edi) * rNvt;
            const V i52 = (e - s.v52 - d) * kG129;

            V b[6];
            for (int i = 0; i < 4; ++i)
                b[i] = c(0) - (x[i] - vPrev[i] - c(h2) * (f[i] + s.f[i]));
            b[4] = c(0) - (i52 - id - (d - u[0]) * kG113);
            b[5] = c(0) - (ie - ie27 - e * kG137 - i52);

            const V du1dv1 = py[0] * (kG68 * rg1), du1dd = kG113 * rg1;
            const V j00 = one - c(h2) * kf[0] * du1dv1, j04 = c(0) - c(h2) * kf[0] * du1dd;
            V al[4], be[4], dx[6];
            al[0] = b[0] / j00;
            be[0] = c(0) - j04 / j00;
            for (int i = 1; i < 4; ++i) {
                const V hk = c(h2) * kf[i];
                const V jl = c(0) - hk * dud * py[i - 1], jd = one - hk * dud * py[i];
                al[i] = (b[i] - jl * al[i - 1]) / jd;
                be[i] = c(0) - jl * be[i - 1] / jd;
            }
            const V j40 = du1dv1 * kG113, j44 = c(0) - kG129 - did - (one - du1dd) * kG113, j45 = kG129;
            const V j53 = die * dcdy4 * py[3], j54 = kG129, j55 = c(0) - die - kG137 - kG129;
            const V ma = j44 + j40 * be[0], mb = j45, mp = b[4] - j40 * al[0];
            const V mc = j54 + j53 * be[3], md = j55, mq = b[5] - j53 * al[3];
            const V det = ma * md - mb * mc;
            dx[4] = (mp * md - mb * mq) / det;
            dx[5] = (ma * mq - mc * mp) / det;
            for (int i = 0; i < 4; ++i)
                dx[i] = al[i] + be[i] * dx[4];
            dx[4] = vmin(vmax(dx[4], c(-0.3)), c(0.3));
            dx[5] = vmin(vmax(dx[5], c(-0.5)), c(0.5));
            for (int i = 0; i < 6; ++i)
                x[i] = x[i] + vmin(vmax(dx[i], c(-1)), c(1));
        }
        for (int i = 0; i < 6; ++i) {
            s.prev[i] = s.x[i];
            s.x[i] = x[i];
        }
        for (int i = 0; i < 4; ++i)
            s.f[i] = f[i];
        s.v52 = s.v52 + c(h / 10e-6 / 5.6e3) * (x[5] - s.v52 - x[4]);
        out[n] = y[3];
    }
}

// 8 notes through one form. Returns ns per note per sample and fills `all` with the outputs.
template <class V, class M> double measure(std::vector<double> &all, int samples)
{
    constexpr int W = T<V>::W, NOTES = 8, G = NOTES / W;
    std::vector<V> out(samples);
    all.assign(size_t(NOTES) * samples, 0.0);
    double best = 1e300;
    for (int rep = 0; rep < 5; ++rep) {
        State<V> s[G];
        for (int g = 0; g < G; ++g) {
            std::memset(&s[g], 0, sizeof s[g]);
            // The capacitors at rest, as Ir3109Vcf::reset(): the buffers' outputs sit at the bus.
            for (int i = 0; i < 4; ++i)
                s[g].x[i] = s[g].prev[i] = T<V>::set(i & 1 ? -3.14 : -2.92);
            for (int l = 0; l < W; ++l) {
                const int note = g * W + l;
                T<V>::put(s[g].inc, l, 110.0 * std::pow(2.0, note / 12.0) / 96000);
                // I_ABC tanh into 242.65 pF: about 40 uA.
                T<V>::put(s[g].k, l, (30e-6 + 3e-6 * note) / 242.65e-12);
            }
        }
        double ns = 0;
        for (int g = 0; g < G; ++g) {
            const auto a = std::chrono::steady_clock::now();
            run<V, M>(s[g], out.data(), samples);
            const auto z = std::chrono::steady_clock::now();
            ns += std::chrono::duration<double, std::nano>(z - a).count();
            for (int l = 0; l < W; ++l)
                for (int n = 0; n < samples; ++n)
                    all[size_t(g * W + l) * samples + n] = T<V>::get(out[n], l);
        }
        if (ns < best) best = ns;
    }
    return best / (double(NOTES) * samples);
}

int main()
{
    constexpr int N = 96000; // 1 s at 96 kHz
    std::vector<double> ref, got;
    const double libm = measure<double, Libm>(ref, N);
    std::printf("| form | ns per note-sample (best of 5) | speed-up vs double with libm | speed-up vs double scalar | "
                "max output difference vs double scalar, V |\n|---|---|---|---|---|\n");
    std::vector<double> scalar;
    const double base = measure<double, Fast>(scalar, N);
    const auto row = [&](const char *name, double ns, const std::vector<double> &o) {
        double worst = 0;
        bool finite = true;
        for (size_t i = 0; i < o.size(); ++i) {
            if (!std::isfinite(o[i])) finite = false;
            else if (std::fabs(o[i] - scalar[i]) > worst) worst = std::fabs(o[i] - scalar[i]);
        }
        std::printf("| %s | %.1f | %.2f | %.2f | %.3g%s |\n", name, ns, libm / ns, base / ns, worst,
                    finite ? "" : " (NOT FINITE)");
    };
    row("double, libm exp/expm1", libm, ref);
    row("double, inline series", base, scalar);
    double ns = measure<float, Fast>(got, N);
    row("float, inline series", ns, got);
    ns = measure<D2, Fast>(got, N);
    row("double x2 lanes", ns, got);
    ns = measure<F4, Fast>(got, N);
    row("float x4 lanes", ns, got);
    double peak = 0;
    for (double v : scalar)
        if (std::fabs(v) > peak) peak = std::fabs(v);
    std::printf("\nPeak |output| of the double scalar form: %.3f V.\n", peak);
    return 0;
}
