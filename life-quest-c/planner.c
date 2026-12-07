#include "planner.h"
#include "advice.h"
#include "finance.h"
#include "health.h"
#include "rank.h"
#include "simulation.h"
#include "user_db.h"
#include "welfare.h"

#include <math.h>
#include <string.h>

/*
 * Single-path numbers (target, projection, plans, year table) use the
 * TYPICAL market: the median growth rate mean - sd^2/2. The Monte Carlo uses
 * the full spread around the mean. With this pairing the fixed plan lands
 * near the middle of the scenarios (~50%), and the 90%-safe plan covers the
 * bad markets.
 */

static void build_year_table(const RetireProfile *p, const SimInput *in, PlanResult *r)
{
    double pre = style_median_return(p->invest_before), post = style_median_return(p->invest_after);
    double yf = year_fv_factor(pre);
    double plan = in->start_balance, nothing = in->start_balance;
    int n = r->years_to_retire, m = r->retire_years, k;

    r->year_count = 0;
    for (k = 0; k < n + m && k < MAX_YEARS; k++) {
        YearRow *row = &r->years[r->year_count++];
        row->age = p->age + k;
        row->retired = k >= n;
        row->start_plan = plan;
        if (!row->retired) {
            row->contribution = r->plan_fixed * 12.0;
            row->pvd_monthly = in->pvd_monthly[k];
            row->withdrawal = 0.0;
            plan = plan * (1.0 + pre) + (r->plan_fixed + in->pvd_monthly[k]) * yf;
            nothing = nothing * (1.0 + pre) + in->pvd_monthly[k] * yf;
        } else {
            row->contribution = 0.0;
            row->withdrawal = in->needs[k - n];
            plan = (plan - row->withdrawal) * (1.0 + post);
            nothing = (nothing - row->withdrawal) * (1.0 + post);
        }
        row->end_plan = plan;
        row->end_nothing = nothing;
    }
}

int calculate_plan(const RetireProfile *p, PlanResult *r, char *err, size_t errlen)
{
    static SimInput in; /* large; keep it off the stack */
    double inf, pre, post, pension_taxable, pvd_rate, pvd_deduct, sso_now;
    int n, m, k, y;

    if (!validate_profile(p, err, errlen)) return 0;
    memset(r, 0, sizeof *r);
    memset(&in, 0, sizeof in);

    n = p->retire_age - p->age;
    m = p->life_expectancy - p->retire_age;
    inf = p->inflation;
    pre = style_median_return(p->invest_before);
    post = style_median_return(p->invest_after);
    r->years_to_retire = n;
    r->retire_years = m;

    /* ---- today: tax and take-home pay ---- */
    sso_now = sso_contribution_now(p);
    pvd_rate = p->pvd_employee < TAX_PVD_MAX_RATE ? p->pvd_employee : TAX_PVD_MAX_RATE;
    pvd_deduct = 12.0 * p->monthly_income * pvd_rate;
    if (pvd_deduct > TAX_PVD_MAX) pvd_deduct = TAX_PVD_MAX;
    r->current_income_tax = thai_income_tax(12.0 * p->monthly_income, 12.0 * sso_now + pvd_deduct, p->age);
    r->take_home = p->monthly_income - sso_now - p->monthly_income * p->pvd_employee
                   - r->current_income_tax / 12.0;

    /* ---- costs ---- */
    r->living_today = lifestyle_cost(p);
    r->living_at_retire = grow(r->living_today, inf, n);
    r->health_at_retire = grow(health_monthly_today(p->health), MEDICAL_INFLATION, n);
    for (k = 0; k < ILLNESS_COUNT; k++) {
        r->illness_bill[k] = illness_bill(p, k);
        r->illness_item[k] = illness_item_reserve(p, k);
    }
    r->illness_reserve = illness_reserve(p);

    /* ---- income in retirement (fixed THB per month, not indexed) ---- */
    r->gov_pension = gov_pension(p);
    r->sso_pension = sso_pension(p);       /* tax-free, starts at 55 */
    r->other_pension = p->other_pension;
    pension_taxable = 12.0 * (r->gov_pension + r->other_pension);
    r->pension_tax = thai_income_tax(pension_taxable, 0.0, p->retire_age) / 12.0;
    r->pension_tax_65 = thai_income_tax(pension_taxable, 0.0, TAX_ELDERLY_AGE) / 12.0;

    /* ---- provident fund: paid in monthly from salary ---- */
    for (y = 0; y < n; y++)
        in.pvd_monthly[y] = grow(p->monthly_income, p->salary_raise, y) * (p->pvd_employee + p->pvd_employer);
    r->pvd_lump = pvd_lump_sum(p, pre);

    /* ---- Q1: what each retirement year takes from savings ---- */
    r->target_fund = 0.0;
    for (k = 0; k < m; k++) {
        int age = p->retire_age + k;
        double cost = 12.0 * (grow(r->living_at_retire, inf, k) +
                              grow(r->health_at_retire, MEDICAL_INFLATION, k));
        double tax = thai_income_tax(pension_taxable, 0.0, age);
        double income = pension_taxable - tax + (age >= SSO_PENSION_AGE ? 12.0 * r->sso_pension : 0.0);
        /* a surplus year (pension > cost) is saved and helps later years */
        double need = cost - income;
        if (k == 0) need += r->illness_reserve;
        in.needs[k] = need;
        r->target_fund += need / pow(1.0 + post, k);
    }
    r->inheritance_at_end = grow(p->inheritance_goal, inf, n + m);
    r->target_fund += r->inheritance_at_end / pow(1.0 + post, m);
    if (r->target_fund < 0) r->target_fund = 0;

    /* ---- Q2: changing nothing (savings net of debt, plus provident fund) ---- */
    r->projected_fund = grow(p->savings - p->debt, pre, n) + r->pvd_lump;
    r->gap = r->target_fund - r->projected_fund;
    if (r->gap < 0) r->gap = 0;

    /* ---- Q3: three plans ---- */
    r->plan_fixed = plan_fixed_monthly(r->gap, pre, n);
    r->plan_stepup = plan_stepup_monthly(r->gap, pre, p->salary_raise, n);

    in.start_balance = p->savings - p->debt;
    in.years_before = n;
    in.years_after = m;
    in.leave_behind = r->inheritance_at_end;
    in.style_before = p->invest_before;
    in.style_after = p->invest_after;

    r->success_nothing = sim_success_rate(&in, 0.0, 0.0);
    r->success_fixed = sim_success_rate(&in, r->plan_fixed, 0.0);
    r->success_stepup = sim_success_rate(&in, r->plan_stepup, p->salary_raise);
    r->plan_safe = sim_safe_monthly(&in);
    r->success_safe = sim_success_rate(&in, r->plan_safe, 0.0);

    /* ---- readiness ---- */
    r->coverage = r->target_fund > 0 ? r->projected_fund / r->target_fund : 1.0;
    if (r->coverage < 0) r->coverage = 0;
    r->readiness = readiness_score(r->coverage, r->success_nothing);
    r->rank_title = rank_title(r->readiness);

    build_year_table(p, &in, r);
    build_advice(p, r);
    return 1;
}
