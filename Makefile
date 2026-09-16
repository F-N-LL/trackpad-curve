CC ?= cc
CFLAGS = -O2 -g -Wall -Wextra -Werror -fPIC

.PHONY: all test clean
all: libniri-trackpad-curve.so

libniri-trackpad-curve.so: curve.c event-ids.h
	$(CC) $(CFLAGS) -shared -Wl,-z,relro,-z,now -o $@ $< -ldl -lm -pthread

tests/libfake-input.so: tests/fake-input.c tests/fake-input.h tests/fake-input.map
	$(CC) $(CFLAGS) -shared -Wl,--version-script=tests/fake-input.map -o $@ tests/fake-input.c

tests/integration: tests/integration.c tests/fake-input.h tests/libfake-input.so
	$(CC) $(CFLAGS) -o $@ tests/integration.c -Ltests -lfake-input -Wl,-rpath,'$$ORIGIN' -lm

test: all tests/integration
	LD_PRELOAD=$(CURDIR)/libniri-trackpad-curve.so:$(CURDIR)/tests/libfake-input.so ./tests/integration

tests/native-smoke: tests/native-smoke.c
	$(CC) $(CFLAGS) -o $@ $< -l:libinput.so.10

clean:
	$(RM) libniri-trackpad-curve.so tests/libfake-input.so tests/integration tests/native-smoke
