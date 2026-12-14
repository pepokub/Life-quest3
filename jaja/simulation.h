/*
 * simulation.h - Monte Carlo success rate and the 90%-safe saving.
 * Owner: Role 1 (system and database architect)
 */
#ifndef SIMULATION_H
#define SIMULATION_H

#include "planner_types.h"

typedef struct {
    double start_balance;          /* savings minus debt, today */
    int    years_before;           /* saving years */
    int    years_after;            /* retirement years */
    double pvd_monthly[MAX_YEARS]; /* provident fund paid in each month, per saving year */
    double needs[MAX_YEARS];       /* withdrawal at the start of each retirement year;
                                      negative = pension surplus that is saved */
    double leave_behind;           /* balance required at the end (inheritance) */
    InvestStyle style_before;
    InvestStyle style_after;
} SimInput;

/* share of MC_RUNS market scenarios where the money lasts (0..1).
 * monthly: saving in year 1; step: yearly increase of that saving. */
double sim_success_rate(const SimInput *in, double monthly, double step);

/* smallest fixed monthly saving with success >= SAFE_SUCCESS_TARGET */
double sim_safe_monthly(const SimInput *in);

#endif
