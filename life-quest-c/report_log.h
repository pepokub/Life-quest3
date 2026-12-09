/*
 * report_log.h - saves each plan's result to a summary log file.
 * Owner: Role 4 (QA and documentation)
 */
#ifndef REPORT_LOG_H
#define REPORT_LOG_H

#include "planner_types.h"

/* append a summary of this plan to path. Returns 1 on success. */
int log_result(const char *path, const UserProfile *u, const PlanResult *r);

#endif
