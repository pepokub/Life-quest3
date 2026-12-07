# Life Quest: Retire Your Dream (prototype)

A console retirement planner written in C99 with a CSV user database.
It answers three questions: how much you need on retirement day, how much
you will have if nothing changes, and how much to save each month (fixed,
step-up and 90%-safe plans, with Monte Carlo success rates). The result is
also given as a readiness percentage.

## Build and run

```bash
make            # gcc -std=c99 -Wall -Wextra -pedantic, no warnings
./retire_planner              # interactive menu
./retire_planner --list       # list saved users
./retire_planner --plan 1     # calculate saved user 1
./retire_planner --web        # web demo at http://localhost:8080 (or: make web)
./retire_planner --serve      # host the web demo for others (all interfaces, port $PORT or 8080)
./retire_planner --export 1 jaja.csv   # save user 1 to a file
./retire_planner --import jaja.csv     # add the users in a file to this computer's database
```

Run the web server from the project folder: it serves files from `web/`
and uses the same `user_database.csv` as the console.

`--web` listens on 127.0.0.1 only (this computer). `--serve` listens on all
interfaces so other people can reach it: use it on a hosting service or to
let classmates on the same Wi-Fi open `http://<your-ip>:8080`.

## Deploy the C web server

The repo includes a `Dockerfile` (builds with gcc, runs `./retire_planner --serve`)
and a `render.yaml`.

- **Docker anywhere:** `docker build -t life-quest .` then `docker run -p 8080:8080 life-quest`.
- **Render.com (free):** push the folder to GitHub, then on Render choose
  New > Web Service (or Blueprint), pick the repo, runtime Docker. Render sets
  `$PORT`, and the server reads it.
- **Any Linux server:** `make && PORT=8080 ./retire_planner --serve`.

On a hosted server everyone shares one `user_database.csv`, and free hosts wipe
it on every redeploy or restart. Users should keep their own copy with Export.

## Pipeline

1. **Input**: `console_ui.c` reads each field with `fgets` + `strtol`/`strtod` and rejects bad values.
2. **Save**: `db_append()` appends the user to `user_database.csv` (`fopen "a"`) and writes the header when the file is new.
3. **Read back**: `db_find()` re-reads the file (`fopen "r"`), parses each line and validates it again. Bad hand-edited lines are reported by line number and skipped.
4. **Calculate**: `calculate_plan()` runs the modules, the dashboard is printed and a summary line is appended to `plan_results.log`.

## Moving to another computer (export / import)

The database lives in `user_database.csv` on one computer. To continue on another one:

1. **Export** the user to a file: console menu `[4]`, `--export ID FILE`, the **Export to file** button in the web demo, or the same button on the shareable link.
2. Copy the file to the other computer (USB, email, cloud drive).
3. **Import** it: console menu `[5]`, `--import FILE`, or **Import from file** in the web demo or on the link.

The web demo downloads a formatted Excel workbook (`.xlsx`) with section bands, readable column widths, and number formats. Its importer accepts that workbook, the supplied Thai-labeled profile workbook, readable two-column CSV files, and the previous raw database CSV format. The console keeps using CSV exports; the old CSV export files and a whole `user_database.csv` remain importable. Code: `profileXlsx()` and `xlsxToCsv()` in `web/app.js`, plus `db_import_file()` and `db_import_text()` in `user_db.c`.

## Database format

The first 12 columns are the core format from the proposal. A hand-written
line with only these 12 columns works: the advanced fields are filled with defaults.

```
user_id,name,age,retire_age,life_expectancy,career,monthly_income,savings,debt,monthly_expense,lifestyle,saved_at
```

These 12 optional columns follow (percentages are written as numbers, so 4.00 means 4%):
`start_work_age, salary_raise_pct, pvd_employee_pct, pvd_employer_pct, sso_member, other_pension, inheritance_goal, health_insurance, invest_before, invest_after, inflation_pct, retirement_expense`

## Modules

| File | Role | Purpose |
|---|---|---|
| `planner_types.h` | 1 | Shared structs, enums and assumptions |
| `user_db.h/.c` | 1 | Validation, CSV append/read/parse |
| `planner.h/.c` | 1 | `calculate_plan()` pipeline, year-by-year table |
| `simulation.h/.c` | 1 | 2,000 Monte Carlo scenarios, 90%-safe saving |
| `finance.h/.c` | 2 | Growth, annuities, fixed/step-up plans, Thai income tax |
| `welfare.h/.c` | 2 | Government pension, SSO Section 33, provident fund |
| `health.h/.c` | 2 | Medical costs, major-illness reserve |
| `rank.h/.c` | 2 | Readiness % (60% coverage + 40% success chance) and rank |
| `console_ui.h/.c`, `retire_planner.c` | 3 | Menus, input, dashboard |
| `web_server.h/.c`, `web/` | 3 | HTTP server in C, JSON API, web demo |
| `advice.h/.c`, `report_log.h/.c` | 4 | Up to 12 tips, result log |

## Model notes

- **Spending:** set by lifestyle (20k / 45k / 100k THB per month in today's money), grown by inflation. A custom lifestyle uses its separate custom retirement spending amount; current monthly expenses remain available for today's budget advice. Health costs grow at 5% medical inflation, and an expected major-illness cost (30% chance of a 1M THB bill, minus what insurance covers) is set aside on retirement day.
- **Government pension:** last-60-month average salary x years / 50, capped at 70%. It needs 10+ years of service, plus either age 50+ or 25+ years of service.
- **Social Security (Section 33):** 20% of the average insured wage of the last 60 months, plus 1.5% per year beyond 15 years. It needs 15+ years, starts at 55 and is tax-free. The wage ceiling follows the published steps: 15,000 before 2026, 17,500 for 2026-28, 20,000 for 2029-31 and 23,000 from 2032. `PLAN_START_YEAR` (2026) is "today".
- **Provident fund:** you and your employer pay a % of salary each month. It is invested like your savings and taken as a lump sum at retirement (tax-free from age 55).
- **Income tax:** salary and pension income get the 50% (max 100,000) expense deduction and the 60,000 personal allowance. Today's tax also deducts Social Security and provident fund contributions. From age 65 the first 190,000 THB a year is exempt.
- **Pensions** are fixed THB amounts (not raised with inflation). A year where pensions are larger than costs adds the surplus to savings.
- **Returns:** conservative 3% (sd 4%), balanced 5.5% (sd 9%), aggressive 7.5% (sd 15%) on average. The target, plans and year table use the *typical* (median) growth, average − sd²/2. That puts the fixed plan near the middle of the 2,000 Monte Carlo scenarios (~50% success), and the 90%-safe plan covers bad markets.
- **Debt** is taken off savings on day one.
- **Placeholder assumptions** (health costs, illness risk, returns) are in `planner_types.h`, `finance.c` and `health.c`.
- These are estimates for learning only, not financial advice.

## Tests

```bash
make test
```

`tests/test_calc.c` checks 69 hand-worked examples: tax brackets and the 65+ exemption, savings-plan formulas, Social Security caps and pension, government pension rules, provident fund, the health reserve breakdown, end-to-end plan consistency, the CSV round trip with bad lines, and export/import between two databases.

## Web API

The server listens on 127.0.0.1 only and handles one request at a time.

| Route | What it does |
|---|---|
| `GET /api/options` | Careers, lifestyles, insurance levels, investment styles and defaults for the form |
| `GET /api/users` | Users in `user_database.csv`, plus the number of bad lines skipped |
| `GET /api/plan?id=N` | Load saved user N from the file and calculate |
| `POST /api/plan` | JSON body with the CSV column names (percentages as numbers). With `"save": true` the user is appended to the database and read back before calculating, the same as the console |
| `GET /api/profile?id=N` | Profile N as JSON for the formatted Excel download |
| `POST /api/import` | Body is a CSV file (an export or a whole database); its valid users are added with new ids. Reply lists new ids and skipped lines |
| `GET /...` | Static files from `web/`. Paths with `..`, hidden files or unusual characters are refused |

Example:

```bash
curl -X POST localhost:8080/api/plan -d '{"name":"Jaja","age":19,"retire_age":60,"life_expectancy":85,"career":"private","monthly_income":35000,"monthly_expense":18000,"savings":50000,"lifestyle":"comfortable"}'
```

Errors come back as `{"error":"..."}` with status 400, 404 or 413.

## Shareable web version

Friends can try the planner at the link without installing anything:
https://claude.ai/artifact/EbrurqPTZbeAjb3H2b6c7F (private until you share it from the page's Share menu).

The C program is the real project. The shareable page runs a JavaScript copy of the same calculation (`share/calc.js`), checked against the C server so the numbers match.

| File | Purpose |
|---|---|
| `share/calc.js` | JavaScript port of the C modules (same formulas, same Monte Carlo random numbers) |
| `share/template.html` | The page's layout, style and screen code |
| `share/build.py` | Puts both into `share/life-quest.html`, the file that gets published |
| `share/compare_with_c.js` | Sends 8 test profiles to the C server and to the JS copy, and reports any difference |

To update the link after changing the C calculation:

1. Make the same change in `share/calc.js`.
2. Start the C server (`./retire_planner --web 8080`) and run `node share/compare_with_c.js`. It must print "All profiles match the C program."
3. Run `python3 share/build.py`, then republish `share/life-quest.html` to the same link. Friends refresh the page to get the new version.
