#include "welfare.h"
#include "finance.h"

#include <math.h>

/* monthly salary t years from now */
static double salary_in(const UserProfile *u, int t)
{
    return grow(u->monthly_income, u->salary_raise, t);
}

double last60_avg_salary(const UserProfile *u)
{
    int n = u->retire_age - u->age, t, count = 0;
    double sum = 0.0;
    for (t = n - 5; t < n; t++) {
        sum += salary_in(u, t < 0 ? 0 : t);
        count++;
    }
    return sum / count;
}

double sso_wage_cap(int year)
{
    if (year < 2026) return 15000.0;
    if (year < 2029) return 17500.0;
    if (year < 2032) return 20000.0;
    return 23000.0;
}

double sso_contribution_now(const UserProfile *u)
{
    double wage = u->monthly_income, cap = sso_wage_cap(PLAN_START_YEAR);
    if (!u->sso_member || u->career == CAREER_GOVERNMENT) return 0.0;
    return SSO_CONTRIB_RATE * (wage < cap ? wage : cap);
}

double gov_pension(const UserProfile *u)
{
    double avg, pension;
    int service;
    if (u->career != CAREER_GOVERNMENT) return 0.0;
    service = u->retire_age - u->start_work_age;
    /* pension needs 10+ years and either age 50+ or 25+ years of service */
    if (service < GOV_MIN_SERVICE) return 0.0;
    if (u->retire_age < GOV_MIN_PENSION_AGE && service < GOV_LONG_SERVICE) return 0.0;
    avg = last60_avg_salary(u);
    pension = avg * service / GOV_PENSION_DIVISOR;
    if (pension > avg * GOV_PENSION_MAX_RATIO) pension = avg * GOV_PENSION_MAX_RATIO;
    return pension;
}

double sso_pension(const UserProfile *u)
{
    int years, n = u->retire_age - u->age, t;
    double wage = 0.0, rate;
    if (!u->sso_member || u->career == CAREER_GOVERNMENT) return 0.0;
    years = u->retire_age - u->start_work_age;
    if (years < SSO_MIN_YEARS) return 0.0;   /* lump sum instead; ignored */
    /* average insured wage over the last 60 months, each year capped at
     * that year's ceiling */
    for (t = n - 5; t < n; t++) {
        int tt = t < 0 ? 0 : t;
        double s = salary_in(u, tt), cap = sso_wage_cap(PLAN_START_YEAR + tt);
        wage += (s < cap ? s : cap) / 5.0;
    }
    rate = SSO_BASE_RATE + SSO_EXTRA_PER_YEAR * (years - SSO_MIN_YEARS);
    return wage * rate;
}

double pvd_lump_sum(const UserProfile *u, double yearly_return)
{
    int n = u->retire_age - u->age, y;
    double bal = 0.0, rate = u->pvd_employee + u->pvd_employer;
    double yf = year_fv_factor(yearly_return);
    if (rate <= 0) return 0.0;
    for (y = 0; y < n; y++)
        bal = bal * (1.0 + yearly_return) + salary_in(u, y) * rate * yf;
    return bal;
}
