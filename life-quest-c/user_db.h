/*
 * user_db.h - validation and the CSV user database.
 * Owner: Role 1 (system and database architect)
 */
#ifndef USER_DB_H
#define USER_DB_H

#include "planner_types.h"

#include <stdio.h>

#define IMPORT_MAX_IDS    50
#define IMPORT_MAX_ERRORS 10
#define IMPORT_ERR_LEN    160
#define IMPORT_MAX_BYTES  (1024L * 1024L)   /* 1 MB is thousands of users */

typedef struct {
    int  count;                       /* users imported */
    int  ids[IMPORT_MAX_IDS];         /* their new ids (first IMPORT_MAX_IDS) */
    int  bad;                         /* lines skipped */
    int  error_count;
    char errors[IMPORT_MAX_ERRORS][IMPORT_ERR_LEN];  /* "line N skipped: reason" */
} ImportReport;

/* Fill advanced fields with sensible defaults based on career and age. */
void profile_set_defaults(UserProfile *u);

/* Returns 1 if valid, 0 otherwise and writes a message into err. */
int validate_profile(const UserProfile *u, char *err, size_t errlen);

/* Append a user. Assigns user_id and saved_at. Writes the header row when
 * the file is new. Returns the new id, or -1 on error. */
int db_append(const char *path, UserProfile *u);

/* Read every valid user into arr (up to max). Bad lines are reported on
 * stderr with their line number and skipped. Returns the count, or -1 if
 * the file cannot be opened. *bad_lines receives the number skipped. */
int db_load_all(const char *path, UserProfile *arr, int max, int *bad_lines);

/* Load one user by id. Returns 1 if found. */
int db_find(const char *path, int user_id, UserProfile *out);

/* The CSV header row, and one user written as a CSV row (with newline). */
const char *db_header(void);
void db_write_row(FILE *f, const UserProfile *u);

/* Parse one CSV line (12 or 23 columns) and validate it. Modifies line.
 * Returns 1 if valid, else 0 with the reason in why. */
int db_parse_line(char *line, UserProfile *u, char *why, size_t whylen);

/* Write one user to out_path as a readable, sectioned two-column CSV file,
 * so it can be imported on another computer. Returns 1 on success. */
int db_export_user(const UserProfile *u, const char *out_path);

/* Write one user in the readable two-column CSV export format. */
void db_write_export(FILE *f, const UserProfile *u);

/* Suggested export file name, e.g. "lifequest_jaja_1.csv". */
void db_export_filename(const UserProfile *u, char *buf, size_t len);

/* Import every valid user in a CSV text (an export or a whole database
 * file): each is validated and appended to db_path with a new id. Bad
 * lines are skipped and listed in rep. Modifies text. Returns the number
 * imported, or -1 if the database cannot be written. */
int db_import_text(const char *db_path, char *text, ImportReport *rep);

/* Same, reading the CSV from a file. Returns -1 if the file cannot be
 * opened, -2 if it is larger than IMPORT_MAX_BYTES. */
int db_import_file(const char *db_path, const char *in_path, ImportReport *rep);

/* Text -> enum parsers. Return -1 when the text is unknown. */
int parse_career(const char *s);
int parse_lifestyle(const char *s);
int parse_health(const char *s);
int parse_invest(const char *s);

#endif
