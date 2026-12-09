/*
 * user_db.c - validation and the CSV user database.
 *
 * File format (one user per line). The first 12 columns are the core
 * format from the proposal; the 11 advanced columns are optional, so a
 * hand-written 12-column line still loads (defaults are filled in).
 */
#include "user_db.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CORE_COLS  12
#define LEGACY_COLS 23
#define TOTAL_COLS  24
#define LINE_LEN   1024

static const char *HEADER =
    "user_id,name,age,retire_age,life_expectancy,career,monthly_income,"
    "savings,debt,monthly_expense,lifestyle,saved_at,"
    "start_work_age,salary_raise_pct,pvd_employee_pct,pvd_employer_pct,"
    "sso_member,other_pension,inheritance_goal,health_insurance,"
    "invest_before,invest_after,inflation_pct,retirement_expense";

static const char *CAREER_TXT[]    = {"government", "private", "freelance", "other"};
static const char *LIFESTYLE_TXT[] = {"simple", "comfortable", "luxury", "custom"};
static const char *HEALTH_TXT[]    = {"none", "basic", "premium"};
static const char *INVEST_TXT[]    = {"conservative", "balanced", "aggressive"};

const char *career_name(Career c)       { return (c >= 0 && c < CAREER_COUNT) ? CAREER_TXT[c] : "?"; }
const char *lifestyle_name(Lifestyle l) { return (l >= 0 && l < STYLE_COUNT) ? LIFESTYLE_TXT[l] : "?"; }
const char *health_name(HealthLevel h)  { return (h >= 0 && h < HEALTH_COUNT) ? HEALTH_TXT[h] : "?"; }
const char *invest_name(InvestStyle s)  { return (s >= 0 && s < INVEST_COUNT) ? INVEST_TXT[s] : "?"; }

static int lookup(const char *s, const char *const *table, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        const char *a = s, *b = table[i];
        while (*a && *b && tolower((unsigned char)*a) == *b) { a++; b++; }
        if (*a == '\0' && *b == '\0') return i;
    }
    return -1;
}

int parse_career(const char *s)    { return lookup(s, CAREER_TXT, CAREER_COUNT); }
int parse_lifestyle(const char *s) { return lookup(s, LIFESTYLE_TXT, STYLE_COUNT); }
int parse_health(const char *s)    { return lookup(s, HEALTH_TXT, HEALTH_COUNT); }
int parse_invest(const char *s)    { return lookup(s, INVEST_TXT, INVEST_COUNT); }

void profile_set_defaults(UserProfile *u)
{
    u->start_work_age   = u->age < 22 ? u->age : 22;
    u->salary_raise     = DEFAULT_SALARY_RAISE;
    u->pvd_employee     = u->career == CAREER_PRIVATE ? DEFAULT_PVD_RATE : 0.0;
    u->pvd_employer     = u->career == CAREER_PRIVATE ? DEFAULT_PVD_RATE : 0.0;
    u->retirement_expense = 0.0;
    u->sso_member       = u->career == CAREER_PRIVATE ? 1 : 0;
    u->other_pension    = 0.0;
    u->inheritance_goal = 0.0;
    u->health           = HEALTH_BASIC;
    u->invest_before    = INVEST_BALANCED;
    u->invest_after     = INVEST_CONSERVATIVE;
    u->inflation        = DEFAULT_INFLATION;
}

int validate_profile(const UserProfile *u, char *err, size_t errlen)
{
#define FAIL(msg) do { snprintf(err, errlen, "%s", msg); return 0; } while (0)
    const char *p;
    if (u->name[0] == '\0') FAIL("name is empty");
    for (p = u->name; *p; p++)
        if (*p == ',' || *p == '"' || *p == '\n') FAIL("name must not contain commas or quotes");
    if (u->age < 15 || u->age > 80)                 FAIL("age must be 15-80");
    if (u->retire_age <= u->age)                    FAIL("retirement age must be greater than age");
    if (u->retire_age > 80)                         FAIL("retirement age must be at most 80");
    if (u->life_expectancy <= u->retire_age)        FAIL("life expectancy must be greater than retirement age");
    if (u->life_expectancy > 110)                   FAIL("life expectancy must be at most 110");
    if (u->life_expectancy - u->age > MAX_YEARS)    FAIL("plan is longer than 100 years");
    if (u->career < 0 || u->career >= CAREER_COUNT) FAIL("unknown career");
    if (u->lifestyle < 0 || u->lifestyle >= STYLE_COUNT) FAIL("unknown lifestyle");
    if (u->monthly_income < 0)                      FAIL("monthly income cannot be negative");
    if (u->savings < 0)                             FAIL("savings cannot be negative");
    if (u->debt < 0)                                FAIL("debt cannot be negative");
    if (u->monthly_expense < 0)                     FAIL("monthly expense cannot be negative");
    if (u->retirement_expense < 0)                  FAIL("custom retirement spending cannot be negative");
    if (u->lifestyle == STYLE_CUSTOM && u->retirement_expense <= 0)
        FAIL("custom lifestyle needs retirement spending above 0");
    if (u->start_work_age < 15 || u->start_work_age > u->age) FAIL("start-work age must be 15..current age");
    if (u->salary_raise < 0 || u->salary_raise > 0.20)        FAIL("salary raise must be 0-20%");
    if (u->pvd_employee < 0 || u->pvd_employee > 0.15)        FAIL("provident fund (you) must be 0-15%");
    if (u->pvd_employer < 0 || u->pvd_employer > 0.15)        FAIL("provident fund (employer) must be 0-15%");
    if (u->sso_member != 0 && u->sso_member != 1)             FAIL("sso_member must be 0 or 1");
    if (u->other_pension < 0)                                 FAIL("other pension cannot be negative");
    if (u->inheritance_goal < 0)                              FAIL("inheritance goal cannot be negative");
    if (u->health < 0 || u->health >= HEALTH_COUNT)           FAIL("unknown health insurance level");
    if (u->invest_before < 0 || u->invest_before >= INVEST_COUNT) FAIL("unknown investment style (before)");
    if (u->invest_after < 0 || u->invest_after >= INVEST_COUNT)   FAIL("unknown investment style (after)");
    if (u->inflation < 0 || u->inflation > 0.15)              FAIL("inflation must be 0-15%");
    return 1;
#undef FAIL
}

/* ---------- writing ---------- */

static int file_is_empty_or_missing(const char *path)
{
    FILE *f = fopen(path, "r");
    int c;
    if (!f) return 1;
    c = fgetc(f);
    fclose(f);
    return c == EOF;
}

static int next_user_id(const char *path)
{
    static UserProfile all[MAX_USERS];
    int bad = 0, n, i, max_id = 0;
    n = db_load_all(path, all, MAX_USERS, &bad);
    for (i = 0; i < n; i++)
        if (all[i].user_id > max_id) max_id = all[i].user_id;
    return max_id + 1;
}

int db_append(const char *path, UserProfile *u)
{
    FILE *f;
    int need_header = file_is_empty_or_missing(path);
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    u->user_id = need_header ? 1 : next_user_id(path);
    if (tm) strftime(u->saved_at, DATE_LEN, "%Y-%m-%d %H:%M", tm);
    else    snprintf(u->saved_at, DATE_LEN, "unknown");

    f = fopen(path, "a");
    if (!f) return -1;
    if (need_header) fprintf(f, "%s\n", HEADER);
    db_write_row(f, u);
    if (fclose(f) != 0) return -1;
    return u->user_id;
}

const char *db_header(void) { return HEADER; }

void db_write_row(FILE *f, const UserProfile *u)
{
    fprintf(f, "%d,%s,%d,%d,%d,%s,%.2f,%.2f,%.2f,%.2f,%s,%s,"
               "%d,%.2f,%.2f,%.2f,%d,%.2f,%.2f,%s,%s,%s,%.2f,%.2f\n",
            u->user_id, u->name, u->age, u->retire_age, u->life_expectancy,
            career_name(u->career), u->monthly_income, u->savings, u->debt,
            u->monthly_expense, lifestyle_name(u->lifestyle), u->saved_at,
            u->start_work_age, u->salary_raise * 100, u->pvd_employee * 100,
            u->pvd_employer * 100, u->sso_member, u->other_pension,
            u->inheritance_goal, health_name(u->health),
            invest_name(u->invest_before), invest_name(u->invest_after),
            u->inflation * 100, u->retirement_expense);
}

/* ---------- reading ---------- */

/* Excel adds a byte-order mark to UTF-8 files; drop it. */
static void strip_bom(char *s)
{
    if (strlen(s) >= 3 && (unsigned char)s[0] == 0xEF &&
        (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        memmove(s, s + 3, strlen(s + 3) + 1);
}

static void trim(char *s)
{
    size_t n = strlen(s);
    char *start = s;
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
}

/* Split on commas in place. Returns number of fields. */
static int split_csv(char *line, char **fields, int max)
{
    int n = 0, i;
    char *p = line;
    fields[n++] = p;
    while (*p) {
        if (*p == ',') {
            *p = '\0';
            if (n >= max) return max + 1; /* too many */
            fields[n++] = p + 1;
        }
        p++;
    }
    for (i = 0; i < n; i++) trim(fields[i]);
    return n;
}

static int to_int(const char *s, int *out)
{
    char *end;
    long v;
    errno = 0;
    v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno != 0) return 0;
    *out = (int)v;
    return 1;
}

static int to_double(const char *s, double *out)
{
    char *end;
    errno = 0;
    *out = strtod(s, &end);
    return !(end == s || *end != '\0' || errno != 0);
}

/* Parse one line into u. Returns 1 on success, else writes the reason. */
int db_parse_line(char *line, UserProfile *u, char *why, size_t whylen)
{
    char *f[TOTAL_COLS + 1];
    int n = split_csv(line, f, TOTAL_COLS), e;
    double pct;

    memset(u, 0, sizeof *u);
    if (n != CORE_COLS && n != LEGACY_COLS && n != TOTAL_COLS) {
        snprintf(why, whylen, "expected %d, %d or %d columns, found %d", CORE_COLS, LEGACY_COLS, TOTAL_COLS, n);
        return 0;
    }
#define NEED(cond, msg) do { if (!(cond)) { snprintf(why, whylen, "%s", msg); return 0; } } while (0)
    NEED(to_int(f[0], &u->user_id) && u->user_id > 0, "bad user_id");
    NEED(strlen(f[1]) < NAME_LEN, "name too long");
    strcpy(u->name, f[1]);
    NEED(to_int(f[2], &u->age), "bad age");
    NEED(to_int(f[3], &u->retire_age), "bad retire_age");
    NEED(to_int(f[4], &u->life_expectancy), "bad life_expectancy");
    NEED((e = parse_career(f[5])) >= 0, "unknown career");
    u->career = (Career)e;
    NEED(to_double(f[6], &u->monthly_income), "bad monthly_income");
    NEED(to_double(f[7], &u->savings), "bad savings");
    NEED(to_double(f[8], &u->debt), "bad debt");
    NEED(to_double(f[9], &u->monthly_expense), "bad monthly_expense");
    NEED((e = parse_lifestyle(f[10])) >= 0, "unknown lifestyle");
    u->lifestyle = (Lifestyle)e;
    NEED(strlen(f[11]) < DATE_LEN, "saved_at too long");
    strcpy(u->saved_at, f[11]);

    profile_set_defaults(u);
    if (n >= LEGACY_COLS) {
        NEED(to_int(f[12], &u->start_work_age), "bad start_work_age");
        NEED(to_double(f[13], &pct), "bad salary_raise_pct");  u->salary_raise = pct / 100;
        NEED(to_double(f[14], &pct), "bad pvd_employee_pct");  u->pvd_employee = pct / 100;
        NEED(to_double(f[15], &pct), "bad pvd_employer_pct");  u->pvd_employer = pct / 100;
        NEED(to_int(f[16], &u->sso_member), "bad sso_member");
        NEED(to_double(f[17], &u->other_pension), "bad other_pension");
        NEED(to_double(f[18], &u->inheritance_goal), "bad inheritance_goal");
        NEED((e = parse_health(f[19])) >= 0, "unknown health_insurance"); u->health = (HealthLevel)e;
        NEED((e = parse_invest(f[20])) >= 0, "unknown invest_before");    u->invest_before = (InvestStyle)e;
        NEED((e = parse_invest(f[21])) >= 0, "unknown invest_after");     u->invest_after = (InvestStyle)e;
        NEED(to_double(f[22], &pct), "bad inflation_pct");     u->inflation = pct / 100;
    }
    if (n == TOTAL_COLS) {
        NEED(to_double(f[23], &u->retirement_expense), "bad retirement_expense");
    } else if (u->lifestyle == STYLE_CUSTOM) {
        /* Older profiles stored custom retirement spending in monthly_expense. */
        u->retirement_expense = u->monthly_expense;
    }
#undef NEED
    /* validate again after reading: hand edits may break the rules */
    return validate_profile(u, why, whylen);
}

int db_load_all(const char *path, UserProfile *arr, int max, int *bad_lines)
{
    FILE *f = fopen(path, "r");
    char line[LINE_LEN], why[128];
    int line_no = 0, count = 0;

    *bad_lines = 0;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        line_no++;
        if (strchr(line, '\n') == NULL && !feof(f)) {
            int c;
            while ((c = fgetc(f)) != '\n' && c != EOF) { }
            fprintf(stderr, "  [db] line %d skipped: line too long\n", line_no);
            (*bad_lines)++;
            continue;
        }
        if (line_no == 1) strip_bom(line);
        trim(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        if (line_no == 1 && strncmp(line, "user_id,", 8) == 0) continue; /* header */
        if (count >= max) break;
        if (db_parse_line(line, &arr[count], why, sizeof why)) {
            count++;
        } else {
            fprintf(stderr, "  [db] line %d skipped: %s\n", line_no, why);
            (*bad_lines)++;
        }
    }
    fclose(f);
    return count;
}

int db_find(const char *path, int user_id, UserProfile *out)
{
    static UserProfile all[MAX_USERS];
    int bad = 0, i, found = 0;
    int n = db_load_all(path, all, MAX_USERS, &bad);
    /* if an id appears twice (hand edits), the latest line wins */
    for (i = 0; i < n; i++)
        if (all[i].user_id == user_id) { *out = all[i]; found = 1; }
    return found;
}

/* ---------- export / import (moving users between computers) ---------- */

/* These labels keep the export familiar while laying the profile out in the
 * same readable, vertical two-column shape as the supplied workbook. */
static const char *EXPORT_LABELS[TOTAL_COLS] = {
    "User ID", "Name", "Age (years)", "Retirement age (years)",
    "Life expectancy (years)", "Career", "Monthly income (THB)",
    "Savings (THB)", "Debt (THB)", "Monthly expense (THB)", "Lifestyle",
    "Saved at", "Start work age (years)", "Salary raise (%)",
    "Provident fund employee (%)", "Provident fund employer (%)",
    "Social Security member (0/1)", "Other pension (THB/month)",
    "Inheritance goal (THB)", "Health insurance",
    "Investment style before retirement", "Investment style after retirement",
    "Expected inflation (%)", "Custom retirement spending (THB/month)"
};

static void export_values(const UserProfile *u, char values[TOTAL_COLS][64])
{
    snprintf(values[0], 64, "%d", u->user_id);
    snprintf(values[1], 64, "%s", u->name);
    snprintf(values[2], 64, "%d", u->age);
    snprintf(values[3], 64, "%d", u->retire_age);
    snprintf(values[4], 64, "%d", u->life_expectancy);
    snprintf(values[5], 64, "%s", career_name(u->career));
    snprintf(values[6], 64, "%.2f", u->monthly_income);
    snprintf(values[7], 64, "%.2f", u->savings);
    snprintf(values[8], 64, "%.2f", u->debt);
    snprintf(values[9], 64, "%.2f", u->monthly_expense);
    snprintf(values[10], 64, "%s", lifestyle_name(u->lifestyle));
    snprintf(values[11], 64, "%s", u->saved_at);
    snprintf(values[12], 64, "%d", u->start_work_age);
    snprintf(values[13], 64, "%.2f", u->salary_raise * 100);
    snprintf(values[14], 64, "%.2f", u->pvd_employee * 100);
    snprintf(values[15], 64, "%.2f", u->pvd_employer * 100);
    snprintf(values[16], 64, "%d", u->sso_member);
    snprintf(values[17], 64, "%.2f", u->other_pension);
    snprintf(values[18], 64, "%.2f", u->inheritance_goal);
    snprintf(values[19], 64, "%s", health_name(u->health));
    snprintf(values[20], 64, "%s", invest_name(u->invest_before));
    snprintf(values[21], 64, "%s", invest_name(u->invest_after));
    snprintf(values[22], 64, "%.2f", u->inflation * 100);
    snprintf(values[23], 64, "%.2f", u->retirement_expense);
}

void db_write_export(FILE *f, const UserProfile *u)
{
    char values[TOTAL_COLS][64];
    int i;
    export_values(u, values);
    fprintf(f, "Life Quest Profile,1\nField,Value\n");
    fprintf(f, "Section,Personal information\n");
    for (i = 0; i <= 2; i++) fprintf(f, "%s,%s\n", EXPORT_LABELS[i], values[i]);
    fprintf(f, "%s,%s\n", EXPORT_LABELS[5], values[5]);
    fprintf(f, "Section,Retirement plan\n");
    for (i = 3; i <= 4; i++) fprintf(f, "%s,%s\n", EXPORT_LABELS[i], values[i]);
    fprintf(f, "%s,%s\n", EXPORT_LABELS[12], values[12]);
    fprintf(f, "%s,%s\n", EXPORT_LABELS[23], values[23]);
    fprintf(f, "Section,Money and lifestyle\n");
    for (i = 6; i <= 10; i++) fprintf(f, "%s,%s\n", EXPORT_LABELS[i], values[i]);
    fprintf(f, "Section,Savings and benefits\n");
    for (i = 13; i <= 18; i++) fprintf(f, "%s,%s\n", EXPORT_LABELS[i], values[i]);
    fprintf(f, "Section,Health and investing\n");
    for (i = 19; i <= 22; i++) fprintf(f, "%s,%s\n", EXPORT_LABELS[i], values[i]);
    fprintf(f, "Section,Record information\n%s,%s\n",
            EXPORT_LABELS[11], values[11]);
}

static int export_label_index(const char *label)
{
    int i;
    for (i = 0; i < TOTAL_COLS; i++)
        if (strcmp(label, EXPORT_LABELS[i]) == 0) return i;
    return -1;
}

/* Read the readable two-column profile export. Raw database CSV continues to
 * use db_parse_line() below, so existing database and backup files still work. */
static int import_readable_profile(const char *db_path, char *text, ImportReport *rep)
{
    char values[TOTAL_COLS][64] = {{0}}, row[LINE_LEN], why[128];
    char *line = text, *next;
    unsigned long long seen = 0;
    int line_no = 0, i, n;
    UserProfile u;

    while (line && *line) {
        char *f[3];
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        line_no++;
        if (line_no == 1) strip_bom(line);
        trim(line);
        if (line[0] && split_csv(line, f, 3) == 2) {
            int index = export_label_index(f[0]);
            if (index >= 0) {
                if (strlen(f[1]) >= sizeof values[index]) {
                    rep->bad++;
                    if (rep->error_count < IMPORT_MAX_ERRORS)
                        snprintf(rep->errors[rep->error_count++], IMPORT_ERR_LEN,
                                 "line %d skipped: value too long", line_no);
                } else {
                    strcpy(values[index], f[1]);
                    seen |= 1ULL << index;
                }
            }
        }
        line = next;
    }

    /* All core fields are required. Advanced fields are accepted as a group,
     * matching the existing 12- or 23-column import behavior. */
    if ((seen & ((1ULL << CORE_COLS) - 1)) != ((1ULL << CORE_COLS) - 1)) {
        rep->bad = 1;
        snprintf(rep->errors[0], IMPORT_ERR_LEN,
                 "readable profile is missing one or more required fields");
        rep->error_count = 1;
        return 0;
    }
    if ((seen & (((1ULL << TOTAL_COLS) - 1) ^ ((1ULL << CORE_COLS) - 1))) ==
        (((1ULL << TOTAL_COLS) - 1) ^ ((1ULL << CORE_COLS) - 1))) n = TOTAL_COLS;
    else if ((seen & (((1ULL << LEGACY_COLS) - 1) ^ ((1ULL << CORE_COLS) - 1))) ==
             (((1ULL << LEGACY_COLS) - 1) ^ ((1ULL << CORE_COLS) - 1))) n = LEGACY_COLS;
    else n = CORE_COLS;
    row[0] = '\0';
    for (i = 0; i < n; i++) {
        size_t used = strlen(row);
        snprintf(row + used, sizeof row - used, "%s%s", i ? "," : "", values[i]);
    }
    if (!db_parse_line(row, &u, why, sizeof why)) {
        rep->bad = 1;
        snprintf(rep->errors[0], IMPORT_ERR_LEN,
                 "readable profile skipped: %s", why);
        rep->error_count = 1;
        return 0;
    }
    i = db_append(db_path, &u);
    if (i < 0) {
        snprintf(rep->errors[0], IMPORT_ERR_LEN, "could not write %s", db_path);
        rep->error_count = 1;
        return -1;
    }
    rep->count = 1;
    rep->ids[0] = i;
    return 1;
}

int db_export_user(const UserProfile *u, const char *out_path)
{
    FILE *f = fopen(out_path, "w");
    if (!f) return 0;
    db_write_export(f, u);
    return fclose(f) == 0;
}

void db_export_filename(const UserProfile *u, char *buf, size_t len)
{
    char safe[NAME_LEN];
    size_t i, j = 0;
    for (i = 0; u->name[i] && j + 1 < sizeof safe; i++) {
        unsigned char c = (unsigned char)u->name[i];
        if (isalnum(c)) safe[j++] = (char)tolower(c);
        else if (j > 0 && safe[j - 1] != '_') safe[j++] = '_';
    }
    while (j > 0 && safe[j - 1] == '_') j--;
    safe[j] = '\0';
    snprintf(buf, len, "lifequest_%s_%d.csv", j ? safe : "user", u->user_id);
}

int db_import_text(const char *db_path, char *text, ImportReport *rep)
{
    char *line = text, *next, why[128];
    int line_no = 0;
    UserProfile u;

    memset(rep, 0, sizeof *rep);
    strip_bom(text);
    if (strncmp(text, "Life Quest Profile,1", 20) == 0)
        return import_readable_profile(db_path, text, rep);
    while (line && *line) {
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        line_no++;
        if (line_no == 1) strip_bom(line);
        trim(line);
        if (line[0] == '\0' || line[0] == '#') { line = next; continue; }
        if (line_no == 1 && strncmp(line, "user_id,", 8) == 0) { line = next; continue; }
        if (db_parse_line(line, &u, why, sizeof why)) {
            /* new id and date in this database; the rest is kept as it was */
            int id = db_append(db_path, &u);
            if (id < 0) {
                snprintf(rep->errors[rep->error_count < IMPORT_MAX_ERRORS ? rep->error_count : IMPORT_MAX_ERRORS - 1],
                         IMPORT_ERR_LEN, "could not write %s", db_path);
                if (rep->error_count < IMPORT_MAX_ERRORS) rep->error_count++;
                return -1;
            }
            if (rep->count < IMPORT_MAX_IDS) rep->ids[rep->count] = id;
            rep->count++;
        } else {
            rep->bad++;
            if (rep->error_count < IMPORT_MAX_ERRORS)
                snprintf(rep->errors[rep->error_count++], IMPORT_ERR_LEN, "line %d skipped: %s", line_no, why);
        }
        line = next;
    }
    return rep->count;
}

int db_import_file(const char *db_path, const char *in_path, ImportReport *rep)
{
    FILE *f = fopen(in_path, "rb");
    char *text;
    long size;
    size_t got;
    int n;

    memset(rep, 0, sizeof *rep);
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || size > IMPORT_MAX_BYTES) { fclose(f); return -2; }
    rewind(f);
    text = malloc((size_t)size + 1);
    if (!text) { fclose(f); return -1; }
    got = fread(text, 1, (size_t)size, f);
    fclose(f);
    text[got] = '\0';
    n = db_import_text(db_path, text, rep);
    free(text);
    return n;
}
