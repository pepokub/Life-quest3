/*
 * rank.h - readiness percentage and quest rank.
 * Owner: Role 2 (core calculation and readiness percentage)
 */
#ifndef RANK_H
#define RANK_H

#include "planner_types.h"

/* readiness 0..100 from target coverage (60%) and success chance (40%) */
double readiness_score(double coverage, double success);

/* short title for a readiness score */
const char *rank_title(double readiness);

#endif
