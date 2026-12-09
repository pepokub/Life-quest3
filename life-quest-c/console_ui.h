/*
 * console_ui.h - menus, input screens and the console dashboard.
 * Owner: Role 3 (UI/UX and interactive flow)
 */
#ifndef CONSOLE_UI_H
#define CONSOLE_UI_H

#include "planner_types.h"

/* main menu loop; returns when the user exits or input ends */
void console_run(void);

/* print the full dashboard for a computed plan */
void show_dashboard(const UserProfile *u, const PlanResult *r);

#endif
