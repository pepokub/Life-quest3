/*
 * advice.h - personal tips (up to MAX_TIPS).
 * Owner: Role 4 (QA and documentation)
 */
#ifndef ADVICE_H
#define ADVICE_H

#include "planner_types.h"

/* fill r->tips / r->tip_count from the profile and the computed plan */
void build_advice(const UserProfile *u, PlanResult *r);

/* format a THB amount with thousands separators, e.g. "1,234,567" */
void fmt_money(double v, char *buf, size_t len);

#endif
