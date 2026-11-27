
# ============================================================================
# Parallel Heat Diffusion
# ============================================================================

CC        := gcc
TARGET    := build/heat_diffusion

SRC_DIR   := src
INC_DIR   := include
BUILD_DIR := build

# ----------------------------------------------------------------------------
# Compiler flags
# ----------------------------------------------------------------------------

CPPFLAGS := -I$(INC_DIR) -MMD -MP

CFLAGS := \
	-std=c17 \
	-Wall \
	-Wextra \
	-Wpedantic \
	-Wshadow \
	-Wconversion

OPTFLAGS := -O3 -march=native
OMPFLAGS := -fopenmp

# ----------------------------------------------------------------------------
# Sources
# ----------------------------------------------------------------------------

SRC_FILES := $(shell find $(SRC_DIR) -maxdepth 1 -name '*.c' -size +0c | sort)
SOURCES   := main.c $(SRC_FILES)

OBJECTS := $(BUILD_DIR)/main.o \
	$(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(SRC_FILES))

# ----------------------------------------------------------------------------
# Default
# ----------------------------------------------------------------------------

.DEFAULT_GOAL := all

.PHONY: all
all: release

# ----------------------------------------------------------------------------
# Release
# ----------------------------------------------------------------------------

.PHONY: release
release: CFLAGS += $(OPTFLAGS)
release: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) $(OMPFLAGS) -lm -o $@

# Compile source files inside src/
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OMPFLAGS) -c $< -o $@

# Compile main.c from project root
$(BUILD_DIR)/main.o: main.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OMPFLAGS) -c $< -o $@

-include $(OBJECTS:.o=.d)

# Create build directory
$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# ----------------------------------------------------------------------------
# Debug
# ----------------------------------------------------------------------------

.PHONY: debug
debug: clean
	$(MAKE) CFLAGS="$(CFLAGS) -O0 -g3" $(TARGET)

# ----------------------------------------------------------------------------
# Sanitizers
# ----------------------------------------------------------------------------

.PHONY: sanitize
sanitize: clean
	$(MAKE) \
		CFLAGS="$(CFLAGS) -O1 -g -fsanitize=address,undefined" \
		OMPFLAGS="-fopenmp -fsanitize=address,undefined" \
		$(TARGET)

# ----------------------------------------------------------------------------
# Memory Check
# ----------------------------------------------------------------------------

MEMCHECK_ARGS ?= --size 32 --steps 10 --threads 2 --validate

.PHONY: memcheck

memcheck:
	$(MAKE) debug
	valgrind --leak-check=full \
	         --show-leak-kinds=all \
	         --track-origins=yes \
	         --error-exitcode=1 \
	         ./$(TARGET) $(MEMCHECK_ARGS)


# ----------------------------------------------------------------------------
# Run
# ----------------------------------------------------------------------------

.PHONY: run
run: release
	$(TARGET) --size 1024 --steps 1000 --threads 4 --mode parallel

# ----------------------------------------------------------------------------
# Correctness
# ----------------------------------------------------------------------------

.PHONY: check
check: release
	$(TARGET) --size 64 --steps 100 --threads 1 --mode parallel --validate
	$(TARGET) --size 64 --steps 100 --threads 2 --mode parallel --validate
	$(TARGET) --size 64 --steps 100 --threads 4 --mode parallel --validate

.PHONY: test
test: release
	CHECK_ONLY=1 bash scripts/benchmark.sh configs/correctness.json

# ----------------------------------------------------------------------------
# Experiments
# ----------------------------------------------------------------------------

.PHONY: pilot
pilot: release
	bash scripts/benchmark.sh configs/pilot.json

.PHONY: schedules
schedules: release
	bash scripts/benchmark.sh configs/schedules.json

.PHONY: benchmark
benchmark: release
	bash scripts/benchmark.sh $(or $(FILE),configs/benchmark.json)

.PHONY: strong
strong: release
	bash scripts/benchmark.sh configs/strong_scaling.json

.PHONY: weak
weak: release
	bash scripts/benchmark.sh configs/weak_scaling.json

PROFILE_ARGS ?= --size 512 --steps 100 --threads 4 --mode parallel

.PHONY: profile
profile: release
	@mkdir -p results/raw
	@{ \
	  echo "=== Profiling ($(PROFILE_ARGS)) ==="; \
	  if command -v perf >/dev/null 2>&1 && perf stat -e cycles,instructions,cache-references,cache-misses $(TARGET) $(PROFILE_ARGS) 2>&1; then \
	    true; \
	  else \
	    echo "(perf unavailable/restricted; using /usr/bin/time + gprof)"; \
	    command -v /usr/bin/time >/dev/null 2>&1 && /usr/bin/time -v $(TARGET) $(PROFILE_ARGS) 2>&1 || true; \
	    if command -v gprof >/dev/null 2>&1; then \
	      $(CC) $(CPPFLAGS) $(CFLAGS) -O2 -pg $(OMPFLAGS) $(SOURCES) -lm -o $(BUILD_DIR)/heat_gprof; \
	      $(BUILD_DIR)/heat_gprof $(PROFILE_ARGS) >/dev/null; \
	      gprof -b $(BUILD_DIR)/heat_gprof gmon.out | head -n 30; \
	      rm -f gmon.out $(BUILD_DIR)/heat_gprof; \
	    fi; \
	  fi; \
	} | tee results/raw/profile.txt

# ----------------------------------------------------------------------------
# Analysis
# ----------------------------------------------------------------------------

.PHONY: analyze
analyze:
	python3 analysis/analyze.py $(FILE) $(if $(COMBINE),--combine,)

.PHONY: plots
plots:
	python3 analysis/plot_results.py $(FILE)

# ----------------------------------------------------------------------------
# Cleanup
# ----------------------------------------------------------------------------

.PHONY: clean
clean:
	rm -rf $(BUILD_DIR)

.PHONY: clean-results
clean-results:
ifdef DIR
	@case "$(DIR)" in \
		raw|processed|plots) rm -rf results/$(DIR)/* && echo "Cleaned results/$(DIR)/" ;; \
		*) echo "Error: DIR must be raw, processed, or plots" >&2; exit 1 ;; \
	esac
else
	rm -rf results/raw/*
	rm -rf results/processed/*
	rm -rf results/plots/*
endif

# ----------------------------------------------------------------------------
# Help
# ----------------------------------------------------------------------------

.PHONY: help
help:
	@echo "Parallel Heat Diffusion"
	@echo ""
	@echo "Build:"
	@echo "  make              Build optimized release"
	@echo "  make debug        Build debug version"
	@echo "  make sanitize     Build with ASan/UBSan"
	@echo ""
	@echo "Run:"
	@echo "  make run          Run default configuration"
	@echo "  make check        Run correctness checks"
	@echo "  make test         Build and run full correctness test suite"
	@echo ""
	@echo "Experiments:"
	@echo "  make pilot        Run short pilot benchmark"
	@echo "  make benchmark    Run complete benchmark suite"
	@echo "  make strong       Run strong-scaling experiment"
	@echo "  make weak         Run weak-scaling experiment"
	@echo "  make schedules    Compare static/dynamic/guided schedules"
	@echo "  make profile      Profile CPU/cache/hotspots (perf or time+gprof)"
	@echo ""
	@echo "Analysis:"
	@echo "  make analyze      Process benchmark results"
	@echo "  make plots        Generate plots"
	@echo ""
	@echo "Cleanup:"
	@echo "  make clean"
	@echo "  make clean-results [DIR=raw|processed|plots]"