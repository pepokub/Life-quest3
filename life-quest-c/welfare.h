/*
 * welfare.h - Thai government pension, Social Security (Section 33)
 * and provident fund. Owner: Role 2 (core calculation)
 */
#ifndef WELFARE_H
#define WELFARE_H

#include "planner_types.h"

/* average monthly salary over the last 60 months before retirement */
double last60_avg_salary(const UserProfile *u);

/* Social Security Section 33 wage ceiling for a calendar year */
double sso_wage_cap(int year);

/* employee Social Security contribution per month, today */
double sso_contribution_now(const UserProfile *u);

/* monthly government pension (0 if not a government career or not eligible) */
double gov_pension(const UserProfile *u);

/* monthly Social Security Section 33 pension (0 if not eligible) */
double sso_pension(const UserProfile *u);

/* provident fund balance on retirement day */
double pvd_lump_sum(const UserProfile *u, double yearly_return);

#endif
