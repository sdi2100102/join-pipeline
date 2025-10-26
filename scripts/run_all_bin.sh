#!/usr/bin/env bash
set -euo pipefail

# Script to run every executable in build/bin and ensure they succeed.
# For executables starting with "run_" or "fast_" the script passes plans.json as an argument.
# Supports filtering via --only and --skip flags. Patterns are shell globs and may be
# comma-separated lists, e.g. --only run_*,fast_* --skip *_stl
# Usage: from project root:
#   scripts/run_all_bin.sh [--only PATTERNS] [--skip PATTERNS]

SCRIPTDIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="${SCRIPTDIR}/.."
BIN_DIR="${PROJECT_ROOT}/build/bin"
PLANS_FILE="${PROJECT_ROOT}/plans.json"

ONLY_PATTERNS=""
SKIP_PATTERNS=""

show_help() {
  cat <<EOF
Usage: $(basename "$0") [--only PATTERNS] [--skip PATTERNS]

Options:
  --only PATTERNS   Comma-separated glob patterns to include (e.g. "run_*,fast_*").
  --skip PATTERNS   Comma-separated glob patterns to exclude (e.g. "*_stl,unit_*").
  --help            Show this help and exit.

Patterns use shell globbing (not regex). If --only is provided, only matching
executables are considered. --skip always excludes matches from the final list.
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --only)
      shift
      if [ $# -eq 0 ]; then echo "--only expects an argument"; exit 2; fi
      ONLY_PATTERNS="${ONLY_PATTERNS:+${ONLY_PATTERNS},}$1"
      shift
      ;;
    --skip)
      shift
      if [ $# -eq 0 ]; then echo "--skip expects an argument"; exit 2; fi
      SKIP_PATTERNS="${SKIP_PATTERNS:+${SKIP_PATTERNS},}$1"
      shift
      ;;
    --help|-h)
      show_help
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      show_help
      exit 2
      ;;
  esac
done

if [ ! -d "${BIN_DIR}" ]; then
  echo "Directory ${BIN_DIR} not found. Run cmake and build first."
  exit 2
fi

if [ ! -f "${PLANS_FILE}" ]; then
  echo "Warning: plans.json not found at ${PLANS_FILE}. Some executables may fail if they require it."
fi

failures=0
fail_list=()

# Find executables (regular files with executable bit) and sort
mapfile -t all_bins < <(find "${BIN_DIR}" -maxdepth 1 -type f -executable -printf "%f\n" | sort)

if [ ${#all_bins[@]} -eq 0 ]; then
  echo "No executables found in ${BIN_DIR}."
  exit 3
fi

echo "Found ${#all_bins[@]} executables in ${BIN_DIR}:"
for b in "${all_bins[@]}"; do
  echo "  - $b"
done

# Helper: split comma-separated patterns into array
pattern_list_from_csv() {
  local csv="$1";
  local -n arr_ref=$2
  arr_ref=()
  if [ -z "$csv" ]; then
    return
  fi
  IFS=',' read -r -a parts <<< "$csv"
  for p in "${parts[@]}"; do
    p_trimmed="$(echo "$p" | xargs)"
    if [ -n "$p_trimmed" ]; then
      arr_ref+=("$p_trimmed")
    fi
  done
}

pattern_list_from_csv "$ONLY_PATTERNS" only_arr
pattern_list_from_csv "$SKIP_PATTERNS" skip_arr

# Filter bins according to patterns
filtered_bins=()
for b in "${all_bins[@]}"; do
  accept=1
  # If ONLY_PATTERNS set, require match
  if [ ${#only_arr[@]} -gt 0 ]; then
    match_any=0
    for pat in "${only_arr[@]}"; do
      if [[ "$b" == $pat ]]; then
        match_any=1
        break
      fi
    done
    if [ $match_any -eq 0 ]; then
      accept=0
    fi
  fi
  # If SKIP_PATTERNS set, reject matches
  if [ $accept -eq 1 ] && [ ${#skip_arr[@]} -gt 0 ]; then
    for pat in "${skip_arr[@]}"; do
      if [[ "$b" == $pat ]]; then
        accept=0
        break
      fi
    done
  fi
  if [ $accept -eq 1 ]; then
    filtered_bins+=("$b")
  fi
done

if [ ${#filtered_bins[@]} -eq 0 ]; then
  echo "No executables selected after applying --only/--skip filters."
  exit 4
fi

echo
echo "Will run ${#filtered_bins[@]} executable(s):"
for b in "${filtered_bins[@]}"; do
  echo "  - $b"
done
echo

for b in "${filtered_bins[@]}"; do
  fullpath="${BIN_DIR}/${b}"
  echo "========================================"
  echo "Running: ${b}"

  # Decide args
  if [[ "${b}" == run_* || "${b}" == fast_* ]]; then
    if [ -f "${PLANS_FILE}" ]; then
      args=("${PLANS_FILE}")
    else
      echo "  -> plans.json required but not found; will still try without args"
      args=()
    fi
  else
    args=()
  fi

  # Run and capture exit code and a short timeout safety using timeout if available
  if command -v timeout >/dev/null 2>&1; then
    echo "  -> Command: ${fullpath} ${args[*]}"
    if timeout 300s "${fullpath}" "${args[@]}"; then
      echo "  -> OK"
    else
      code=$?
      echo "  -> FAILED (exit code: ${code})"
      failures=$((failures+1))
      fail_list+=("${b}:${code}")
    fi
  else
    echo "  -> Command: ${fullpath} ${args[*]}"
    if "${fullpath}" "${args[@]}"; then
      echo "  -> OK"
    else
      code=$?
      echo "  -> FAILED (exit code: ${code})"
      failures=$((failures+1))
      fail_list+=("${b}:${code}")
    fi
  fi
  echo

done

if [ ${failures} -eq 0 ]; then
  echo "All ${#filtered_bins[@]} selected executables ran successfully."
  exit 0
else
  echo "${failures} executable(s) failed:"
  for f in "${fail_list[@]}"; do
    echo "  - ${f}"
  done
  exit 1
fi
