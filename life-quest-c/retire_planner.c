/*
 * retire_planner.c - entry point for the console app.
 *
 *   ./retire_planner           interactive menu
 *   ./retire_planner --list    list users in user_database.csv
 *   ./retire_planner --plan N  calculate saved user N and print the dashboard
 *   ./retire_planner --web [P] start the web demo on http://localhost:P (8080)
 *   ./retire_planner --serve   host the web demo for other people: listens on
 *                              all interfaces, port from $PORT (default 8080)
 *   ./retire_planner --export N FILE   save user N to FILE (to move computers)
 *   ./retire_planner --import FILE     add the users in FILE to the database
 */
#include "console_ui.h"
#include "planner.h"
#include "report_log.h"
#include "user_db.h"
#include "web_server.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--plan") == 0) {
        static UserProfile u;
        static PlanResult r;
        char err[128], *end;
        long id = strtol(argv[2], &end, 10);
        if (*end != '\0' || id <= 0) { fprintf(stderr, "bad user id: %s\n", argv[2]); return 1; }
        if (!db_find(DB_FILE, (int)id, &u)) { fprintf(stderr, "user %ld not found in %s\n", id, DB_FILE); return 1; }
        if (!calculate_plan(&u, &r, err, sizeof err)) { fprintf(stderr, "cannot calculate: %s\n", err); return 1; }
        show_dashboard(&u, &r);
        log_result(LOG_FILE, &u, &r);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--list") == 0) {
        static UserProfile all[MAX_USERS];
        int bad, i, n = db_load_all(DB_FILE, all, MAX_USERS, &bad);
        if (n < 0) { fprintf(stderr, "no %s yet\n", DB_FILE); return 1; }
        for (i = 0; i < n; i++)
            printf("%d\t%s\t%d->%d\t%s\n", all[i].user_id, all[i].name, all[i].age,
                   all[i].retire_age, career_name(all[i].career));
        printf("%d user(s), %d bad line(s)\n", n, bad);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "--export") == 0) {
        static UserProfile u;
        char *end;
        long id = strtol(argv[2], &end, 10);
        if (*end != '\0' || id <= 0) { fprintf(stderr, "bad user id: %s\n", argv[2]); return 1; }
        if (!db_find(DB_FILE, (int)id, &u)) { fprintf(stderr, "user %ld not found in %s\n", id, DB_FILE); return 1; }
        if (!db_export_user(&u, argv[3])) { fprintf(stderr, "cannot write %s\n", argv[3]); return 1; }
        printf("exported user %ld (%s) to %s\n", id, u.name, argv[3]);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "--import") == 0) {
        static ImportReport rep;
        int i, n = db_import_file(DB_FILE, argv[2], &rep);
        for (i = 0; i < rep.error_count; i++) fprintf(stderr, "%s\n", rep.errors[i]);
        if (n == -2) { fprintf(stderr, "%s is larger than 1 MB\n", argv[2]); return 1; }
        if (n < 0) { if (!rep.error_count) fprintf(stderr, "cannot open %s\n", argv[2]); return 1; }
        printf("imported %d user(s), %d bad line(s); new ids:", rep.count, rep.bad);
        for (i = 0; i < rep.count && i < IMPORT_MAX_IDS; i++) printf(" %d", rep.ids[i]);
        printf("\n");
        return rep.count > 0 ? 0 : 1;
    }
    if ((argc == 2 || argc == 3) &&
        (strcmp(argv[1], "--web") == 0 || strcmp(argv[1], "--serve") == 0)) {
        int public = strcmp(argv[1], "--serve") == 0;
        const char *text = argc == 3 ? argv[2] : (public ? getenv("PORT") : NULL);
        long port = 8080;
        if (text != NULL && *text != '\0') {
            char *end;
            port = strtol(text, &end, 10);
            if (*end != '\0' || port < 1024 || port > 65535) {
                fprintf(stderr, "port must be 1024-65535\n");
                return 1;
            }
        }
        return web_serve((int)port, public);
    }
    if (argc != 1) {
        fprintf(stderr, "usage: %s [--list | --plan ID | --web [PORT] | --serve [PORT] | --export ID FILE | --import FILE]\n", argv[0]);
        return 1;
    }
    console_run();
    return 0;
}
