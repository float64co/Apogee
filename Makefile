CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
CPPFLAGS += -D_DEFAULT_SOURCE -Isrc

apogee: src/main.c src/ui.c src/sim.c src/body.c src/game.c src/extras.c src/extras.h src/tutorial.c src/tutorial.h src/sim.h src/body.h src/game.h src/ui.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ src/main.c src/ui.c src/sim.c src/game.c src/extras.c src/tutorial.c src/body.c -lm

test_apogee: tests/test.c src/sim.c src/game.c src/extras.c src/extras.h src/body.c src/sim.h src/body.h src/game.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ tests/test.c src/sim.c src/game.c src/extras.c src/body.c -lm

test: test_apogee
	./test_apogee

clean:
	rm -f apogee test_apogee

.PHONY: test clean
