CC      ?= gcc
CFLAGS  := -Wall -Wextra -Werror -pedantic -std=c11 -O2 -D_GNU_SOURCE -Iinclude
LDFLAGS :=

SRCS    := src/main.c src/container.c src/cgroup.c src/fs.c src/signals.c
OBJS    := $(SRCS:.c=.o)

TARGET  := cbox
UNIT_BIN := test_unit
BENCH_BIN := bench_clock

.PHONY: all build asan test test-integration bench valgrind lint format clean

all: build

build: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -o $(TARGET) $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

asan:
	$(CC) -Wall -Wextra -Werror -pedantic -std=c11 -O1 -g -fsanitize=address,undefined -D_GNU_SOURCE -Iinclude $(SRCS) -o $(TARGET)

$(UNIT_BIN): tests/test_unit.c src/main.c src/cgroup.c
	$(CC) $(CFLAGS) -g -DCBOX_NO_MAIN tests/test_unit.c src/main.c src/cgroup.c -o $(UNIT_BIN)

$(BENCH_BIN): tests/bench_clock.c
	$(CC) $(CFLAGS) tests/bench_clock.c -o $(BENCH_BIN)

test: $(UNIT_BIN)
	./$(UNIT_BIN)

test-integration: $(TARGET)
	./tests/test_isolation.sh ./$(TARGET) ./rootfs

bench: $(TARGET) $(BENCH_BIN)
	./tests/bench_startup.sh ./$(TARGET) ./rootfs ./$(BENCH_BIN)

valgrind: $(UNIT_BIN)
	valgrind --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=all --error-exitcode=1 ./$(UNIT_BIN)

lint:
	cppcheck --enable=warning,style,performance,portability --error-exitcode=1 \
		--std=c11 --suppress=missingIncludeSystem --suppress=unusedFunction \
		-Iinclude src/ tests/test_unit.c tests/oom_test.c tests/bench_clock.c

format:
	clang-format -i include/*.h src/*.c tests/*.c

clean:
	rm -rf $(OBJS) $(TARGET) $(UNIT_BIN) $(BENCH_BIN) *.dSYM
