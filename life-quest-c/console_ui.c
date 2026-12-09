#include "console_ui.h"
#include "advice.h"
#include "finance.h"
#include "health.h"
#include "planner.h"
#include "report_log.h"
#include "user_db.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE 256

static int input_closed = 0;

/* ---------- input helpers (fgets + strtol / strtod) ---------- */

/* Reads one line. Returns 0 on end of input. */
static int read_line(const char *prompt, char *buf, size_t len)
{
    size_t n;
    if (input_closed) return 0;
    printf("%s", prompt);
    fflush(stdout);
    if (!fgets(buf, (int)len, stdin)) { input_closed = 1; printf("\n"); return 0; }
    n = strlen(buf);
    if (n > 0 && buf[n - 1] == '\n') buf[--n] = '\0';
    else { int c; while ((c = getchar()) != '\n' && c != EOF) { } }
    while (n > 0 && (buf[n - 1] == ' ' || buf[n - 1] == '\r')) buf[--n] = '\0';
    return 1;
}

/* Integer in [lo, hi]. Empty input takes def when use_def is set. */
static int ask_int(const char *label, int lo, int hi, int use_def, int def, int *out)
{
    char buf[LINE], prompt[LINE], *end;
    long v;
    if (use_def) snprintf(prompt, sizeof prompt, "  %s [%d]: ", label, def);
    else         snprintf(prompt, sizeof prompt, "  %s: ", label);
    for (;;) {
        if (!read_line(prompt, buf, sizeof buf)) return 0;
        if (buf[0] == '\0' && use_def) { *out = def; return 1; }
        errno = 0;
        v = strtol(buf, &end, 10);
        if (end == buf || *end != '\0' || errno) {
            printf("    ! Please type a whole number.\n");
        } else if (v < lo || v > hi) {
            printf("    ! Must be between %d and %d.\n", lo, hi);
        } else {
            *out = (int)v;
            return 1;
        }
    }
}

/* Number in [lo, hi]; commas like 35,000 are accepted. */
static int ask_double(const char *label, double lo, double hi, int use_def, double def, double *out)
{
    char buf[LINE], clean[LINE], prompt[LINE], *end;
    double v;
    size_t i, j;
    if (use_def) snprintf(prompt, sizeof prompt, "  %s [%.10g]: ", label, def);
    else         snprintf(prompt, sizeof prompt, "  %s: ", label);
    for (;;) {
        if (!read_line(prompt, buf, sizeof buf)) return 0;
        if (buf[0] == '\0' && use_def) { *out = def; return 1; }
        for (i = 0, j = 0; buf[i]; i++) if (buf[i] != ',') clean[j++] = buf[i];
        clean[j] = '\0';
        errno = 0;
        v = strtod(clean, &end);
        if (end == clean || *end != '\0' || errno || v != v) {
            printf("    ! Please type a number (no letters).\n");
        } else if (v < lo || v > hi) {
            printf("    ! Must be between %.10g and %.10g.\n", lo, hi);
        } else {
            *out = v;
            return 1;
        }
    }
}

/* Pick one of count options, numbered from 1. Returns index. */
static int ask_choice(const char *label, const char *const *opts, int count, int def, int *out)
{
    int i, v;
    printf("  %s\n", label);
    for (i = 0; i < count; i++) printf("     %d) %s\n", i + 1, opts[i]);
    if (!ask_int("Choose", 1, count, 1, def + 1, &v)) return 0;
    *out = v - 1;
    return 1;
}

static int ask_yes_no(const char *label, int def, int *out)
{
    char buf[LINE], prompt[LINE];
    snprintf(prompt, sizeof prompt, "  %s (y/n) [%c]: ", label, def ? 'y' : 'n');
    for (;;) {
        if (!read_line(prompt, buf, sizeof buf)) return 0;
        if (buf[0] == '\0') { *out = def; return 1; }
        if (buf[0] == 'y' || buf[0] == 'Y') { *out = 1; return 1; }
        if (buf[0] == 'n' || buf[0] == 'N') { *out = 0; return 1; }
        printf("    ! Please type y or n.\n");
    }
}

/* ---------- drawing helpers ---------- */

static void line(void)
{
    printf("  ------------------------------------------------------------------\n");
}

static void bar(double fraction, int width)
{
    int i, filled;
    if (fraction < 0) fraction = 0;
    if (fraction > 1) fraction = 1;
    filled = (int)floor(fraction * width + 0.5);
    putchar('[');
    for (i = 0; i < width; i++) putchar(i < filled ? '#' : '.');
    putchar(']');
}

static void money_row(const char *label, double v, const char *suffix)
{
    char m[32];
    fmt_money(v, m, sizeof m);
    printf("  %-38s %16s THB%s\n", label, m, suffix);
}

static void pause_enter(void)
{
    char buf[8];
    read_line("\n  Press Enter to continue...", buf, sizeof buf);
}

/* ---------- screens ---------- */

static const char *CAREER_OPTS[]    = {"Government officer", "Private company (Social Security + provident fund)",
                                       "Freelance", "Other"};
static const char *LIFESTYLE_OPTS[] = {"Simple       20,000 THB/month", "Comfortable  45,000 THB/month",
                                       "Luxury      100,000 THB/month", "Custom amount"};
static const char *HEALTH_OPTS[]    = {"None", "Basic (covers ~60% of a major illness)",
                                       "Premium (covers ~90%)"};
static const char *INVEST_OPTS[]    = {"Conservative (~3%/yr, low swings)", "Balanced (~5.5%/yr)",
                                       "Aggressive (~7.5%/yr, big swings)"};

static int input_profile(UserProfile *u)
{
    char buf[LINE], err[128];
    int v, advanced;
    double pct;

    memset(u, 0, sizeof *u);
    printf("\n  == NEW QUEST: tell us about you ==\n\n");

    for (;;) {
        if (!read_line("  Name: ", buf, sizeof buf)) return 0;
        if (buf[0] == '\0') { printf("    ! Name cannot be empty.\n"); continue; }
        if (strchr(buf, ',') || strchr(buf, '"')) { printf("    ! Name cannot contain commas or quotes.\n"); continue; }
        if (strlen(buf) >= NAME_LEN) { printf("    ! Name is too long (max %d).\n", NAME_LEN - 1); continue; }
        strcpy(u->name, buf);
        break;
    }
    if (!ask_int("Age", 15, 79, 0, 0, &u->age)) return 0;
    if (!ask_int("Retirement age", u->age + 1, 80, 1, u->age < 60 ? 60 : u->age + 1, &u->retire_age)) return 0;
    if (!ask_int("Life expectancy", u->retire_age + 1, 110, 1, u->retire_age < 85 ? 85 : u->retire_age + 1,
                 &u->life_expectancy)) return 0;
    if (!ask_choice("Career:", CAREER_OPTS, CAREER_COUNT, CAREER_PRIVATE, &v)) return 0;
    u->career = (Career)v;
    if (!ask_double("Monthly income (THB)", 0, 1e8, 0, 0, &u->monthly_income)) return 0;
    if (!ask_double("Monthly expense now (THB)", 0, 1e8, 0, 0, &u->monthly_expense)) return 0;
    if (!ask_double("Savings (THB)", 0, 1e11, 1, 0, &u->savings)) return 0;
    if (!ask_double("Debt (THB)", 0, 1e11, 1, 0, &u->debt)) return 0;
    if (!ask_choice("Lifestyle after retirement (today's money):", LIFESTYLE_OPTS, STYLE_COUNT,
                    STYLE_COMFORTABLE, &v)) return 0;
    u->lifestyle = (Lifestyle)v;
    profile_set_defaults(u);
    if (u->lifestyle == STYLE_CUSTOM) {
        if (!ask_double("Custom retirement spending per month (THB)", 1, 1e8, 0, 0,
                        &u->retirement_expense)) return 0;
    }

    if (!ask_yes_no("Change advanced options (pension, insurance, investing, inflation)?", 0, &advanced)) return 0;
    if (advanced) {
        printf("\n  -- advanced (press Enter to keep the default) --\n");
        if (!ask_int("Age you started working", 15, u->age, 1, u->start_work_age, &u->start_work_age)) return 0;
        if (!ask_double("Yearly salary raise %", 0, 20, 1, u->salary_raise * 100, &pct)) return 0;
        u->salary_raise = pct / 100;
        if (u->career == CAREER_PRIVATE) {
            if (!ask_double("Provident fund, your share %", 0, 15, 1, u->pvd_employee * 100, &pct)) return 0;
            u->pvd_employee = pct / 100;
            if (!ask_double("Provident fund, employer share %", 0, 15, 1, u->pvd_employer * 100, &pct)) return 0;
            u->pvd_employer = pct / 100;
        }
        if (u->career != CAREER_GOVERNMENT &&
            !ask_yes_no("Social Security (Section 33) member?", u->sso_member, &u->sso_member)) return 0;
        if (!ask_double("Other pension (THB/month)", 0, 1e8, 1, 0, &u->other_pension)) return 0;
        if (!ask_double("Inheritance goal (THB, today's money)", 0, 1e11, 1, 0, &u->inheritance_goal)) return 0;
        if (!ask_choice("Health insurance:", HEALTH_OPTS, HEALTH_COUNT, u->health, &v)) return 0;
        u->health = (HealthLevel)v;
        if (!ask_choice("Investing BEFORE retirement:", INVEST_OPTS, INVEST_COUNT, u->invest_before, &v)) return 0;
        u->invest_before = (InvestStyle)v;
        if (!ask_choice("Investing AFTER retirement:", INVEST_OPTS, INVEST_COUNT, u->invest_after, &v)) return 0;
        u->invest_after = (InvestStyle)v;
        if (!ask_double("Inflation %", 0, 15, 1, u->inflation * 100, &pct)) return 0;
        u->inflation = pct / 100;
    }

    if (!validate_profile(u, err, sizeof err)) {
        printf("\n  ! Input rejected: %s\n", err);
        return 0;
    }
    return 1;
}

void show_dashboard(const UserProfile *u, const PlanResult *r)
{
    char a[32];
    int i;

    printf("\n  ==================================================================\n");
    printf("   LIFE QUEST: RETIRE YOUR DREAM  -  %s (user #%d)\n", u->name, u->user_id);
    printf("   age %d -> retire %d -> plan to %d | %s | %s lifestyle\n",
           u->age, u->retire_age, u->life_expectancy, career_name(u->career), lifestyle_name(u->lifestyle));
    printf("  ==================================================================\n\n");

    printf("   READINESS  ");
    bar(r->readiness / 100.0, 30);
    printf("  %.0f%%\n", r->readiness);
    printf("   Rank: %s\n\n", r->rank_title);

    printf("  1) How much will I need on retirement day?\n");
    money_row("   Target fund", r->target_fund, "");
    printf("  2) How much will I have if I change nothing?\n");
    money_row("   Projected fund", r->projected_fund, "");
    printf("      covers %.0f%% of target ", r->coverage * 100);
    bar(r->coverage, 20);
    printf("\n");
    money_row("   Gap", r->gap, "");
    printf("  3) How much should I save each month?\n");
    printf("     %-26s %14s  %s\n", "Plan", "THB / month", "chance it works");
    fmt_money(r->plan_fixed, a, sizeof a);
    printf("     %-26s %14s  %3.0f%% ", "Fixed", a, r->success_fixed * 100);
    bar(r->success_fixed, 15); printf("\n");
    fmt_money(r->plan_stepup, a, sizeof a);
    printf("     %-26s %14s  %3.0f%% ", "Step-up (first year)", a, r->success_stepup * 100);
    bar(r->success_stepup, 15); printf("\n");
    fmt_money(r->plan_safe, a, sizeof a);
    printf("     %-26s %14s  %3.0f%% ", "90%-safe", a, r->success_safe * 100);
    bar(r->success_safe, 15); printf("\n");
    printf("     (doing nothing works in %.0f%% of %d market scenarios)\n\n", r->success_nothing * 100, MC_RUNS);

    line();
    printf("  How the target is built (THB per month at retirement unless noted)\n");
    line();
    {
        char label[64], today[32], later[32];
        money_row("Dream spending, today's prices", r->living_today, "/mo");
        snprintf(label, sizeof label, "Same dream at %d, after inflation", u->retire_age);
        money_row(label, r->living_at_retire, "/mo");
        fmt_money(r->living_today, today, sizeof today);
        fmt_money(r->living_at_retire, later, sizeof later);
        printf("    (prices rise %.1f%%/yr for %d years: %s today costs %s at %d)\n",
               u->inflation * 100, r->years_to_retire, today, later, u->retire_age);
    }
    money_row("Health cost at retirement", r->health_at_retire, "/mo");
    printf("    (check-ups, medicine for long-term conditions, insurance premium)\n");
    if (r->gov_pension > 0)   money_row("Government pension", r->gov_pension, "/mo");
    if (r->sso_pension > 0)   money_row("Social Security pension (from 55)", r->sso_pension, "/mo");
    if (r->other_pension > 0) money_row("Other pension", r->other_pension, "/mo");
    if (r->pension_tax > 0)   money_row("Income tax on pensions", -r->pension_tax, "/mo");
    if (r->pension_tax > 0 && u->retire_age < TAX_ELDERLY_AGE)
        money_row("  ...from age 65 (190k exempt)", -r->pension_tax_65, "/mo");
    if (r->pvd_lump > 0)      money_row("Provident fund lump sum", r->pvd_lump, "");
    money_row("Health reserve (set aside at retirement)", r->illness_reserve, "");
    for (i = 0; i < ILLNESS_COUNT; i++) {
        const IllnessRisk *ir = illness_risk(i);
        char bill[32], keep[32];
        fmt_money(r->illness_bill[i], bill, sizeof bill);
        fmt_money(r->illness_item[i], keep, sizeof keep);
        printf("    - %-22s bill %12s x %2.0f%% chance x %3.0f%% you pay = %10s THB\n",
               ir->name, bill, ir->chance * 100, (1.0 - health_coverage(u->health)) * 100, keep);
    }
    if (r->inheritance_at_end > 0) money_row("Inheritance (at end of plan)", r->inheritance_at_end, "");
    money_row("Take-home pay today", r->take_home, "/mo");
    printf("  Assumptions: inflation %.1f%%, medical inflation %.0f%%, typical returns %.1f%% before / %.1f%% after\n"
           "  (average %.1f%% / %.1f%%; the Monte Carlo uses the full ups and downs).\n",
           u->inflation * 100, MEDICAL_INFLATION * 100,
           style_median_return(u->invest_before) * 100, style_median_return(u->invest_after) * 100,
           style_return(u->invest_before) * 100, style_return(u->invest_after) * 100);

    printf("\n");
    line();
    printf("  Advice\n");
    line();
    for (i = 0; i < r->tip_count; i++) printf("  %2d. %s\n", i + 1, r->tips[i]);
    printf("\n  Estimates for learning and planning only - not licensed financial advice.\n");
}

static void show_years(const PlanResult *r)
{
    double peak = 1.0;
    int i;
    char a[32], b[32], c[32];

    for (i = 0; i < r->year_count; i++)
        if (r->years[i].end_plan > peak) peak = r->years[i].end_plan;

    printf("\n  Year-by-year balance (typical market, following the fixed plan)\n");
    printf("  %4s  %14s  %14s  %16s  %16s\n", "Age", "Saved/yr", "Spent/yr", "Balance (plan)", "If no change");
    for (i = 0; i < r->year_count; i++) {
        const YearRow *y = &r->years[i];
        if (i > 0 && y->retired && !r->years[i - 1].retired)
            printf("  ---- retirement ------------------------------------------------\n");
        fmt_money(y->retired ? 0 : y->contribution, a, sizeof a);
        fmt_money(y->withdrawal, b, sizeof b);
        fmt_money(y->end_plan, c, sizeof c);
        printf("  %4d  %14s  %14s  %16s  ", y->age, a, b, c);
        fmt_money(y->end_nothing, a, sizeof a);
        printf("%16s  ", a);
        bar(y->end_plan / peak, 12);
        printf("\n");
    }
}

static void show_months(const UserProfile *u, const PlanResult *r)
{
    int age, idx, mth;
    double bal, rate, pay;
    char a[32];
    const YearRow *y;

    if (!ask_int("Show months for which age", u->age, u->life_expectancy - 1, 1, u->age, &age)) return;
    idx = age - u->age;
    y = &r->years[idx];
    rate = monthly_rate(style_median_return(y->retired ? u->invest_after : u->invest_before));
    bal = y->start_plan;
    if (y->retired) bal -= y->withdrawal; /* yearly withdrawal is taken at the start */
    pay = y->retired ? 0.0 : r->plan_fixed + y->pvd_monthly;

    printf("\n  Month-by-month balance at age %d (fixed plan + provident fund, typical market)\n", age);
    printf("  %5s  %16s\n", "Month", "Balance");
    for (mth = 1; mth <= 12; mth++) {
        bal = bal * (1.0 + rate) + pay;
        fmt_money(bal, a, sizeof a);
        printf("  %5d  %16s\n", mth, a);
    }
}

static void result_menu(const UserProfile *u, const PlanResult *r)
{
    int choice;
    for (;;) {
        printf("\n  [1] Year-by-year table  [2] Month-by-month for one year  [0] Back\n");
        if (!ask_int("Choose", 0, 2, 1, 0, &choice) || choice == 0) return;
        if (choice == 1) show_years(r);
        else show_months(u, r);
    }
}

/* Calculate from the copy read back out of the file, show and log it. */
static void run_plan_for(int user_id)
{
    static UserProfile u;
    static PlanResult r;
    char err[128];

    if (!db_find(DB_FILE, user_id, &u)) {
        printf("  ! User #%d not found in %s.\n", user_id, DB_FILE);
        return;
    }
    printf("  Loaded user #%d from %s. Running %d market scenarios...\n", user_id, DB_FILE, MC_RUNS);
    if (!calculate_plan(&u, &r, err, sizeof err)) {
        printf("  ! Cannot calculate: %s\n", err);
        return;
    }
    show_dashboard(&u, &r);
    if (log_result(LOG_FILE, &u, &r)) printf("  (result saved to %s)\n", LOG_FILE);
    else printf("  ! Could not write %s\n", LOG_FILE);
    result_menu(&u, &r);
}

static void new_plan(void)
{
    UserProfile u;
    int id;
    if (!input_profile(&u)) return;
    id = db_append(DB_FILE, &u);
    if (id < 0) {
        printf("  ! Could not write %s\n", DB_FILE);
        return;
    }
    printf("\n  Saved as user #%d in %s.\n", id, DB_FILE);
    run_plan_for(id);
}

static int list_users(void)
{
    static UserProfile all[MAX_USERS];
    int bad, n, i;
    char inc[32], sav[32];

    n = db_load_all(DB_FILE, all, MAX_USERS, &bad);
    if (n < 0) { printf("  No database yet. Create a new plan first.\n"); return 0; }
    printf("\n  %4s  %-18s %4s %6s  %-10s %12s %14s  %s\n",
           "ID", "Name", "Age", "Retire", "Career", "Income", "Savings", "Saved at");
    for (i = 0; i < n; i++) {
        fmt_money(all[i].monthly_income, inc, sizeof inc);
        fmt_money(all[i].savings, sav, sizeof sav);
        printf("  %4d  %-18.18s %4d %6d  %-10s %12s %14s  %s\n", all[i].user_id, all[i].name,
               all[i].age, all[i].retire_age, career_name(all[i].career), inc, sav, all[i].saved_at);
    }
    printf("  %d user(s)", n);
    if (bad > 0) printf(", %d bad line(s) skipped (see messages above)", bad);
    printf("\n");
    return n;
}

/* Save one saved user to a CSV file to carry to another computer. */
static void export_user(void)
{
    static UserProfile u;
    char def[160], prompt[200], path[LINE];
    int id;

    if (list_users() <= 0 || !ask_int("User ID to export", 1, 1000000, 0, 0, &id)) return;
    if (!db_find(DB_FILE, id, &u)) { printf("  ! User #%d not found.\n", id); return; }
    db_export_filename(&u, def, sizeof def);
    snprintf(prompt, sizeof prompt, "  File name [%s]: ", def);
    if (!read_line(prompt, path, sizeof path)) return;
    if (path[0] == '\0') snprintf(path, sizeof path, "%s", def);
    if (db_export_user(&u, path))
        printf("  Exported %s (user #%d) to %s\n  Copy this file to the other computer and use [5] Import there.\n",
               u.name, u.user_id, path);
    else
        printf("  ! Could not write %s\n", path);
}

/* Read users from a CSV file (an export or a whole database) into this
 * computer's database, then offer to calculate. */
static void import_users(void)
{
    static ImportReport rep;
    char path[LINE];
    int i, n, id;

    if (!read_line("  File to import (e.g. lifequest_jaja_1.csv): ", path, sizeof path) || path[0] == '\0') return;
    n = db_import_file(DB_FILE, path, &rep);
    if (n == -2) { printf("  ! %s is too large (max 1 MB).\n", path); return; }
    if (n < 0 && rep.error_count == 0) { printf("  ! Cannot open %s\n", path); return; }
    for (i = 0; i < rep.error_count; i++) printf("  ! %s\n", rep.errors[i]);
    if (rep.bad > rep.error_count) printf("  ! ...and %d more bad line(s)\n", rep.bad - rep.error_count);
    if (rep.count == 0) { printf("  No valid users found in %s.\n", path); return; }
    printf("  Imported %d user(s) into %s as user", rep.count, DB_FILE);
    for (i = 0; i < rep.count && i < IMPORT_MAX_IDS; i++) printf(" #%d", rep.ids[i]);
    printf(".\n");
    if (rep.count == 1) {
        run_plan_for(rep.ids[0]);
    } else if (ask_int("Calculate which user ID (0 = none)", 0, 1000000, 1, 0, &id) && id > 0) {
        run_plan_for(id);
    }
}

void console_run(void)
{
    int choice, id;
    printf("\n  ##################################################\n");
    printf("  #      LIFE QUEST : RETIRE YOUR DREAM            #\n");
    printf("  #      retirement planner (prototype)            #\n");
    printf("  ##################################################\n");

    while (!input_closed) {
        printf("\n  [1] New plan   [2] List saved users   [3] Load a user and calculate\n"
               "  [4] Export a user to a file   [5] Import users from a file   [0] Exit\n");
        if (!ask_int("Choose", 0, 5, 0, 0, &choice) || choice == 0) break;
        switch (choice) {
        case 1: new_plan(); break;
        case 2: list_users(); pause_enter(); break;
        case 3:
            if (list_users() > 0 && ask_int("User ID", 1, 1000000, 0, 0, &id)) run_plan_for(id);
            break;
        case 4: export_user(); break;
        case 5: import_users(); break;
        default: break;
        }
    }
    printf("  Goodbye - good luck on your quest!\n");
}
