/*
 * finance.h - money math: growth, annuities, savings plans, income tax.
 * Owner: Role 2 (core calculation)
 */
#ifndef FINANCE_H
#define FINANCE_H

#include "planner_types.h"

/* expected yearly return and volatility for an investment style */
double style_return(InvestStyle s);
double style_volatility(InvestStyle s);

/* typical (median) yearly growth: mean - volatility^2 / 2.
 * Used for single-path projections, so the "average market" line is the
 * middle scenario of the Monte Carlo and the fixed plan works ~50% of the time. */
double style_median_return(InvestStyle s);

/* value grown by rate for years */
double grow(double value, double rate, int years);

/* monthly rate equivalent to a yearly rate */
double monthly_rate(double yearly);

/* future value, after one year, of 1 THB deposited at the end of every month */
double year_fv_factor(double yearly_rate);

/* monthly retirement spending (today's THB) chosen by lifestyle */
double lifestyle_cost(const UserProfile *u);

/* fixed monthly saving that grows to gap over years */
double plan_fixed_monthly(double gap, double yearly_rate, int years);

/* first-year monthly saving that rises by raise each year and reaches gap */
double plan_stepup_monthly(double gap, double yearly_rate, double raise, int years);

/* Thai personal income tax on salary / pension income (type 40(1)).
 * extra_deductions: SSO and provident fund contributions etc.
 * age: from TAX_ELDERLY_AGE the first 190,000 THB is exempt. */
double thai_income_tax(double yearly_income, double extra_deductions, int age);

#endif
