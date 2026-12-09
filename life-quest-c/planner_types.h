/*
 * planner_types.h - shared structs, enums and fixed assumptions.
 * Every module includes this file. Change an assumption here and the
 * whole program picks it up.
 */
#ifndef PLANNER_TYPES_H
#define PLANNER_TYPES_H

#include <stddef.h>

/* ---------- sizes ---------- */
#define NAME_LEN   64
#define DATE_LEN   20
#define TIP_LEN    200
#define MAX_TIPS   12
#define MAX_YEARS  100
#define MAX_USERS  500

/* ---------- files ---------- */
#define DB_FILE   "user_database.csv"
#define LOG_FILE  "plan_results.log"

/* ---------- economic assumptions ---------- */
#define DEFAULT_INFLATION     0.03   /* living costs, per year          */
#define MEDICAL_INFLATION     0.05   /* medical costs, per year         */
#define DEFAULT_SALARY_RAISE  0.04   /* yearly raise                    */
#define DEFAULT_PVD_RATE      0.05   /* provident fund, each side       */

/* lifestyle presets, THB per month in today's money */
#define COST_SIMPLE        20000.0
#define COST_COMFORTABLE   45000.0
#define COST_LUXURY       100000.0

/* ---------- calendar ---------- */
#define PLAN_START_YEAR        2026   /* "today" for wage caps; fixed so results are repeatable */

/* ---------- Thai welfare rules ---------- */
#define GOV_PENSION_DIVISOR    50.0   /* avg salary x years / 50        */
#define GOV_PENSION_MAX_RATIO  0.70   /* capped at 70% of avg salary    */
#define GOV_MIN_SERVICE        10     /* fewer years: lump sum only     */
#define GOV_LONG_SERVICE       25     /* pension at any age after 25 yr */
#define GOV_MIN_PENSION_AGE    50     /* else need age 50+ when leaving */
#define SSO_MIN_YEARS          15     /* 180 months for a pension       */
#define SSO_BASE_RATE          0.20
#define SSO_EXTRA_PER_YEAR     0.015
#define SSO_PENSION_AGE        55
#define SSO_CONTRIB_RATE       0.05   /* employee share of capped wage  */
/* Section 33 wage ceiling by year (Royal Gazette, Dec 2025):
 * 15,000 before 2026, 17,500 in 2026-2028, 20,000 in 2029-2031, 23,000 from 2032 */

/* ---------- personal income tax ---------- */
#define TAX_EXPENSE_RATE       0.50   /* salary / pension expense deduction */
#define TAX_EXPENSE_MAX        100000.0
#define TAX_PERSONAL_ALLOWANCE 60000.0
#define TAX_ELDERLY_AGE        65
#define TAX_ELDERLY_EXEMPT     190000.0 /* income exempt from age 65 */
#define TAX_PVD_MAX_RATE       0.15
#define TAX_PVD_MAX            500000.0

/* ---------- health ---------- */
/* Major health events set aside on retirement day. The list (cost today and
 * chance during retirement) is in health.c. Together they expect about
 * 300,000 THB of bills in today's money before insurance. */
#define ILLNESS_COUNT          3

/* ---------- Monte Carlo ---------- */
#define MC_RUNS              2000
#define SAFE_SUCCESS_TARGET  0.90
#define MC_SEED              20261127ULL

/* ---------- enums ---------- */
typedef enum {
    CAREER_GOVERNMENT = 0,
    CAREER_PRIVATE,
    CAREER_FREELANCE,
    CAREER_OTHER,
    CAREER_COUNT
} Career;

typedef enum {
    STYLE_SIMPLE = 0,
    STYLE_COMFORTABLE,
    STYLE_LUXURY,
    STYLE_CUSTOM,
    STYLE_COUNT
} Lifestyle;

typedef enum {
    HEALTH_NONE = 0,
    HEALTH_BASIC,
    HEALTH_PREMIUM,
    HEALTH_COUNT
} HealthLevel;

typedef enum {
    INVEST_CONSERVATIVE = 0,
    INVEST_BALANCED,
    INVEST_AGGRESSIVE,
    INVEST_COUNT
} InvestStyle;

/* ---------- one user (one line of user_database.csv) ---------- */
typedef struct {
    /* core columns (the proposal's format) */
    int       user_id;
    char      name[NAME_LEN];
    int       age;
    int       retire_age;
    int       life_expectancy;
    Career    career;
    double    monthly_income;
    double    savings;
    double    debt;
    double    monthly_expense;   /* current monthly spending */
    Lifestyle lifestyle;
    double    retirement_expense;/* custom retirement spending, today THB/month */
    char      saved_at[DATE_LEN];

    /* advanced columns (optional; defaults are filled when missing) */
    int         start_work_age;
    double      salary_raise;    /* fraction, 0.04 = 4% */
    double      pvd_employee;    /* fraction */
    double      pvd_employer;    /* fraction */
    int         sso_member;      /* 0 / 1 */
    double      other_pension;   /* THB per month */
    double      inheritance_goal;/* today's THB */
    HealthLevel health;
    InvestStyle invest_before;
    InvestStyle invest_after;
    double      inflation;       /* fraction */
} UserProfile;

/* The planner works on the same data; the alias keeps the proposal's name. */
typedef UserProfile RetireProfile;

/* ---------- output ---------- */
typedef struct {
    int    age;
    int    retired;          /* 0 = saving phase, 1 = retirement */
    double start_plan;       /* balance at start of year, fixed plan */
    double contribution;     /* saved this year (fixed plan) */
    double pvd_monthly;      /* provident fund paid in each month this year */
    double withdrawal;       /* spent from savings this year */
    double end_plan;         /* end of year, following the fixed plan */
    double end_nothing;      /* end of year, changing nothing */
} YearRow;

typedef struct {
    int    years_to_retire;
    int    retire_years;

    double living_today;          /* monthly, today's THB */
    double living_at_retire;      /* monthly, at retirement */
    double health_at_retire;      /* monthly, at retirement */
    double gov_pension;           /* monthly */
    double sso_pension;           /* monthly */
    double other_pension;         /* monthly */
    double pension_tax;           /* monthly, first year of retirement */
    double pension_tax_65;        /* monthly, from age 65 (190k exemption) */
    double take_home;             /* monthly pay after SSO, PVD and tax */
    double pvd_lump;
    double illness_reserve;       /* total of illness_item[] */
    double illness_bill[ILLNESS_COUNT];  /* one event's bill at retirement */
    double illness_item[ILLNESS_COUNT];  /* reserve for each event (your share x chance) */
    double inheritance_at_end;
    double current_income_tax;    /* per year, today */

    double target_fund;           /* Q1: needed on retirement day */
    double projected_fund;        /* Q2: what you'll have if nothing changes */
    double gap;

    double plan_fixed;            /* Q3: monthly saving plans */
    double plan_stepup;
    double plan_safe;

    double success_nothing;       /* 0..1 */
    double success_fixed;
    double success_stepup;
    double success_safe;

    double coverage;              /* projected / target */
    double readiness;             /* 0..100 */
    const char *rank_title;

    int  tip_count;
    char tips[MAX_TIPS][TIP_LEN];

    int     year_count;
    YearRow years[MAX_YEARS];
} PlanResult;

/* ---------- enum <-> text helpers (implemented in user_db.c) ---------- */
const char *career_name(Career c);
const char *lifestyle_name(Lifestyle l);
const char *health_name(HealthLevel h);
const char *invest_name(InvestStyle s);

#endif
