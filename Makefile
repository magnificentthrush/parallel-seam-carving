# make            build both programs
# make test       build and run all tests
# make test-asan  the same tests with memory and undefined-behaviour checks
# make test-tsan  the same tests with a data race check (ThreadSanitizer)
# make clean      delete everything that was built
# make zip        pack the last commit into parallel-seam-carving.zip for handing in

CC      = gcc
OPT     = -O2 -march=native
BUILD   = build
CFLAGS  = -std=gnu11 $(OPT) -Wall -Wextra -pthread -MMD -MP -Isrc -isystem third_party
LDLIBS  = -lm

SHARED = common job image energy dp remove
SHARED_OBJS = $(SHARED:%=$(BUILD)/%.o)
PROGRAMS = $(BUILD)/seam_serial $(BUILD)/seam_parallel

all: $(PROGRAMS)

$(BUILD)/seam_serial: $(BUILD)/main_serial.o $(SHARED_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD)/seam_parallel: $(BUILD)/main_parallel.o $(BUILD)/barrier.o $(SHARED_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD)/test_stages: $(BUILD)/test_stages.o $(SHARED_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD)/%.o: src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: tests/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $@

test: $(PROGRAMS) $(BUILD)/test_stages
	$(BUILD)/test_stages
	bash tests/run_tests.sh $(BUILD)

test-asan:
	$(MAKE) test BUILD=build-asan OPT="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"

# setarch -R turns off address randomisation, which older versions of
# ThreadSanitizer cannot handle on recent kernels.
test-tsan:
	setarch $(shell uname -m) -R $(MAKE) test BUILD=build-tsan OPT="-O1 -g -fsanitize=thread"

clean:
	rm -rf build build-asan build-tsan

# Only committed files go into the ZIP, so commit everything first.
zip:
	git archive --format=zip --prefix=parallel-seam-carving/ -o parallel-seam-carving.zip HEAD
	@echo "wrote parallel-seam-carving.zip from commit $$(git rev-parse --short HEAD)"

.PHONY: all test test-asan test-tsan clean zip
-include $(wildcard $(BUILD)/*.d)
