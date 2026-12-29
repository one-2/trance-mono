// Trial only (experiments/): inline replacements for the libm calls in the sample loop.
// Double precision. Truncation error of each series is below 1e-12 relative (computed, not measured).
// x.py copies this file into a variant's sh101/ folder. GPL-3.0-or-later.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace fm {

constexpr double kLn2Hi = 6.93147180369123816490e-01;
constexpr double kLn2Lo = 1.90821492927058770002e-10;
constexpr double kLog2E = 1.44269504088896340736;

inline double pow2i(long long k)
{
	const uint64_t u = static_cast<uint64_t>(k + 1023) << 52;
	double d;
	std::memcpy(&d, &u, sizeof d);
	return d;
}

// x = k ln2 + r with |r| <= ln2 / 2. x is within [-708, 709].
inline double reduce(double x, long long &k)
{
	const double n = x * kLog2E;
	k = static_cast<long long>(n >= 0 ? n + 0.5 : n - 0.5);
	const double dk = static_cast<double>(k);
	return (x - dk * kLn2Hi) - dk * kLn2Lo;
}

// e^r - 1 for |r| <= ln2 / 2.
inline double expm1r(double r)
{
	double p = 1.0 / 3628800;
	p = p * r + 1.0 / 362880;
	p = p * r + 1.0 / 40320;
	p = p * r + 1.0 / 5040;
	p = p * r + 1.0 / 720;
	p = p * r + 1.0 / 120;
	p = p * r + 1.0 / 24;
	p = p * r + 1.0 / 6;
	p = p * r + 1.0 / 2;
	p = p * r + 1.0;
	return p * r;
}

inline double exp(double x)
{
	if (x != x)
		return x;
	x = x > 709 ? 709 : x < -708 ? -708 : x;
	long long k;
	const double r = reduce(x, k);
	return pow2i(k) * (1 + expm1r(r));
}

inline double expm1(double x)
{
	if (x != x)
		return x;
	x = x > 709 ? 709 : x < -708 ? -708 : x;
	long long k;
	const double r = reduce(x, k);
	const double s = pow2i(k);
	return s * expm1r(r) + (s - 1);
}

inline double log(double x)
{
	if (!(x >= 2.2250738585072014e-308 && x <= 1.7976931348623157e308))
		return std::log(x); // zero, negative, subnormal, infinite, NaN
	uint64_t u;
	std::memcpy(&u, &x, sizeof u);
	long long e = static_cast<long long>(u >> 52) - 1023;
	u = (u & 0x000fffffffffffffull) | 0x3ff0000000000000ull;
	double m;
	std::memcpy(&m, &u, sizeof m);
	if (m > 1.41421356237309504880) {
		m *= 0.5;
		++e;
	}
	const double s = (m - 1) / (m + 1), z = s * s;
	double p = 1.0 / 15;
	p = p * z + 1.0 / 13;
	p = p * z + 1.0 / 11;
	p = p * z + 1.0 / 9;
	p = p * z + 1.0 / 7;
	p = p * z + 1.0 / 5;
	p = p * z + 1.0 / 3;
	p = p * z + 1.0;
	const double de = static_cast<double>(e);
	return de * kLn2Hi + (2 * s * p + de * kLn2Lo);
}

inline double log1p(double x)
{
	const double u = 1 + x;
	if (u == 1)
		return x;
	return fm::log(u) + (x - (u - 1)) / u;
}

inline double tanh(double x)
{
	if (x > 19)
		return 1;
	if (x < -19)
		return -1;
	const double e = fm::expm1(2 * x);
	return e / (e + 2);
}

inline double cbrt(double x)
{
	if (!(x > 0))
		return std::cbrt(x);
	return fm::exp(fm::log(x) * (1.0 / 3));
}

} // namespace fm
