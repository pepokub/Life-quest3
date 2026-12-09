/*
 * health.h - medical costs and major-illness risk.
 * Owner: Role 2 (core calculation)
 *
 * Two kinds of health spending:
 *  - a monthly cost for routine care: check-ups, medicine for long-term
 *    conditions such as diabetes or high blood pressure, and the insurance
 *    premium. It rises 5% a year (medical inflation).
 *  - a reserve set aside on retirement day for big one-off events (cancer,
 *    heart attack or stroke, accidents). For each event:
 *        reserve = bill at retirement x chance x share insurance does NOT pay
 */
#ifndef HEALTH_H
#define HEALTH_H

#include "planner_types.h"

typedef struct {
    const char *name;      /* English */
    const char *name_th;   /* Thai */
    double cost_today;     /* bill for one event, today's THB */
    double chance;         /* chance it happens during retirement (0..1) */
} IllnessRisk;

/* the i-th major health event (0 .. ILLNESS_COUNT-1) */
const IllnessRisk *illness_risk(int i);

/* monthly health spending in today's THB (premium + routine care) */
double health_monthly_today(HealthLevel h);

/* share of a major illness bill the insurance pays (0..1) */
double health_coverage(HealthLevel h);

/* bill for one event i, in THB at retirement (grown by medical inflation) */
double illness_bill(const UserProfile *u, int i);

/* reserve for event i: bill x chance x (1 - coverage), THB at retirement */
double illness_item_reserve(const UserProfile *u, int i);

/* total reserve for all events, THB at retirement */
double illness_reserve(const UserProfile *u);

#endif
