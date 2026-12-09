#include "health.h"
#include "finance.h"

static const double MONTHLY[HEALTH_COUNT]  = {2000.0, 3000.0, 5000.0};
static const double COVERAGE[HEALTH_COUNT] = {0.0, 0.6, 0.9};

/* Planning assumptions (not official statistics): bill for one event in
 * today's THB at a private hospital, and the chance it happens during
 * retirement. Expected bills: 144,000 + 105,000 + 51,000 = 300,000 THB. */
static const IllnessRisk RISKS[ILLNESS_COUNT] = {
    {"Cancer",                 "มะเร็ง",                        1200000.0, 0.12},
    {"Heart attack or stroke", "โรคหัวใจ / หลอดเลือดสมอง",      700000.0, 0.15},
    {"Accident or fall",       "อุบัติเหตุ / หกล้ม กระดูกหัก",   300000.0, 0.17},
};

const IllnessRisk *illness_risk(int i) { return &RISKS[i]; }
double health_monthly_today(HealthLevel h) { return MONTHLY[h]; }
double health_coverage(HealthLevel h)      { return COVERAGE[h]; }

double illness_bill(const UserProfile *u, int i)
{
    return grow(RISKS[i].cost_today, MEDICAL_INFLATION, u->retire_age - u->age);
}

double illness_item_reserve(const UserProfile *u, int i)
{
    return illness_bill(u, i) * RISKS[i].chance * (1.0 - COVERAGE[u->health]);
}

double illness_reserve(const UserProfile *u)
{
    double total = 0.0;
    int i;
    for (i = 0; i < ILLNESS_COUNT; i++) total += illness_item_reserve(u, i);
    return total;
}
