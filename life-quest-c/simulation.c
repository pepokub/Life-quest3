/*
 * simulation.c - Monte Carlo market scenarios.
 *
 * Every call reuses the same 2,000 scenarios (common random numbers), so
 * comparing plans is fair and the search for the safe amount is stable.
 * Yearly returns are normal(mean, sd) for the chosen investment style, so the
 * typical (median) path grows at about mean - sd^2/2, the rate the planner
 * uses for its single-path numbers.
 */
#include "simulation.h"
#include "finance.h"

#include <math.h>

static double z[MC_RUNS][MAX_YEARS];
static int z_ready = 0;
static unsigned long long rng_state = MC_SEED;

static double rand_uniform(void)
{
    /* xorshift64*: small, fast, same results on every machine */
    rng_state ^= rng_state >> 12;
    rng_state ^= rng_state << 25;
    rng_state ^= rng_state >> 27;
    return ((rng_state * 2685821657736338717ULL) >> 11) * (1.0 / 9007199254740992.0);
}

static double rand_normal(void)
{
    double u1, u2;
    do { u1 = rand_uniform(); } while (u1 <= 1e-300);
    u2 = rand_uniform();
    return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}

static void prepare(void)
{
    int i, j;
    if (z_ready) return;
    for (i = 0; i < MC_RUNS; i++)
        for (j = 0; j < MAX_YEARS; j++)
            z[i][j] = rand_normal();
    z_ready = 1;
}

double sim_success_rate(const SimInput *in, double monthly, double step)
{
    double mb = style_return(in->style_before), sb = style_volatility(in->style_before);
    double ma = style_return(in->style_after),  sa = style_volatility(in->style_after);
    int run, y, wins = 0;

    prepare();
    for (run = 0; run < MC_RUNS; run++) {
        double bal = in->start_balance, c = monthly, r;
        int failed = 0;

        for (y = 0; y < in->years_before; y++) {
            r = mb + sb * z[run][y];
            if (r < -0.95) r = -0.95;
            /* own saving and provident fund ride the same market */
            bal = bal * (1.0 + r) + (c + in->pvd_monthly[y]) * year_fv_factor(r);
            c *= 1.0 + step;
        }

        for (y = 0; y < in->years_after; y++) {
            bal -= in->needs[y];
            if (bal < 0) { failed = 1; break; }
            r = ma + sa * z[run][in->years_before + y];
            if (r < -0.95) r = -0.95;
            bal *= 1.0 + r;
        }
        if (!failed && bal >= in->leave_behind) wins++;
    }
    return (double)wins / MC_RUNS;
}

double sim_safe_monthly(const SimInput *in)
{
    double lo = 0.0, hi = 1000.0;
    int i;

    if (sim_success_rate(in, 0.0, 0.0) >= SAFE_SUCCESS_TARGET) return 0.0;
    while (sim_success_rate(in, hi, 0.0) < SAFE_SUCCESS_TARGET) {
        lo = hi;
        hi *= 2.0;
        if (hi > 1e9) return hi; /* not reachable in practice */
    }
    for (i = 0; i < 30 && hi - lo > 50.0; i++) {
        double mid = (lo + hi) / 2.0;
        if (sim_success_rate(in, mid, 0.0) >= SAFE_SUCCESS_TARGET) hi = mid;
        else lo = mid;
    }
    return ceil(hi / 100.0) * 100.0; /* round up to the next 100 THB */
}
