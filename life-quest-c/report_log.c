#include "report_log.h"
#include "advice.h"

#include <stdio.h>
#include <time.h>

int log_result(const char *path, const UserProfile *u, const PlanResult *r)
{
    FILE *f = fopen(path, "a");
    char when[DATE_LEN] = "unknown", t[32], p[32], g[32], fx[32], sf[32];
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    if (!f) return 0;
    if (tm) strftime(when, sizeof when, "%Y-%m-%d %H:%M", tm);
    fmt_money(r->target_fund, t, sizeof t);
    fmt_money(r->projected_fund, p, sizeof p);
    fmt_money(r->gap, g, sizeof g);
    fmt_money(r->plan_fixed, fx, sizeof fx);
    fmt_money(r->plan_safe, sf, sizeof sf);
    fprintf(f, "[%s] user %d (%s) age %d->%d | target %s | projected %s | gap %s | "
               "fixed %s/mo | safe %s/mo | success %.0f%% | readiness %.0f%% (%s)\n",
            when, u->user_id, u->name, u->age, u->retire_age, t, p, g, fx, sf,
            r->success_fixed * 100, r->readiness, r->rank_title);
    return fclose(f) == 0;
}
