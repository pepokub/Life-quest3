#include "finance.h"

#include <math.h>

static const double RETURN_MEAN[INVEST_COUNT] = {0.030, 0.055, 0.075};
static const double RETURN_SD[INVEST_COUNT]   = {0.040, 0.090, 0.150};

double style_return(InvestStyle s)     { return RETURN_MEAN[s]; }
double style_volatility(InvestStyle s) { return RETURN_SD[s]; }
double style_median_return(InvestStyle s)
{
    return RETURN_MEAN[s] - RETURN_SD[s] * RETURN_SD[s] / 2.0;
}

double grow(double value, double rate, int years)
{
    return value * pow(1.0 + rate, years);
}

double monthly_rate(double yearly)
{
    return pow(1.0 + yearly, 1.0 / 12.0) - 1.0;
}

double year_fv_factor(double yearly_rate)
{
    double r = monthly_rate(yearly_rate);
    if (fabs(r) < 1e-12) return 12.0;
    return (pow(1.0 + r, 12) - 1.0) / r;
}

double lifestyle_cost(const UserProfile *u)
{
    switch (u->lifestyle) {
    case STYLE_SIMPLE:      return COST_SIMPLE;
    case STYLE_COMFORTABLE: return COST_COMFORTABLE;
    case STYLE_LUXURY:      return COST_LUXURY;
    default:                return u->retirement_expense > 0 ? u->retirement_expense : u->monthly_expense;
    }
}

double plan_fixed_monthly(double gap, double yearly_rate, int years)
{
    double factor;
    if (gap <= 0 || years <= 0) return 0.0;
    /* FV of 12 deposits per year, each year's total compounding to the end */
    factor = year_fv_factor(yearly_rate) *
             ((fabs(yearly_rate) < 1e-12) ? years
                                          : (pow(1.0 + yearly_rate, years) - 1.0) / yearly_rate);
    return gap / factor;
}

double plan_stepup_monthly(double gap, double yearly_rate, double raise, int years)
{
    double factor = 0.0, yf = year_fv_factor(yearly_rate);
    int y;
    if (gap <= 0 || years <= 0) return 0.0;
    for (y = 0; y < years; y++)
        factor += yf * pow(1.0 + raise, y) * pow(1.0 + yearly_rate, years - 1 - y);
    return gap / factor;
}

double thai_income_tax(double yearly_income, double extra_deductions, int age)
{
    /* progressive brackets (THB, rate) */
    static const double LIMIT[] = {150000, 300000, 500000, 750000, 1000000, 2000000, 5000000, 1e18};
    static const double RATE[]  = {0.00,   0.05,   0.10,   0.15,   0.20,    0.25,    0.30,    0.35};
    double assessable = yearly_income, expense, taxable, tax = 0.0, lower = 0.0;
    int i;

    if (yearly_income <= 0) return 0.0;
    if (age >= TAX_ELDERLY_AGE)                      /* exempt income at 65+ */
        assessable -= assessable < TAX_ELDERLY_EXEMPT ? assessable : TAX_ELDERLY_EXEMPT;
    expense = assessable * TAX_EXPENSE_RATE;
    if (expense > TAX_EXPENSE_MAX) expense = TAX_EXPENSE_MAX;
    taxable = assessable - expense - TAX_PERSONAL_ALLOWANCE - extra_deductions;
    if (taxable <= 0) return 0.0;
    for (i = 0; i < 8 && taxable > lower; i++) {
        double top = taxable < LIMIT[i] ? taxable : LIMIT[i];
        tax += (top - lower) * RATE[i];
        lower = LIMIT[i];
    }
    return tax;
}
