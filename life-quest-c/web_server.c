/* POSIX sockets are outside C99, so ask the headers for them. */
#define _POSIX_C_SOURCE 200112L
#define _DARWIN_C_SOURCE

#include "web_server.h"
#include "finance.h"
#include "health.h"
#include "planner.h"
#include "report_log.h"
#include "user_db.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#define WEB_ROOT     "web"
#define MAX_HEADER   8192
#define MAX_BODY     (1024 * 1024)   /* room for an imported CSV file */
#define MAX_FIELDS   40
#define KEY_LEN      40
#define VAL_LEN      160

/* ======================================================================
 * Growing text buffer for building responses
 * ====================================================================== */

typedef struct {
    char  *data;
    size_t len, cap;
    int    failed;
} Buf;

static void buf_add(Buf *b, const char *s, size_t n)
{
    if (b->failed) return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 1024;
        char *p;
        while (b->len + n + 1 > cap) cap *= 2;
        p = realloc(b->data, cap);
        if (!p) { b->failed = 1; return; }
        b->data = p;
        b->cap = cap;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void buf_puts(Buf *b, const char *s) { buf_add(b, s, strlen(s)); }

static void buf_printf(Buf *b, const char *fmt, ...)
{
    char small[256];
    va_list ap, ap2;
    int n;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    n = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < 0) { va_end(ap2); b->failed = 1; return; }
    if ((size_t)n < sizeof small) {
        buf_add(b, small, (size_t)n);
    } else {
        char *big = malloc((size_t)n + 1);
        if (!big) { b->failed = 1; va_end(ap2); return; }
        vsnprintf(big, (size_t)n + 1, fmt, ap2);
        buf_add(b, big, (size_t)n);
        free(big);
    }
    va_end(ap2);
}

/* ---------- JSON writing ---------- */

static void json_str(Buf *b, const char *s)
{
    buf_puts(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"')       buf_puts(b, "\\\"");
        else if (c == '\\') buf_puts(b, "\\\\");
        else if (c == '\n') buf_puts(b, "\\n");
        else if (c < 0x20)  buf_printf(b, "\\u%04x", c);
        else                buf_add(b, (const char *)&c, 1); /* UTF-8 passes through */
    }
    buf_puts(b, "\"");
}

/* Each kv_ helper writes  "key":value,  and close() swaps the last comma. */
static void kv_num(Buf *b, const char *k, double v)
{
    if (!(v == v) || v > 1e300 || v < -1e300) v = 0; /* NaN / inf -> 0 */
    buf_printf(b, "\"%s\":%.2f,", k, v);
}
static void kv_int(Buf *b, const char *k, int v) { buf_printf(b, "\"%s\":%d,", k, v); }
static void kv_str(Buf *b, const char *k, const char *v)
{
    buf_printf(b, "\"%s\":", k);
    json_str(b, v);
    buf_puts(b, ",");
}
static void close_with(Buf *b, char ch)
{
    if (!b->failed && b->len > 0 && b->data[b->len - 1] == ',') {
        b->data[b->len - 1] = ch;
    } else {
        char s[2];
        s[0] = ch; s[1] = '\0';
        buf_puts(b, s);
    }
}
#define close_obj(b) close_with((b), '}')
#define close_arr(b) close_with((b), ']')

/* ======================================================================
 * Minimal JSON reader for one flat object: {"key": "text" | number | bool}
 * ====================================================================== */

typedef struct {
    char key[KEY_LEN];
    char val[VAL_LEN];
    int  is_str;
} JField;

static const char *skip_ws(const char *p)
{
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

static void put_utf8(char *out, size_t *o, size_t max, unsigned cp)
{
    unsigned char tmp[3];
    size_t n, i;
    if (cp < 0x80)       { tmp[0] = (unsigned char)cp; n = 1; }
    else if (cp < 0x800) { tmp[0] = (unsigned char)(0xC0 | (cp >> 6));
                           tmp[1] = (unsigned char)(0x80 | (cp & 0x3F)); n = 2; }
    else                 { tmp[0] = (unsigned char)(0xE0 | (cp >> 12));
                           tmp[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
                           tmp[2] = (unsigned char)(0x80 | (cp & 0x3F)); n = 3; }
    for (i = 0; i < n && *o + 1 < max; i++) out[(*o)++] = (char)tmp[i];
}

/* Parse a JSON string starting at the opening quote. Returns pointer after
 * the closing quote, or NULL on error / overflow. */
static const char *read_jstring(const char *p, char *out, size_t max)
{
    size_t o = 0;
    if (*p != '"') return NULL;
    p++;
    while (*p && *p != '"') {
        if (o + 4 >= max) return NULL;
        if (*p == '\\') {
            p++;
            switch (*p) {
            case '"': case '\\': case '/': out[o++] = *p; break;
            case 'n': out[o++] = '\n'; break;
            case 't': out[o++] = '\t'; break;
            case 'r': out[o++] = '\r'; break;
            case 'b': case 'f': out[o++] = ' '; break;
            case 'u': {
                unsigned cp = 0;
                int i;
                for (i = 1; i <= 4; i++) {
                    char c = p[i];
                    cp <<= 4;
                    if (c >= '0' && c <= '9') cp |= (unsigned)(c - '0');
                    else if (c >= 'a' && c <= 'f') cp |= (unsigned)(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') cp |= (unsigned)(c - 'A' + 10);
                    else return NULL;
                }
                if (cp >= 0xD800 && cp <= 0xDFFF) return NULL; /* no emoji pairs */
                put_utf8(out, &o, max, cp);
                p += 4;
                break;
            }
            default: return NULL;
            }
            p++;
        } else {
            out[o++] = *p++;
        }
    }
    if (*p != '"') return NULL;
    out[o] = '\0';
    return p + 1;
}

static int parse_flat_json(const char *p, JField *f, int max, char *err, size_t errlen)
{
    int n = 0;
    p = skip_ws(p);
    if (*p != '{') { snprintf(err, errlen, "body must be a JSON object"); return -1; }
    p = skip_ws(p + 1);
    if (*p == '}') return 0;
    for (;;) {
        if (n >= max) { snprintf(err, errlen, "too many fields"); return -1; }
        p = read_jstring(p, f[n].key, KEY_LEN);
        if (!p) { snprintf(err, errlen, "bad key in JSON"); return -1; }
        p = skip_ws(p);
        if (*p != ':') { snprintf(err, errlen, "expected ':' after \"%s\"", f[n].key); return -1; }
        p = skip_ws(p + 1);
        if (*p == '"') {
            p = read_jstring(p, f[n].val, VAL_LEN);
            if (!p) { snprintf(err, errlen, "bad text for \"%s\"", f[n].key); return -1; }
            f[n].is_str = 1;
        } else {
            size_t o = 0;
            while (*p && (isalnum((unsigned char)*p) || *p == '.' || *p == '-' || *p == '+')) {
                if (o + 1 >= VAL_LEN) { snprintf(err, errlen, "value too long"); return -1; }
                f[n].val[o++] = *p++;
            }
            if (o == 0) { snprintf(err, errlen, "missing value for \"%s\"", f[n].key); return -1; }
            f[n].val[o] = '\0';
            f[n].is_str = 0;
        }
        n++;
        p = skip_ws(p);
        if (*p == ',') { p = skip_ws(p + 1); continue; }
        if (*p == '}') return n;
        snprintf(err, errlen, "expected ',' or '}'");
        return -1;
    }
}

static const JField *jfind(const JField *f, int n, const char *key)
{
    int i;
    for (i = 0; i < n; i++)
        if (strcmp(f[i].key, key) == 0) return &f[i];
    return NULL;
}

/* Read a number field. Returns 1 found+ok, 0 missing, -1 invalid. */
static int jnum(const JField *f, int n, const char *key, double *out)
{
    const JField *x = jfind(f, n, key);
    char *end;
    if (!x || x->val[0] == '\0' || strcmp(x->val, "null") == 0) return 0;
    errno = 0;
    *out = strtod(x->val, &end);
    if (end == x->val || *end != '\0' || errno || *out != *out) return -1;
    return 1;
}

static int jint(const JField *f, int n, const char *key, int *out)
{
    double d;
    int r = jnum(f, n, key, &d);
    if (r != 1) return r;
    if (d != floor(d) || d < -1e9 || d > 1e9) return -1;
    *out = (int)d;
    return 1;
}

static int jbool(const JField *f, int n, const char *key)
{
    const JField *x = jfind(f, n, key);
    return x && (strcmp(x->val, "true") == 0 || strcmp(x->val, "1") == 0);
}

/* ======================================================================
 * HTTP helpers
 * ====================================================================== */

static int send_all(int fd, const char *data, size_t len)
{
    while (len > 0) {
        ssize_t w = send(fd, data, len, 0);
        if (w < 0) { if (errno == EINTR) continue; return 0; }
        data += w;
        len -= (size_t)w;
    }
    return 1;
}

static const char *status_text(int code)
{
    switch (code) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 500: return "Internal Server Error";
    default:  return "Error";
    }
}

static void respond_ex(int fd, int code, const char *type, const char *extra,
                       const char *body, size_t len)
{
    char head[768];
    int n = snprintf(head, sizeof head,
                     "HTTP/1.1 %d %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %lu\r\n"
                     "Cache-Control: no-store\r\n"
                     "X-Content-Type-Options: nosniff\r\n"
                     "%s"
                     "Connection: close\r\n\r\n",
                     code, status_text(code), type, (unsigned long)len, extra ? extra : "");
    if (n < 0 || (size_t)n >= sizeof head) return;
    if (send_all(fd, head, (size_t)n) && len > 0) send_all(fd, body, len);
}

static void respond(int fd, int code, const char *type, const char *body, size_t len)
{
    respond_ex(fd, code, type, NULL, body, len);
}

static void respond_buf(int fd, int code, Buf *b)
{
    if (b->failed) {
        const char *e = "{\"error\":\"out of memory\"}";
        respond(fd, 500, "application/json", e, strlen(e));
    } else {
        respond(fd, code, "application/json; charset=utf-8", b->data ? b->data : "", b->len);
    }
}

static void respond_error(int fd, int code, const char *msg)
{
    Buf b = {0, 0, 0, 0};
    buf_puts(&b, "{");
    kv_str(&b, "error", msg);
    close_obj(&b);
    respond_buf(fd, code, &b);
    free(b.data);
}

/* ======================================================================
 * API handlers
 * ====================================================================== */

static const char *CAREER_LABEL[]    = {"Government officer", "Private company", "Freelance", "Other"};
static const char *LIFESTYLE_LABEL[] = {"Simple", "Comfortable", "Luxury", "Custom"};
static const char *HEALTH_LABEL[]    = {"None", "Basic (covers ~60% of a major illness)", "Premium (covers ~90%)"};
static const char *INVEST_LABEL[]    = {"Conservative", "Balanced", "Aggressive"};

static void api_options(int fd)
{
    static const double COST[] = {COST_SIMPLE, COST_COMFORTABLE, COST_LUXURY, 0};
    Buf b = {0, 0, 0, 0};
    int i;

    buf_puts(&b, "{\"careers\":[");
    for (i = 0; i < CAREER_COUNT; i++) {
        buf_puts(&b, "{");
        kv_str(&b, "value", career_name((Career)i));
        kv_str(&b, "label", CAREER_LABEL[i]);
        close_obj(&b); buf_puts(&b, ",");
    }
    close_arr(&b);
    buf_puts(&b, ",\"lifestyles\":[");
    for (i = 0; i < STYLE_COUNT; i++) {
        buf_puts(&b, "{");
        kv_str(&b, "value", lifestyle_name((Lifestyle)i));
        kv_str(&b, "label", LIFESTYLE_LABEL[i]);
        kv_num(&b, "monthly", COST[i]);
        close_obj(&b); buf_puts(&b, ",");
    }
    close_arr(&b);
    buf_puts(&b, ",\"health\":[");
    for (i = 0; i < HEALTH_COUNT; i++) {
        buf_puts(&b, "{");
        kv_str(&b, "value", health_name((HealthLevel)i));
        kv_str(&b, "label", HEALTH_LABEL[i]);
        close_obj(&b); buf_puts(&b, ",");
    }
    close_arr(&b);
    buf_puts(&b, ",\"invest\":[");
    for (i = 0; i < INVEST_COUNT; i++) {
        buf_puts(&b, "{");
        kv_str(&b, "value", invest_name((InvestStyle)i));
        kv_str(&b, "label", INVEST_LABEL[i]);
        kv_num(&b, "return_pct", style_return((InvestStyle)i) * 100);
        kv_num(&b, "volatility_pct", style_volatility((InvestStyle)i) * 100);
        kv_num(&b, "typical_pct", style_median_return((InvestStyle)i) * 100);
        close_obj(&b); buf_puts(&b, ",");
    }
    close_arr(&b);
    buf_puts(&b, ",\"defaults\":{");
    kv_num(&b, "inflation_pct", DEFAULT_INFLATION * 100);
    kv_num(&b, "medical_inflation_pct", MEDICAL_INFLATION * 100);
    kv_num(&b, "salary_raise_pct", DEFAULT_SALARY_RAISE * 100);
    kv_num(&b, "pvd_rate_pct", DEFAULT_PVD_RATE * 100);
    kv_int(&b, "mc_runs", MC_RUNS);
    close_obj(&b);
    buf_puts(&b, "}");
    respond_buf(fd, 200, &b);
    free(b.data);
}

static void api_users(int fd)
{
    static UserProfile all[MAX_USERS];
    Buf b = {0, 0, 0, 0};
    int bad = 0, i, n = db_load_all(DB_FILE, all, MAX_USERS, &bad);

    buf_puts(&b, "{\"users\":[");
    for (i = 0; i < n; i++) {
        buf_puts(&b, "{");
        kv_int(&b, "user_id", all[i].user_id);
        kv_str(&b, "name", all[i].name);
        kv_int(&b, "age", all[i].age);
        kv_int(&b, "retire_age", all[i].retire_age);
        kv_str(&b, "career", career_name(all[i].career));
        kv_str(&b, "lifestyle", lifestyle_name(all[i].lifestyle));
        kv_str(&b, "saved_at", all[i].saved_at);
        close_obj(&b); buf_puts(&b, ",");
    }
    close_arr(&b);
    buf_puts(&b, ",");
    kv_int(&b, "bad_lines", bad);
    kv_int(&b, "database_exists", n >= 0);
    close_obj(&b);
    respond_buf(fd, 200, &b);
    free(b.data);
}

static void write_profile(Buf *b, const UserProfile *u)
{
    buf_puts(b, "{");
    kv_int(b, "user_id", u->user_id);
    kv_str(b, "name", u->name);
    kv_int(b, "age", u->age);
    kv_int(b, "retire_age", u->retire_age);
    kv_int(b, "life_expectancy", u->life_expectancy);
    kv_str(b, "career", career_name(u->career));
    kv_num(b, "monthly_income", u->monthly_income);
    kv_num(b, "savings", u->savings);
    kv_num(b, "debt", u->debt);
    kv_num(b, "monthly_expense", u->monthly_expense);
    kv_str(b, "lifestyle", lifestyle_name(u->lifestyle));
    kv_num(b, "retirement_expense", u->retirement_expense);
    kv_str(b, "saved_at", u->saved_at);
    kv_int(b, "start_work_age", u->start_work_age);
    kv_num(b, "salary_raise_pct", u->salary_raise * 100);
    kv_num(b, "pvd_employee_pct", u->pvd_employee * 100);
    kv_num(b, "pvd_employer_pct", u->pvd_employer * 100);
    kv_int(b, "sso_member", u->sso_member);
    kv_num(b, "other_pension", u->other_pension);
    kv_num(b, "inheritance_goal", u->inheritance_goal);
    kv_str(b, "health_insurance", health_name(u->health));
    kv_str(b, "invest_before", invest_name(u->invest_before));
    kv_str(b, "invest_after", invest_name(u->invest_after));
    kv_num(b, "insurance_pays_pct", health_coverage(u->health) * 100);
    kv_num(b, "inflation_pct", u->inflation * 100);
    close_obj(b);
}

static void write_result(Buf *b, const PlanResult *r)
{
    int i;
    buf_puts(b, "{");
    kv_int(b, "years_to_retire", r->years_to_retire);
    kv_int(b, "retire_years", r->retire_years);
    kv_num(b, "living_today", r->living_today);
    kv_num(b, "living_at_retire", r->living_at_retire);
    kv_num(b, "health_at_retire", r->health_at_retire);
    kv_num(b, "gov_pension", r->gov_pension);
    kv_num(b, "sso_pension", r->sso_pension);
    kv_num(b, "other_pension", r->other_pension);
    kv_num(b, "pension_tax", r->pension_tax);
    kv_num(b, "pension_tax_65", r->pension_tax_65);
    kv_num(b, "take_home", r->take_home);
    kv_num(b, "pvd_lump", r->pvd_lump);
    kv_num(b, "illness_reserve", r->illness_reserve);
    buf_puts(b, "\"illness_items\":[");
    for (i = 0; i < ILLNESS_COUNT; i++) {
        const IllnessRisk *ir = illness_risk(i);
        buf_puts(b, "{");
        kv_str(b, "name", ir->name);
        kv_str(b, "name_th", ir->name_th);
        kv_num(b, "cost_today", ir->cost_today);
        kv_num(b, "bill_at_retire", r->illness_bill[i]);
        kv_num(b, "chance_pct", ir->chance * 100);
        kv_num(b, "reserve", r->illness_item[i]);
        close_obj(b); buf_puts(b, ",");
    }
    close_arr(b);
    buf_puts(b, ",");
    kv_num(b, "inheritance_at_end", r->inheritance_at_end);
    kv_num(b, "current_income_tax", r->current_income_tax);
    kv_num(b, "target_fund", r->target_fund);
    kv_num(b, "projected_fund", r->projected_fund);
    kv_num(b, "gap", r->gap);
    kv_num(b, "plan_fixed", r->plan_fixed);
    kv_num(b, "plan_stepup", r->plan_stepup);
    kv_num(b, "plan_safe", r->plan_safe);
    kv_num(b, "success_nothing", r->success_nothing * 100);
    kv_num(b, "success_fixed", r->success_fixed * 100);
    kv_num(b, "success_stepup", r->success_stepup * 100);
    kv_num(b, "success_safe", r->success_safe * 100);
    kv_num(b, "coverage", r->coverage * 100);
    kv_num(b, "readiness", r->readiness);
    kv_str(b, "rank_title", r->rank_title);
    buf_puts(b, "\"tips\":[");
    for (i = 0; i < r->tip_count; i++) { json_str(b, r->tips[i]); buf_puts(b, ","); }
    close_arr(b);
    buf_puts(b, ",\"years\":[");
    for (i = 0; i < r->year_count; i++) {
        const YearRow *y = &r->years[i];
        buf_puts(b, "{");
        kv_int(b, "age", y->age);
        kv_int(b, "retired", y->retired);
        kv_num(b, "contribution", y->contribution);
        kv_num(b, "withdrawal", y->withdrawal);
        kv_num(b, "end_plan", y->end_plan);
        kv_num(b, "end_nothing", y->end_nothing);
        close_obj(b); buf_puts(b, ",");
    }
    close_arr(b);
    buf_puts(b, "}");
}

/* calculate, log, and send {"saved_id":..,"user":{..},"result":{..}} */
static void send_plan(int fd, const UserProfile *u, int saved_id)
{
    static PlanResult r;
    char err[128];
    Buf b = {0, 0, 0, 0};

    if (!calculate_plan(u, &r, err, sizeof err)) { respond_error(fd, 400, err); return; }
    log_result(LOG_FILE, u, &r);
    buf_puts(&b, "{");
    if (saved_id > 0) kv_int(&b, "saved_id", saved_id);
    else buf_puts(&b, "\"saved_id\":null,");
    buf_puts(&b, "\"user\":");
    write_profile(&b, u);
    buf_puts(&b, ",\"result\":");
    write_result(&b, &r);
    buf_puts(&b, "}");
    respond_buf(fd, 200, &b);
    free(b.data);
}

static void api_plan_get(int fd, const char *query)
{
    static UserProfile u;
    const char *p = query ? strstr(query, "id=") : NULL;
    char *end;
    long id;
    if (!p) { respond_error(fd, 400, "missing ?id="); return; }
    id = strtol(p + 3, &end, 10);
    if (end == p + 3 || (*end != '\0' && *end != '&') || id <= 0) { respond_error(fd, 400, "bad id"); return; }
    if (!db_find(DB_FILE, (int)id, &u)) { respond_error(fd, 404, "user not found in database"); return; }
    send_plan(fd, &u, 0);
}

/* GET /api/profile?id=N : saved profile fields for the formatted workbook. */
static void api_profile(int fd, const char *query)
{
    static UserProfile u;
    const char *p = query ? strstr(query, "id=") : NULL;
    char *end;
    long id;
    Buf b = {0, 0, 0, 0};
    if (!p) { respond_error(fd, 400, "missing ?id="); return; }
    id = strtol(p + 3, &end, 10);
    if (end == p + 3 || (*end != '\0' && *end != '&') || id <= 0) { respond_error(fd, 400, "bad id"); return; }
    if (!db_find(DB_FILE, (int)id, &u)) { respond_error(fd, 404, "user not found in database"); return; }
    write_profile(&b, &u);
    respond_buf(fd, 200, &b);
    free(b.data);
}

static void api_plan_post(int fd, const char *body)
{
    static JField f[MAX_FIELDS];
    static UserProfile u, reloaded;
    char err[160];
    const JField *x;
    double d;
    int n, e, r;

    n = parse_flat_json(body, f, MAX_FIELDS, err, sizeof err);
    if (n < 0) { respond_error(fd, 400, err); return; }
    memset(&u, 0, sizeof u);

#define REQ_INT(key, dst) do { if (jint(f, n, key, &(dst)) != 1) { \
        snprintf(err, sizeof err, "\"%s\" must be a whole number", key); respond_error(fd, 400, err); return; } } while (0)
#define REQ_NUM(key, dst) do { if (jnum(f, n, key, &(dst)) != 1) { \
        snprintf(err, sizeof err, "\"%s\" must be a number", key); respond_error(fd, 400, err); return; } } while (0)
#define OPT_INT(key, dst) do { if (jint(f, n, key, &(dst)) < 0) { \
        snprintf(err, sizeof err, "\"%s\" must be a whole number", key); respond_error(fd, 400, err); return; } } while (0)
#define OPT_NUM(key, dst) do { if (jnum(f, n, key, &(dst)) < 0) { \
        snprintf(err, sizeof err, "\"%s\" must be a number", key); respond_error(fd, 400, err); return; } } while (0)
#define OPT_PCT(key, dst) do { r = jnum(f, n, key, &d); if (r < 0) { \
        snprintf(err, sizeof err, "\"%s\" must be a number", key); respond_error(fd, 400, err); return; } \
        if (r == 1) (dst) = d / 100.0; } while (0)
#define ENUM(key, parser, dst, type, required) do { x = jfind(f, n, key); \
        if (x && x->val[0]) { if ((e = parser(x->val)) < 0) { \
            snprintf(err, sizeof err, "unknown %s \"%.60s\"", key, x->val); respond_error(fd, 400, err); return; } \
            (dst) = (type)e; } \
        else if (required) { snprintf(err, sizeof err, "\"%s\" is required", key); respond_error(fd, 400, err); return; } } while (0)

    x = jfind(f, n, "name");
    if (!x || !x->is_str || x->val[0] == '\0') { respond_error(fd, 400, "\"name\" is required"); return; }
    if (strlen(x->val) >= NAME_LEN) { respond_error(fd, 400, "name is too long"); return; }
    strcpy(u.name, x->val);
    REQ_INT("age", u.age);
    REQ_INT("retire_age", u.retire_age);
    REQ_INT("life_expectancy", u.life_expectancy);
    ENUM("career", parse_career, u.career, Career, 1);
    REQ_NUM("monthly_income", u.monthly_income);
    REQ_NUM("monthly_expense", u.monthly_expense);
    OPT_NUM("savings", u.savings);
    OPT_NUM("debt", u.debt);
    ENUM("lifestyle", parse_lifestyle, u.lifestyle, Lifestyle, 1);

    profile_set_defaults(&u);   /* depends on age and career */
    OPT_INT("start_work_age", u.start_work_age);
    OPT_PCT("salary_raise_pct", u.salary_raise);
    OPT_PCT("pvd_employee_pct", u.pvd_employee);
    OPT_PCT("pvd_employer_pct", u.pvd_employer);
    OPT_INT("sso_member", u.sso_member);
    OPT_NUM("other_pension", u.other_pension);
    OPT_NUM("inheritance_goal", u.inheritance_goal);
    if (jfind(f, n, "retirement_expense")) {
        OPT_NUM("retirement_expense", u.retirement_expense);
    } else if (u.lifestyle == STYLE_CUSTOM) {
        u.retirement_expense = u.monthly_expense; /* older API clients */
    }
    ENUM("health_insurance", parse_health, u.health, HealthLevel, 0);
    ENUM("invest_before", parse_invest, u.invest_before, InvestStyle, 0);
    ENUM("invest_after", parse_invest, u.invest_after, InvestStyle, 0);
    OPT_PCT("inflation_pct", u.inflation);
#undef REQ_INT
#undef REQ_NUM
#undef OPT_INT
#undef OPT_NUM
#undef OPT_PCT
#undef ENUM

    if (!validate_profile(&u, err, sizeof err)) { respond_error(fd, 400, err); return; }

    if (jbool(f, n, "save")) {
        /* same pipeline as the console: append, then read back from the file */
        int id = db_append(DB_FILE, &u);
        if (id < 0) { respond_error(fd, 500, "could not write the database file"); return; }
        if (!db_find(DB_FILE, id, &reloaded)) { respond_error(fd, 500, "saved user could not be read back"); return; }
        send_plan(fd, &reloaded, id);
    } else {
        snprintf(u.saved_at, DATE_LEN, "not saved");
        send_plan(fd, &u, 0);
    }
}

/* GET /api/export?id=N : the user as a CSV file to save */
static void api_export(int fd, const char *query)
{
    static UserProfile u;
    const char *p = query ? strstr(query, "id=") : NULL;
    char *end, fname[160], extra[256];
    long id;
    Buf b = {0, 0, 0, 0};

    if (!p) { respond_error(fd, 400, "missing ?id="); return; }
    id = strtol(p + 3, &end, 10);
    if (end == p + 3 || (*end != '\0' && *end != '&') || id <= 0) { respond_error(fd, 400, "bad id"); return; }
    if (!db_find(DB_FILE, (int)id, &u)) { respond_error(fd, 404, "user not found in database"); return; }
    {
        /* Keep web and console downloads in the same readable format. */
        FILE *tmp = tmpfile();
        char chunk[512];
        size_t got;
        if (!tmp) { respond_error(fd, 500, "cannot build the file"); return; }
        db_write_export(tmp, &u);
        rewind(tmp);
        while ((got = fread(chunk, 1, sizeof chunk, tmp)) > 0) buf_add(&b, chunk, got);
        fclose(tmp);
    }
    db_export_filename(&u, fname, sizeof fname);
    snprintf(extra, sizeof extra, "Content-Disposition: attachment; filename=\"%s\"\r\n", fname);
    if (b.failed) respond_error(fd, 500, "out of memory");
    else respond_ex(fd, 200, "text/csv; charset=utf-8", extra, b.data, b.len);
    free(b.data);
}

/* POST /api/import : body is a CSV file (an export or a whole database).
 * Valid users are appended to the database with new ids. */
static void api_import(int fd, char *body)
{
    static ImportReport rep;
    Buf b = {0, 0, 0, 0};
    int i, n = db_import_text(DB_FILE, body, &rep);

    buf_puts(&b, "{");
    kv_int(&b, "imported", rep.count);
    kv_int(&b, "bad_lines", rep.bad);
    buf_puts(&b, "\"ids\":[");
    for (i = 0; i < rep.count && i < IMPORT_MAX_IDS; i++) buf_printf(&b, "%d,", rep.ids[i]);
    close_arr(&b);
    buf_puts(&b, ",\"errors\":[");
    for (i = 0; i < rep.error_count; i++) { json_str(&b, rep.errors[i]); buf_puts(&b, ","); }
    close_arr(&b);
    close_obj(&b);
    respond_buf(fd, n < 0 ? 500 : (rep.count == 0 ? 400 : 200), &b);
    free(b.data);
}

/* ======================================================================
 * Static files
 * ====================================================================== */

static const char *content_type(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (!dot) return "application/octet-stream";
    if (strcmp(dot, ".html") == 0) return "text/html; charset=utf-8";
    if (strcmp(dot, ".css") == 0)  return "text/css; charset=utf-8";
    if (strcmp(dot, ".js") == 0)   return "text/javascript; charset=utf-8";
    if (strcmp(dot, ".svg") == 0)  return "image/svg+xml";
    if (strcmp(dot, ".png") == 0)  return "image/png";
    if (strcmp(dot, ".ico") == 0)  return "image/x-icon";
    if (strcmp(dot, ".json") == 0) return "application/json";
    return "application/octet-stream";
}

/* Only plain relative paths under web/: letters, digits, - _ . /
 * and no "..", no hidden files, no empty segments. */
static int safe_path(const char *p)
{
    const char *c;
    if (p[0] != '/') return 0;
    if (strstr(p, "..") || strstr(p, "//") || strstr(p, "/.")) return 0;
    for (c = p; *c; c++)
        if (!(isalnum((unsigned char)*c) || *c == '-' || *c == '_' || *c == '.' || *c == '/')) return 0;
    return strlen(p) < 200;
}

static void serve_static(int fd, const char *path)
{
    char full[256];
    struct stat st;
    FILE *f;
    char *data;
    size_t got;

    if (strcmp(path, "/") == 0) path = "/index.html";
    if (!safe_path(path)) { respond_error(fd, 403, "forbidden path"); return; }
    snprintf(full, sizeof full, "%s%s", WEB_ROOT, path);
    if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) { respond_error(fd, 404, "not found"); return; }
    if (st.st_size > 5 * 1024 * 1024) { respond_error(fd, 403, "file too large"); return; }
    f = fopen(full, "rb");
    if (!f) { respond_error(fd, 404, "not found"); return; }
    data = malloc((size_t)st.st_size + 1);
    if (!data) { fclose(f); respond_error(fd, 500, "out of memory"); return; }
    got = fread(data, 1, (size_t)st.st_size, f);
    fclose(f);
    respond(fd, 200, content_type(full), data, got);
    free(data);
}

/* ======================================================================
 * Request loop
 * ====================================================================== */

static const char *find_header(const char *headers, const char *name)
{
    size_t n = strlen(name);
    const char *p = headers;
    while ((p = strstr(p, "\r\n")) != NULL) {
        size_t i;
        p += 2;
        for (i = 0; i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)name[i]); i++) { }
        if (i == n && p[n] == ':') return skip_ws(p + n + 1);
    }
    return NULL;
}

static void handle_client(int fd)
{
    static char req[MAX_HEADER + MAX_BODY + 1];
    char method[8], target[512], *path, *query, *body, *hdr_end;
    size_t len = 0, head_len, want;
    long clen = 0;
    const char *cl;

    /* read until the end of the headers */
    for (;;) {
        ssize_t r = recv(fd, req + len, MAX_HEADER - len, 0);
        if (r <= 0) return;
        len += (size_t)r;
        req[len] = '\0';
        if ((hdr_end = strstr(req, "\r\n\r\n")) != NULL) break;
        if (len >= MAX_HEADER) { respond_error(fd, 413, "headers too large"); return; }
    }
    head_len = (size_t)(hdr_end - req) + 4;

    if (sscanf(req, "%7s %511s", method, target) != 2) { respond_error(fd, 400, "bad request line"); return; }

    cl = find_header(req, "Content-Length");
    if (cl) {
        char *end;
        clen = strtol(cl, &end, 10);
        if (clen < 0) { respond_error(fd, 400, "bad Content-Length"); return; }
        if (clen > MAX_BODY) { respond_error(fd, 413, "body too large"); return; }
    }
    want = head_len + (size_t)clen;
    while (len < want) {
        ssize_t r = recv(fd, req + len, want - len, 0);
        if (r <= 0) return;
        len += (size_t)r;
    }
    req[want] = '\0';
    body = req + head_len;

    path = target;
    query = strchr(target, '?');
    if (query) *query++ = '\0';

    printf("  %s %s%s%s\n", method, path, query ? "?" : "", query ? query : "");
    fflush(stdout);

    if (strcmp(path, "/api/options") == 0) {
        if (strcmp(method, "GET") == 0) api_options(fd);
        else respond_error(fd, 405, "use GET");
    } else if (strcmp(path, "/api/users") == 0) {
        if (strcmp(method, "GET") == 0) api_users(fd);
        else respond_error(fd, 405, "use GET");
    } else if (strcmp(path, "/api/plan") == 0) {
        if (strcmp(method, "POST") == 0) api_plan_post(fd, body);
        else if (strcmp(method, "GET") == 0) api_plan_get(fd, query);
        else respond_error(fd, 405, "use GET or POST");
    } else if (strcmp(path, "/api/profile") == 0) {
        if (strcmp(method, "GET") == 0) api_profile(fd, query);
        else respond_error(fd, 405, "use GET");
    } else if (strcmp(path, "/api/export") == 0) {
        if (strcmp(method, "GET") == 0) api_export(fd, query);
        else respond_error(fd, 405, "use GET");
    } else if (strcmp(path, "/api/import") == 0) {
        if (strcmp(method, "POST") == 0) api_import(fd, body);
        else respond_error(fd, 405, "use POST");
    } else if (strncmp(path, "/api/", 5) == 0) {
        respond_error(fd, 404, "unknown API route");
    } else if (strcmp(method, "GET") == 0) {
        serve_static(fd, path);
    } else {
        respond_error(fd, 405, "method not allowed");
    }
}

int web_serve(int port, int public)
{
    int srv, yes = 1;
    struct sockaddr_in addr;

    signal(SIGPIPE, SIG_IGN); /* a closed browser tab must not kill the server */

    srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);

    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    /* this computer only, unless asked to be reachable from outside */
    addr.sin_addr.s_addr = htonl(public ? INADDR_ANY : INADDR_LOOPBACK);

    if (bind(srv, (struct sockaddr *)&addr, sizeof addr) < 0) { perror("bind"); close(srv); return 1; }
    if (listen(srv, 16) < 0) { perror("listen"); close(srv); return 1; }

    if (public) printf("\n  Life Quest web demo listening on all interfaces, port %d\n", port);
    else printf("\n  Life Quest web demo running at http://localhost:%d\n", port);
    printf("  Serving files from ./%s, database %s. Press Ctrl+C to stop.\n\n", WEB_ROOT, DB_FILE);
    fflush(stdout);

    for (;;) {
        struct timeval tv;
        int fd = accept(srv, NULL, NULL);
        if (fd < 0) { if (errno == EINTR) continue; perror("accept"); continue; }
        tv.tv_sec = 5;      /* a slow client cannot hold the server forever */
        tv.tv_usec = 0;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        handle_client(fd);
        /* finish politely: stop sending, then drain anything the client is
         * still uploading (e.g. a rejected oversize body) so it gets our reply */
        shutdown(fd, SHUT_WR);
        {
            char sink[4096];
            size_t drained = 0;
            ssize_t r;
            while (drained < 256 * 1024 && (r = recv(fd, sink, sizeof sink, 0)) > 0) drained += (size_t)r;
        }
        close(fd);
    }
}
