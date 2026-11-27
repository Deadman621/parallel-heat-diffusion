# Parallel Heat Diffusion on a 2D Grid

A shared-memory C17 and OpenMP solver for the two-dimensional explicit heat diffusion equation. The repository provides serial and parallel implementations, numerical validation against a serial reference, a JSON-driven benchmarking runner, and Python scripts for scaling analysis and plotting.

## Mathematical formulation

At each time step $k$, every interior cell $(1 \le i < X - 1,\; 1 \le j < Y - 1)$ is updated with the explicit five-point finite-difference stencil:

$$T_{i,j}^{(k+1)} = T_{i,j}^{(k)} + \alpha \left(T_{i-1,j}^{(k)} + T_{i+1,j}^{(k)} + T_{i,j-1}^{(k)} + T_{i,j+1}^{(k)} - 4T_{i,j}^{(k)}\right)$$

where $\alpha = \frac{\kappa \Delta t}{h^2}$. Stability of the explicit scheme in two dimensions requires $0 < \alpha \le 0.25$. Outer boundary cells remain fixed (Dirichlet boundary conditions) in both double-buffered arrays, and execution swaps between buffers at each iteration so updates do not overwrite neighbor values still needed by other threads.

## Repository structure

```text
parallel-heat-diffusion/
├── main.c                  # Entry point: CLI parsing, execution, optional validation, timing
├── Makefile                # Build, validation, benchmark, profiling, and analysis targets
├── include/                # Public headers (grid.h, state.h, heat.h, timer.h, validation.h, cli.h)
├── src/                    # Core C17/OpenMP implementation
├── configs/                # JSON configurations (correctness, pilot, benchmark, scaling, schedules)
├── scripts/
│   └── benchmark.sh        # Unified bash and jq runner for test and benchmark suites
└── analysis/
    ├── analyze.py          # Computes mean, sample std, S_P, E_P, O_P, Amdahl and Gustafson fits
    └── plot_results.py     # Generates per-dataset PNG figures
```

## Prerequisites

Developed and tested on Ubuntu (Linux / WSL) with:

- `gcc` supporting C17 and OpenMP (`-fopenmp`), plus GNU `make`
- `jq` for parsing JSON configurations in `scripts/benchmark.sh`
- `python3` and `matplotlib` for figure generation (`analysis/analyze.py` uses the standard library only)
- Optional profiling and memory tools: `perf`, `gprof`, `valgrind`

```bash
sudo apt update && sudo apt install -y build-essential jq python3 python3-matplotlib
```

## Building and verification

```bash
make                # Build optimized binary: build/heat_diffusion (-O3 -march=native -fopenmp)
make check          # Validate 64x64 grid over 100 steps for P = 1, 2, 4
make test           # Run all 13 validation cases defined in configs/correctness.json
```

Correctness verification checks that the maximum absolute difference against the serial reference satisfies $e_\infty = \max_{i,j} |T_{i,j}^{\text{parallel}} - T_{i,j}^{\text{serial}}| \le 10^{-10}$, that boundary values remain unchanged, and that uniform initial conditions remain invariant.

## Command-line interface

Run `./build/heat_diffusion --help` to view all options and defaults. Primary flags:

- `--size <N>` or `--rows <X> --cols <Y>`: grid dimensions (default `1024 x 1024`)
- `--steps <K>`: number of time steps (default `1000`)
- `--mode <serial|parallel>` and `--threads <P>`: execution mode and OpenMP thread count
- `--schedule <static|dynamic|guided>` and `--chunk <C>`: OpenMP runtime loop schedule (`0` selects the OpenMP default)
- `--init <default|hot_center|uniform>`, `--boundary <val>`, `--background <val>`, `--hot <val>`: initial and boundary conditions
- `--h <val>`, `--dt <val>`, `--diffusivity <val>`: spatial spacing, time step size, and thermal diffusivity
- `--validate`: verify numerical agreement with the serial reference, boundary preservation, and uniform invariance
- `--csv`: emit a single CSV record (`mode,rows,cols,steps,threads,schedule,chunk,init,elapsed_sec`)
- `--verbose`: print the grid after each step (intended for small diagnostic grids)

Examples:

```bash
./build/heat_diffusion --size 64 --steps 100 --threads 4 --validate
./build/heat_diffusion --rows 40 --cols 80 --steps 200 --init hot_center --hot 100 --background 20
./build/heat_diffusion --size 1024 --steps 500 --threads 8 --schedule dynamic --chunk 32
```

## Benchmarking and analysis

Timing uses `omp_get_wtime()` over the stencil update loop only; memory allocation, grid initialization, I/O, and validation are excluded from measured runtimes.

### Standard experiment suites

```bash
make pilot          # Short pilot run (256, 512, 1024 over 50 steps)
make benchmark      # Configurations C1 (1024^2), C2 (2048^2), C3 (4096^2), 1000 steps, P = 1..16
make strong         # Strong scaling: 4096^2 over 1000 steps, P = 1..16
make weak           # Weak scaling: P=1 (1024^2), P=4 (2048^2), P=8 (2896^2), P=16 (4096^2)
make schedules      # Schedule and chunk-size comparison (static, dynamic, guided)
make profile        # Hardware counter profiling via perf stat, with /usr/bin/time and gprof fallback
```

### Processing and visualization

```bash
make analyze                         # Aggregate all raw CSVs under results/raw/
make plots                           # Generate figures for all processed datasets

# Target a single dataset:
make analyze FILE=pilot.csv          # Pass COMBINE=1 to force a combined Gustafson fit
make plots   FILE=pilot.csv
```

To run the full experimental sequence sequentially (use `&&`, not `&`, so suites do not contend for CPU cores):

```bash
make benchmark && make strong && make weak && make analyze && make plots
```

### Custom JSON configurations

Each file in `configs/` is a JSON array whose keys map directly to `--<key> <value>` CLI options. Five runner-level keys control execution and analysis:

- `name`: label recorded in tables and CSV output
- `threads`: integer or array of thread counts to sweep
- `runs`: number of repeated trials per configuration
- `serial_baseline`: when `true`, runs `--mode serial --threads 1` to record $T_S$
- `combine`: when `true`, instructs `analysis/analyze.py` to fit a single Gustafson serial fraction across all rows (used for weak scaling)

```json
[
  {
    "name": "custom_1024",
    "size": 1024,
    "steps": 500,
    "threads": [1, 2, 4, 8],
    "init": "hot_center",
    "runs": 3,
    "serial_baseline": true
  }
]
```

Execute a custom configuration with:

```bash
make benchmark FILE=./my_config.json
```

### Output structure

- `results/raw/<suite>.csv` and `<suite>_metadata.txt`: per-run wall-clock timings alongside CPU topology, affinity settings, compiler version, and system load
- `results/processed/<suite>/summary.csv` and `summary.md`: mean, sample standard deviation, speedup $S_P = T_S / T_P$, efficiency $E_P = S_P / P$, parallel overhead $O_P = P T_P - T_S$, fitted serial fraction $f$, Amdahl $S(P)$, and Gustafson $S_G(P)$
- `results/plots/<suite>/*.png`: execution time, speedup, efficiency, overhead, or weak-scaling figures

## Make targets

| Target | Description |
|---|---|
| `make` / `make release` | Build optimized release binary (`-O3 -march=native -fopenmp`) |
| `make debug` | Build unoptimized debug binary (`-O0 -g3`) |
| `make sanitize` | Build with AddressSanitizer and UndefinedBehaviorSanitizer |
| `make memcheck` | Run debug binary under Valgrind (`MEMCHECK_ARGS` overridable) |
| `make run` | Run default configuration (`1024x1024`, 1000 steps, 4 threads) |
| `make check` / `make test` | Run proof-of-concept validation / 13-case JSON correctness suite |
| `make pilot` / `benchmark` / `strong` / `weak` / `schedules` | Execute benchmark configurations (`FILE=...` supported on `benchmark`) |
| `make profile` | Profile execution with `perf` or `/usr/bin/time` + `gprof` (`PROFILE_ARGS` overridable) |
| `make analyze` / `make plots` | Compute performance metrics / generate PNG figures (`FILE=...`, `COMBINE=1` optional) |
| `make clean` / `make clean-results` | Remove `build/` or generated files under `results/` |
