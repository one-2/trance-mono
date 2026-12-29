// Trial only (experiments/): solver counters for the "stats" variants. Not thread safe.
// x.py copies this file into a variant's sh101/ folder. GPL-3.0-or-later.
#pragma once

struct XStats {
	long samples = 0;     // VCF samples
	long solves = 0;      // VCF solve() calls, retries included
	long hist[34] = {};   // Newton iterations per solve() call
	long coefs = 0;       // solve() calls that recompute the I_ABC coefficients (log, 3 x tan)
	long retried = 0;     // samples solved again in shorter steps
	long failures = 0;    // samples that never converged
	long vcaSolves = 0;   // TR28 current: Newton runs
	long vcaIters = 0;    // TR28 current: Newton iterations
	long knee = 0;        // otaOut() calls (a capacitor near a rail)
};

inline XStats &xstats()
{
	static XStats s;
	return s;
}
