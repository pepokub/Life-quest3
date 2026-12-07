#include "advice.h"
#include "finance.h"
#include "health.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void fmt_money(double v, char *buf, size_t len)
{
    char digits[32], out[48];
    int n, i, j = 0, neg = v < 0;
    double a = fabs(v);

    if (a > 9e17) a = 9e17;
    snprintf(digits, sizeof digits, "%.0f", a);
    n = (int)strlen(digits);
    if (neg && a >= 0.5) out[j++] = '-';
    for (i = 0; i < n; i++) {
        out[j++] = digits[i];
        if ((n - i - 1) % 3 == 0 && i != n - 1) out[j++] = ',';
    }
    out[j] = '\0';
    snprintf(buf, len, "%s", out);
}

static void tip(PlanResult *r, const char *format, ...)
{
    va_list ap;
    if (r->tip_count >= MAX_TIPS) return;
    va_start(ap, format);
    vsnprintf(r->tips[r->tip_count], TIP_LEN, format, ap);
    va_end(ap);
    r->tip_count++;
}

void build_advice(const UserProfile *u, PlanResult *r)
{
    char a[32], b[32];
    double spare = r->take_home - u->monthly_expense; /* after SSO, PVD and tax */

    r->tip_count = 0;

    if (r->gap <= 0) {
        tip(r, "You already cover your target without extra saving. Review the plan once a year.");
    } else {
        fmt_money(r->plan_fixed, a, sizeof a);
        tip(r, "Save %s THB every month from now until age %d to close the gap.", a, u->retire_age);

        fmt_money(r->plan_stepup, a, sizeof a);
        tip(r, "If that feels heavy, start at %s THB/month and raise it %.0f%% each year with your salary.",
            a, u->salary_raise * 100);

        if (r->success_fixed < SAFE_SUCCESS_TARGET && r->plan_safe > r->plan_fixed) {
            fmt_money(r->plan_safe, a, sizeof a);
            tip(r, "The fixed plan works in %.0f%% of market scenarios. Saving %s THB/month lifts that to 90%%.",
                r->success_fixed * 100, a);
        }

        if (r->plan_fixed > spare) {
            fmt_money(spare, a, sizeof a);
            tip(r, "The fixed plan needs more than you have left after tax, Social Security and provident fund (%s THB/month). "
                   "Consider retiring later, a simpler lifestyle, or raising income.", a);
        }
    }

    if (u->debt > 0) {
        fmt_money(u->debt, a, sizeof a);
        tip(r, "Pay off your %s THB debt first: loan interest is usually higher than investment returns.", a);
    }

    if (u->savings < 6 * u->monthly_expense) {
        fmt_money(6 * u->monthly_expense, a, sizeof a);
        tip(r, "Build an emergency fund of 6 months of expenses (%s THB) before investing for retirement.", a);
    }

    if (u->health == HEALTH_NONE) {
        fmt_money(r->illness_reserve, a, sizeof a);
        tip(r, "Get health insurance. Without it, a major illness could cost you about %s THB at retirement.", a);
    }

    if (u->invest_before == INVEST_CONSERVATIVE && r->years_to_retire >= 15) {
        tip(r, "With %d years to go, a balanced mix of stocks and bonds could cut the monthly saving you need.",
            r->years_to_retire);
    }

    if (u->career == CAREER_PRIVATE && u->pvd_employee < 0.15) {
        tip(r, "Raise your provident fund contribution (up to 15%%). It grows tax-free and comes out of your pay first.");
    }

    if (u->career == CAREER_FREELANCE && !u->sso_member) {
        tip(r, "Join Social Security Section 39 or 40 to get a basic monthly pension in retirement.");
    }

    if (r->current_income_tax > 0) {
        fmt_money(r->current_income_tax, a, sizeof a);
        tip(r, "You pay about %s THB income tax a year. SSF/RMF funds cut that tax while you save for retirement.", a);
    }

    if (u->lifestyle == STYLE_LUXURY) {
        fmt_money(COST_LUXURY - COST_COMFORTABLE, a, sizeof a);
        tip(r, "The luxury lifestyle costs %s THB/month more than comfortable in today's money. "
               "Try a comfortable plan to compare.", a);
    }

    if (r->gap > 0 && u->retire_age < 65) {
        tip(r, "Each extra working year adds savings and shortens retirement. Try retiring at %d to compare.",
            u->retire_age + 3);
    }

    if (u->inflation >= 0.04) {
        tip(r, "You assumed %.1f%% inflation. That is cautious; prices double every %.0f years at this rate.",
            u->inflation * 100, log(2.0) / log(1.0 + u->inflation));
    }

    fmt_money(r->target_fund, b, sizeof b);
    tip(r, "Your target is %s THB on retirement day. Re-run the plan whenever your salary or goals change.", b);
}
