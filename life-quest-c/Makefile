CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -pedantic -O2
LDLIBS  = -lm

OBJS = retire_planner.o console_ui.o planner.o user_db.o simulation.o \
       finance.o welfare.o health.o rank.o advice.o report_log.o web_server.o

retire_planner: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)

%.o: %.c planner_types.h
	$(CC) $(CFLAGS) -c $<

retire_planner.o: console_ui.h planner.h report_log.h user_db.h web_server.h
console_ui.o:     console_ui.h advice.h finance.h health.h planner.h report_log.h user_db.h
planner.o:        planner.h advice.h finance.h health.h rank.h simulation.h user_db.h welfare.h
user_db.o:        user_db.h
simulation.o:     simulation.h finance.h
finance.o:        finance.h
welfare.o:        welfare.h finance.h
health.o:         health.h finance.h
rank.o:           rank.h
advice.o:         advice.h finance.h health.h
report_log.o:     report_log.h advice.h
web_server.o:     web_server.h finance.h health.h planner.h report_log.h user_db.h

CALC_OBJS = planner.o user_db.o simulation.o finance.o welfare.o health.o rank.o advice.o report_log.o

tests/test_calc: tests/test_calc.c $(CALC_OBJS) planner_types.h
	$(CC) $(CFLAGS) -o $@ tests/test_calc.c $(CALC_OBJS) $(LDLIBS)

test: tests/test_calc
	./tests/test_calc

share/life-quest.html: share/calc.js share/template.html share/build.py
	python3 share/build.py

share: share/life-quest.html

run: retire_planner
	./retire_planner

web: retire_planner
	./retire_planner --web 8080

serve: retire_planner
	./retire_planner --serve

clean:
	rm -f $(OBJS) retire_planner tests/test_calc

# zip of the source to hand in (no build files, no personal data)
dist: clean
	rm -f life-quest-c.zip
	zip -r life-quest-c.zip Makefile README.md Dockerfile .dockerignore render.yaml \
	    *.c *.h web tests/test_calc.c -x '*.DS_Store'

.PHONY: run web serve test share clean dist
