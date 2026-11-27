#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CONFIG="${1:-$ROOT/configs/benchmark.json}"
for cand in "$CONFIG" "${CONFIG}.json" "$ROOT/$CONFIG" "$ROOT/configs/$CONFIG" "$ROOT/configs/${CONFIG}.json"; do
    if [[ -f "$cand" ]]; then CONFIG="$cand"; break; fi
done
BIN="${BIN:-$ROOT/build/heat_diffusion}"
CHECK_ONLY="${CHECK_ONLY:-0}"

command -v jq >/dev/null 2>&1 || { echo "Error: jq not found (sudo apt install -y jq)" >&2; exit 1; }
[[ -x "$BIN" ]]               || { echo "Error: '$BIN' not found (run 'make' first)" >&2; exit 1; }
[[ -f "$CONFIG" ]]            || { echo "Error: config '$CONFIG' not found" >&2; exit 1; }

export OMP_PROC_BIND="${OMP_PROC_BIND:-close}"
export OMP_PLACES="${OMP_PLACES:-cores}"

ERR_FILE="$(mktemp)"
trap 'rm -f "$ERR_FILE"' EXIT

OUT_CSV="${2:-$ROOT/results/raw/$(basename "$CONFIG" .json).csv}"
if [[ "$CHECK_ONLY" != "1" ]]; then
    mkdir -p "$(dirname "$OUT_CSV")"
    echo "config,mode,rows,cols,steps,threads,schedule,chunk,init,run,elapsed_sec,combine" > "$OUT_CSV"
    {
        echo "Timestamp: $(date -Iseconds) | Host: $(hostname) | Config: $CONFIG"
        echo "Affinity:  OMP_PROC_BIND=$OMP_PROC_BIND OMP_PLACES=$OMP_PLACES | $(gcc --version | head -n1)"
        echo "Load:      $(uptime)"
        lscpu | grep -E 'Model name|CPU\(s\)|Core\(s\)|Thread\(s\)|L1d|L2|L3|NUMA' || true
    } > "$(dirname "$OUT_CSV")/$(basename "$OUT_CSV" .csv)_metadata.txt"
fi

passed=0
failed=0
fmt="%-26s %-8s %-10s %-6s %-3s %-12s %-10s %-4s %-11s %-6s\n"
printf "\n$fmt" CONFIG MODE GRID STEPS P SCHEDULE INIT RUN "TIME(s)" STATUS

run_one() {
    local name="$1" r="$2" comb="$3"; shift 3
    if out=$("$BIN" "$@" --csv 2>"$ERR_FILE"); then
        IFS=',' read -r m rows cols st p sc ch ini el < <(tail -n 1 <<< "$out")
        printf "$fmt" "$name" "$m" "${rows}x${cols}" "$st" "$p" "${sc}(${ch})" "$ini" "$r" "$el" PASS
        [[ "$CHECK_ONLY" != "1" ]] && echo "$name,$m,$rows,$cols,$st,$p,$sc,$ch,$ini,$r,$el,$comb" >> "$OUT_CSV"
        passed=$((passed + 1))
    else
        printf "$fmt" "$name" - - - - - - "$r" - FAIL
        [[ -s "$ERR_FILE" ]] && sed 's/^/  -> /' "$ERR_FILE" >&2
        [[ -n "$out" ]]      && echo "  -> $out" >&2
        failed=$((failed + 1))
    fi
}

while IFS= read -r entry; do
    read -r name mode runs serial_base combine < <(
        jq -r '[.name // "case", .mode // "parallel", (.runs // 1), (.serial_baseline // false), (.combine // false)] | @tsv' <<< "$entry"
    )
    mapfile -t args < <(jq -r '
        del(.name, .threads, .runs, .serial_baseline, .combine, .mode) | to_entries[]
        | if (.value | type) == "boolean" then (if .value then "--\(.key)" else empty end)
          else "--\(.key)", "\(.value)" end
    ' <<< "$entry")

    if [[ "$serial_base" == "true" ]]; then
        for r in $(seq 1 "$runs"); do
            run_one "$name" "$r" "$combine" "${args[@]}" --mode serial --threads 1
        done
    fi

    mapfile -t threads < <(jq -r '(.threads // [1]) | if type == "array" then .[] else . end' <<< "$entry")
    for p in "${threads[@]}"; do
        for r in $(seq 1 "$runs"); do
            run_one "$name" "$r" "$combine" "${args[@]}" --mode "$mode" --threads "$p"
        done
    done
done < <(jq -c '.[]' "$CONFIG")

printf "\nDone: %d passed, %d failed\n" "$passed" "$failed"
[[ "$CHECK_ONLY" != "1" ]] && echo "Saved: $OUT_CSV"
[[ "$failed" -eq 0 ]]
