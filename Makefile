# Makefile - build the radix sort library, CLI, correctness tests, and benches.
#
# Targets:
#   make            build the static library and the CLI runner
#   make test       build and run the correctness suite (nonzero exit on failure)
#   make bench      build the benchmark harness (heavy runs are launched by hand)
#   make clean      remove all build artefacts
#   make help       list targets and options
#
# Options (append to the command line):
#   SANITIZE=1      build with AddressSanitizer + UndefinedBehaviorSanitizer
#   CC=clang        override the compiler (defaults to the environment's cc)
#
# The build is out-of-source: every object and dependency file lands under
# build/, mirroring the source tree. Header dependencies are tracked with
# -MMD -MP so edits to a header trigger the right recompilations.

CC ?= cc
AR ?= ar

BUILD   := build
INCLUDE := include
SRC     := src

# Warning set kept strict; the whole tree compiles clean under it.
STD  := -std=c11
WARN := -Wall -Wextra -Wpedantic -Wshadow
OPT  := -O2 -g

CPPFLAGS := -I$(INCLUDE) -I$(SRC)
CFLAGS   := $(STD) $(WARN) $(OPT)
LDFLAGS  :=
LDLIBS   := -lpthread

# Opt-in instrumented build. ASan/UBSan catch memory and undefined-behaviour
# bugs the warning set cannot; process backends fork and _exit(), so the leak
# sanitizer runs only in the parent, which is the intended behaviour.
ifdef SANITIZE
    CFLAGS  := $(STD) $(WARN) -O1 -g -fno-omit-frame-pointer \
               -fsanitize=address,undefined
    LDFLAGS += -fsanitize=address,undefined
endif

# Opt-in gprof instrumentation. gprof profiles a single process, so use it on
# the serial backend; perf or callgrind cover the threaded/forked backends.
ifdef PROFILE
    CFLAGS  += -pg
    LDFLAGS += -pg
endif

# --- Sources -------------------------------------------------------------
# The library globs all backend/core/wire units, so a newly added backend is
# picked up without editing this file.
LIB_SRCS   := $(wildcard $(SRC)/core/*.c $(SRC)/wire/*.c $(SRC)/backends/*.c)
CLI_SRCS   := $(wildcard apps/*.c)
TEST_SRCS  := $(wildcard tests/*.c)
BENCH_SRCS := $(wildcard bench/*.c)

LIB_OBJS   := $(LIB_SRCS:%.c=$(BUILD)/%.o)
CLI_OBJS   := $(CLI_SRCS:%.c=$(BUILD)/%.o)
TEST_OBJS  := $(TEST_SRCS:%.c=$(BUILD)/%.o)
BENCH_OBJS := $(BENCH_SRCS:%.c=$(BUILD)/%.o)

DEPS := $(LIB_OBJS:.o=.d) $(CLI_OBJS:.o=.d) $(TEST_OBJS:.o=.d) $(BENCH_OBJS:.o=.d)

LIB       := $(BUILD)/libradixsort.a
CLI_BIN   := $(BUILD)/radix_sort
TEST_BIN  := $(BUILD)/test_correctness
BENCH_BIN := $(BUILD)/bench_sort

# --- Top-level targets ---------------------------------------------------
.PHONY: all test bench clean help
.DEFAULT_GOAL := all

all: $(CLI_BIN)

$(LIB): $(LIB_OBJS)
	@mkdir -p $(@D)
	$(AR) rcs $@ $^

$(CLI_BIN): $(CLI_OBJS) $(LIB)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(TEST_BIN): $(TEST_OBJS) $(LIB)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

# The bench target is defined only once a benchmark source exists, so a fresh
# checkout without bench/*.c does not fail on `make bench`.
ifneq ($(BENCH_SRCS),)
$(BENCH_BIN): $(BENCH_OBJS) $(LIB)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@
bench: $(BENCH_BIN)
else
bench:
	@echo "no benchmark sources under bench/ yet (added in a later step)"
endif

# --- Compilation: one pattern rule, automatic header dependencies --------
$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

clean:
	$(RM) -r $(BUILD)

help:
	@echo "targets : all test bench clean help"
	@echo "options : SANITIZE=1   build with ASan+UBSan"
	@echo "          CC=<compiler> override the compiler (e.g. CC=clang)"

-include $(DEPS)
