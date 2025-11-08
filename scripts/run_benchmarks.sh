#!/usr/bin/env bash
set -euo pipefail

# Simple benchmark driver for existing run_*/fast_* binaries in build/bin.
# - Warmup runs (not recorded)
# - N trial runs (recorded)
# - Uses date +%s%3N for millisecond timing
# - Supports --only comma-separated glob patterns (shell globs)
# - Outputs CSV with fields: binary,medianms,git,hostname,timestamp
# Usage (from project root):
#   scripts/run_benchmarks.sh --only bench_* --warmup 0 --trials 1 --timeout 300 --out benchmarks.csv

SCRIPTDIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="${SCRIPTDIR}/.."
BIN_DIR="${PROJECT_ROOT}/build/bin"
PLANS_FILE="${PROJECT_ROOT}/plans.json"

ONLY_PATTERNS="fast_*,run_*"
WARMUP=1
TRIALS=5
TIMEOUT=300
OUTFILE="${PROJECT_ROOT}/benchmarks.csv"

show_help(){
  cat <<EOF
Usage: $(basename "$0") [--only PATTERNS] [--warmup N] [--trials N] [--timeout SEC] [--out FILE]

Options:
  --only PATTERNS   Comma-separated shell globs to select binaries (default: fast_*,run_*)
  --warmup N        Number of warmup runs per binary (default: 1)
  --trials N        Number of recorded trials per binary (default: 5)
  --timeout SEC     Per-run timeout in seconds (default: 300)
  --out FILE        CSV output file (default: ./bench_results.csv)
  --help            Show this help
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --only)
      shift; ONLY_PATTERNS="$1"; shift ;;
    --warmup)
      shift; WARMUP="$1"; shift ;;
    --trials)
      shift; TRIALS="$1"; shift ;;
    --timeout)
      shift; TIMEOUT="$1"; shift ;;
    --out)
      shift; OUTFILE="$1"; shift ;;
    --help|-h)
      show_help; exit 0 ;;
    *) echo "Unknown arg: $1"; show_help; exit 2 ;;
  esac
done

if [ ! -d "${BIN_DIR}" ]; then
  echo "build/bin not found; run cmake and build first." >&2
  exit 2
fi

# Prepare patterns
IFS=',' read -r -a only_arr <<< "$ONLY_PATTERNS"

# Collect binaries
mapfile -t all_bins < <(find "${BIN_DIR}" -maxdepth 1 -type f -executable -printf "%f\n" | sort)

selected_bins=()
for b in "${all_bins[@]}"; do
  for pat in "${only_arr[@]}"; do
    pat_trimmed="$(echo "$pat" | xargs)"
    if [ -z "$pat_trimmed" ]; then
      continue
    fi
    if [[ "$b" == $pat_trimmed ]]; then
      selected_bins+=("$b")
      break
    fi
  done
done

if [ ${#selected_bins[@]} -eq 0 ]; then
  echo "No binaries matched patterns: ${ONLY_PATTERNS}" >&2
  exit 3
fi

# CSV header
if [ ! -f "$OUTFILE" ]; then
  # write header with trials and median
  echo "binary,trials,medianms,git,hostname,timestamp" > "$OUTFILE"
fi

GIT_COMMIT="unknown"
if command -v git >/dev/null 2>&1; then
  if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    GIT_COMMIT=$(git rev-parse --short HEAD 2>/dev/null || echo unknown)
  fi
fi
HOSTNAME=$(hostname)

run_with_timeout(){
  local cmd=("$@")
  if command -v timeout >/dev/null 2>&1; then
    timeout "${TIMEOUT}s" "${cmd[@]}"
    return $?
  else
    "${cmd[@]}"
    return $?
  fi
}

# Helper to compute median and mean from newline-separated numbers (POSIX-friendly)
# Reads numbers from stdin.
compute_stats(){
  # create temp files
  local tmp_all tmp_sorted n mean median v1 v2
  tmp_all=$(mktemp)
  tmp_sorted=$(mktemp)
  cat > "$tmp_all"
  n=$(wc -l < "$tmp_all" | tr -d ' ')
  if [ "$n" -eq 0 ] || [ -z "$n" ]; then
    echo "median=NA mean=NA"
    rm -f "$tmp_all" "$tmp_sorted"
    return
  fi
  # compute mean
  mean=$(awk '{s+=$1} END{ if (NR==0) print "NA"; else printf "%.3f", s/NR }' "$tmp_all")
  # sort numerically
  sort -n "$tmp_all" > "$tmp_sorted"
  if [ $((n % 2)) -eq 1 ]; then
    idx=$(( (n+1)/2 ))
    median=$(sed -n "${idx}p" "$tmp_sorted")
  else
    idx1=$(( n/2 ))
    idx2=$(( idx1 + 1 ))
    v1=$(sed -n "${idx1}p" "$tmp_sorted")
    v2=$(sed -n "${idx2}p" "$tmp_sorted")
    median=$(awk -v a="$v1" -v b="$v2" 'BEGIN{printf "%.3f", (a+b)/2}')
  fi
  echo "median=${median} mean=${mean}"
  rm -f "$tmp_all" "$tmp_sorted"
}

for b in "${selected_bins[@]}"; do
  full="${BIN_DIR}/${b}"
  echo "Benchmarking ${b}: warmup=${WARMUP}, trials=${TRIALS}, timeout=${TIMEOUT}s"

  # Decide args: pass plans.json to run_* and fast_* if exists
  if [[ "$b" == run_* || "$b" == fast_* ]]; then
    if [ -f "${PLANS_FILE}" ]; then
      args=("${PLANS_FILE}")
    else
      args=()
    fi
  else
    args=()
  fi

  # Warmup runs
  for ((i=1;i<=WARMUP;i++)); do
    echo "  warmup ${i}/${WARMUP}..."
    if ! run_with_timeout "${full}" "${args[@]}"; then
      echo "    warmup run returned non-zero (ignored)"
    fi
  done

  # Trials
  times_tmpfile=$(mktemp)
  for ((t=1;t<=TRIALS;t++)); do
    ts=$(date -u +%Y-%m-%dT%H:%M:%SZ)
    start=$(date +%s%3N)
    if run_with_timeout "${full}" "${args[@]}"; then
      code=0
    else
      code=$?
    fi
    end=$(date +%s%3N)
    elapsed=$((end-start))
    echo "  trial ${t}: ${elapsed} ms (exit ${code})"
    # collect elapsed times for stats, but DO NOT append per-trial CSV rows
    echo "${elapsed}" >> "$times_tmpfile"
  done

  # compute stats
  stats=$(compute_stats < "$times_tmpfile")
  # extract median value from stats (format: median=... mean=...)
  median=$(echo "$stats" | sed -n 's/.*median=\([^ ]*\).*/\1/p')
  # timestamp for the median entry
  ts=$(date -u +%Y-%m-%dT%H:%M:%SZ)
  # append single CSV row with median and trials count
  echo "${b},${TRIALS},${median},${GIT_COMMIT},${HOSTNAME},${ts}" >> "$OUTFILE"

  echo "Summary for ${b}: ${stats}"
  rm -f "$times_tmpfile"
  echo
done

echo "Benchmarking complete. Results appended to ${OUTFILE}."
