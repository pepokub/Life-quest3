/*
 * planner.h - the calculate_plan() pipeline.
 * Owner: Role 1 (system and database architect)
 */
#ifndef PLANNER_H
#define PLANNER_H

#include "planner_types.h"

/* Validate the profile, run every module and fill r.
 * Returns 1 on success, 0 with a message in err. */
int calculate_plan(const RetireProfile *p, PlanResult *r, char *err, size_t errlen);

#endif
