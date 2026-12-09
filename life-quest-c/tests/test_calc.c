/*
 * test_calc.c - hand-checked examples for the calculation modules.
 * Run with:  make test
 * Every expected number below was worked out by hand (shown in comments).
 */
#include "../finance.h"
#include "../health.h"
#include "../planner.h"
#include "../user_db.h"
#include "../welfare.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int passed = 0, failed = 0;

static void near(const char *name, double got, double want, double tol)
{
    if (fabs(got - want) <= tol) {
        passed++;
    } else {
        failed++;
        printf("  FAIL %-48s got %.4f, want %.4f (+/- %g)\n", name, got, want, tol);
    }
}

static void check(const char *name, int ok)
{
    if (ok) passed++;
    else { failed++; printf("  FAIL %s\n", name); }
}

static UserProfile base_private(void)
{
    UserProfile u;
    memset(&u, 0, sizeof u);
    strcpy(u.name, "Jaja");
    u.age = 19; u.retire_age = 60; u.life_expectancy = 85;
    u.career = CAREER_PRIVATE;
    u.monthly_income = 35000; u.monthly_expense = 18000; u.savings = 50000;
    u.lifestyle = STYLE_COMFORTABLE;
    profile_set_defaults(&u);
    return u;
}

static void test_tax(void)
{
    /* 420,000 - 100,000 expense - 60,000 allowance = 260,000
     * (260,000 - 150,000) x 5% = 5,500 */
    near("tax 420k salary", thai_income_tax(420000, 0, 30), 5500, 0.01);
    /* same with SSO 10,500 + PVD 21,000: taxable 228,500 -> 78,500 x 5% = 3,925 */
    near("tax 420k with SSO+PVD deductions", thai_income_tax(420000, 31500, 30), 3925, 0.01);
    /* 1,000,000: taxable 840,000 -> 7,500 + 20,000 + 37,500 + 90,000 x 20% = 83,000 */
    near("tax 1M salary", thai_income_tax(1000000, 0, 30), 83000, 0.01);
    /* 200,000: taxable 40,000 -> below 150,000, no tax */
    near("tax 200k salary", thai_income_tax(200000, 0, 30), 0, 0.01);
    /* pension 598,140 at 60: taxable 438,140 -> 7,500 + 138,140 x 10% = 21,314 */
    near("tax 598,140 pension at 60", thai_income_tax(598140, 0, 60), 21314, 0.01);
    /* same at 65: 190,000 exempt -> 408,140 - 100,000 - 60,000 = 248,140
     * -> 98,140 x 5% = 4,907 */
    near("tax 598,140 pension at 65", thai_income_tax(598140, 0, 65), 4907, 0.01);
    /* 150,000 at 65 is fully exempt */
    near("tax 150k at 65", thai_income_tax(150000, 0, 65), 0, 0.01);
}

static void test_money_math(void)
{
    near("grow 100 at 10% for 2 years", grow(100, 0.10, 2), 121, 1e-9);
    near("monthly rate of 12.6825%", monthly_rate(0.126825030131970), 0.01, 1e-9);
    near("year factor at 0%", year_fv_factor(0), 12, 1e-9);
    /* 0% growth: 1,000,000 over 10 years = 1,000,000 / 120 */
    near("fixed plan at 0%", plan_fixed_monthly(1e6, 0, 10), 1e6 / 120, 1e-6);
    near("step-up with no raise = fixed", plan_stepup_monthly(1e6, 0.05, 0, 20),
         plan_fixed_monthly(1e6, 0.05, 20), 1e-6);
    {
        /* simulate the fixed plan month by month: it must reach the gap */
        double pay = plan_fixed_monthly(2e6, 0.06, 25), r = monthly_rate(0.06), bal = 0;
        int i;
        for (i = 0; i < 25 * 12; i++) bal = bal * (1 + r) + pay;
        near("fixed plan reaches gap (monthly check)", bal, 2e6, 0.01);
    }
    near("typical return, balanced = 5.5% - 9%^2/2", style_median_return(INVEST_BALANCED), 0.05095, 1e-12);
}

static void test_welfare(void)
{
    UserProfile u = base_private(), g;

    near("SSO cap 2025", sso_wage_cap(2025), 15000, 0);
    near("SSO cap 2026", sso_wage_cap(2026), 17500, 0);
    near("SSO cap 2030", sso_wage_cap(2030), 20000, 0);
    near("SSO cap 2040", sso_wage_cap(2040), 23000, 0);
    /* contribution today: 5% of min(35,000, 17,500) = 875 */
    near("SSO contribution today", sso_contribution_now(&u), 875, 1e-9);
    /* Jaja: 41 years insured -> 20% + 1.5% x 26 = 59%; last 5 years (2062-2066)
     * salary is far above the 23,000 cap -> 23,000 x 59% = 13,570 */
    near("SSO pension Jaja", sso_pension(&u), 13570, 0.01);
    u.age = 50; u.start_work_age = 50;     /* only 10 years insured -> no pension */
    near("SSO pension under 15 years", sso_pension(&u), 0, 0);

    memset(&g, 0, sizeof g);
    strcpy(g.name, "Somchai");
    g.age = 35; g.retire_age = 60; g.life_expectancy = 85; g.career = CAREER_GOVERNMENT;
    g.monthly_income = 30000; g.monthly_expense = 20000; g.lifestyle = STYLE_SIMPLE;
    profile_set_defaults(&g);          /* start 22 -> 38 years of service */
    {
        /* avg of last 60 months = mean of 30,000 x 1.04^t for t = 20..24;
         * 38/50 = 76% is above the 70% cap -> 70% of avg */
        double avg = 0;
        int t;
        for (t = 20; t <= 24; t++) avg += 30000 * pow(1.04, t) / 5;
        near("gov pension capped at 70%", gov_pension(&g), 0.70 * avg, 0.01);
        near("gov pension Somchai (about 49,845)", gov_pension(&g), 49845, 1);
    }
    g.age = 30; g.start_work_age = 25; g.retire_age = 33;      /* 8 years */
    near("gov pension under 10 years", gov_pension(&g), 0, 0);
    g.retire_age = 45;                                         /* 20 years, age 45 */
    near("gov pension age<50 and <25 years", gov_pension(&g), 0, 0);
    g.start_work_age = 20; g.retire_age = 45;                  /* 25 years, age 45 */
    check("gov pension after 25 years at any age", gov_pension(&g) > 0);

    u = base_private();
    u.salary_raise = 0;
    /* 0% growth, 0% raise: 35,000 x 10% x 12 x 41 years = 1,722,000 */
    near("provident fund at 0% growth", pvd_lump_sum(&u, 0), 1722000, 0.01);
}

static void test_health(void)
{
    UserProfile u = base_private();      /* basic insurance pays 60%, 41 years to go */
    double g = pow(1.05, 41), sum = 0;
    int i;
    /* expected bills today: 1.2M x 12% + 700k x 15% + 300k x 17% = 300,000 */
    for (i = 0; i < ILLNESS_COUNT; i++) sum += illness_risk(i)->cost_today * illness_risk(i)->chance;
    near("expected illness bills today = 300,000", sum, 300000, 1e-6);
    /* cancer: 1,200,000 x 1.05^41 x 12% x 40% you pay */
    near("cancer reserve", illness_item_reserve(&u, 0), 1200000 * g * 0.12 * 0.40, 0.01);
    near("cancer bill at retirement", illness_bill(&u, 0), 1200000 * g, 0.01);
    near("total reserve = 300,000 x 1.05^41 x 40%", illness_reserve(&u), 300000 * g * 0.40, 0.01);
    u.health = HEALTH_NONE;
    near("no insurance: you pay 100%", illness_reserve(&u), 300000 * g, 0.01);
}

static void test_plan(void)
{
    static PlanResult r;
    UserProfile u = base_private();
    char err[128];
    const YearRow *last;

    check("plan calculates", calculate_plan(&u, &r, err, sizeof err));
    /* following the fixed plan in a typical market, money runs out exactly
     * at life expectancy (inheritance goal 0) */
    last = &r.years[r.year_count - 1];
    near("fixed plan ends at 0 at life expectancy", last->end_plan, 0, 1);
    check("last row is age 84", last->age == 84);
    check("fixed plan near the middle of scenarios (35-65%)",
          r.success_fixed >= 0.35 && r.success_fixed <= 0.65);
    check("safe plan reaches 90%", r.success_safe >= 0.90);
    check("safe plan costs more than fixed", r.plan_safe > r.plan_fixed);
    check("step-up starts lower than fixed", r.plan_stepup < r.plan_fixed);
    check("readiness in 0..100", r.readiness >= 0 && r.readiness <= 100);
    /* take-home: 35,000 - 875 SSO - 1,750 PVD - 3,925/12 tax */
    near("take-home pay", r.take_home, 35000 - 875 - 1750 - 3925.0 / 12, 0.01);

    /* rich saver: no gap, nothing to save */
    u.savings = 1e9;
    check("rich saver plan", calculate_plan(&u, &r, err, sizeof err));
    near("rich saver gap", r.gap, 0, 0);
    near("rich saver fixed plan", r.plan_fixed, 0, 0);
    check("rich saver success 100%", r.success_nothing > 0.999);

    /* invalid input is rejected */
    u = base_private();
    u.retire_age = 18;
    check("retire before age rejected", !calculate_plan(&u, &r, err, sizeof err));
}

static void test_database(void)
{
    const char *path = "tests/tmp_db.csv";
    UserProfile u = base_private(), back, all[10];
    FILE *f;
    int id, bad, n;

    remove(path);
    id = db_append(path, &u);
    check("first id is 1", id == 1);
    check("read back", db_find(path, id, &back));
    check("name round trip", strcmp(back.name, "Jaja") == 0);
    near("income round trip", back.monthly_income, 35000, 0.001);
    near("raise round trip", back.salary_raise, 0.04, 1e-9);
    check("career round trip", back.career == CAREER_PRIVATE);

    f = fopen(path, "a");
    fprintf(f, "2,Hand,30,60,85,private,30000,0,0,15000,simple,2026-11-19 10:00\n"); /* 12 columns: ok */
    fprintf(f, "3,Bad,abc,60,85,private,30000,0,0,15000,simple,x\n");               /* bad age */
    fprintf(f, "4,Bad,30,60\n");                                                    /* too few */
    fclose(f);
    n = db_load_all(path, all, 10, &bad);
    check("two good users", n == 2);
    check("two bad lines", bad == 2);
    check("12-column line gets defaults", n == 2 && all[1].pvd_employee == DEFAULT_PVD_RATE);
    check("next id after hand edit is max id + 1", db_append(path, &u) == 3);
    remove(path);
}

static void test_export_import(void)
{
    const char *db1 = "tests/tmp_db1.csv", *db2 = "tests/tmp_db2.csv", *file = "tests/tmp_export.csv";
    static ImportReport rep;
    UserProfile u = base_private(), back;
    char text[512], name[160];

    remove(db1); remove(db2); remove(file);
    u.health = HEALTH_PREMIUM; u.inflation = 0.035; u.inheritance_goal = 1000000;
    check("save on computer 1", db_append(db1, &u) == 1);
    check("export to file", db_export_user(&u, file));
    db_export_filename(&u, name, sizeof name);
    check("export file name", strcmp(name, "lifequest_jaja_1.csv") == 0);

    /* computer 2 has its own database already */
    db_append(db2, &u);
    check("import on computer 2", db_import_file(db2, file, &rep) == 1);
    check("imported gets next id", rep.ids[0] == 2);
    check("read back imported", db_find(db2, 2, &back));
    check("imported name", strcmp(back.name, "Jaja") == 0);
    near("imported inflation", back.inflation, 0.035, 1e-9);
    near("imported inheritance", back.inheritance_goal, 1000000, 0.001);
    check("imported insurance", back.health == HEALTH_PREMIUM);

    strcpy(text, "\xEF\xBB\xBFuser_id,name\n1,Ok,30,60,85,private,30000,0,0,15000,simple,x\n2,Bad,30,25,85,private,1,0,0,1,simple,x\n");
    check("import text with BOM and a bad line", db_import_text(db2, text, &rep) == 1 && rep.bad == 1);
    check("bad line reported with number", rep.error_count == 1 && strncmp(rep.errors[0], "line 3", 6) == 0);
    check("missing file", db_import_file(db2, "tests/no_such_file.csv", &rep) == -1);
    remove(db1); remove(db2); remove(file);
}

int main(void)
{
    printf("Running calculation tests (bad database lines below are expected)...\n");
    test_tax();
    test_money_math();
    test_welfare();
    test_health();
    test_plan();
    test_database();
    test_export_import();
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
