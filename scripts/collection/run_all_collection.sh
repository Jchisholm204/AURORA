#!/usr/bin/env zsh
# Collection and plotting for one results folder:
#   benchmark run folders  ->  profile_csv/<bench>_<variant>/  ->  profile_plots/
# Set AURORA_LOG_DIR (default results/0.0.5) to choose the results folder.

source "${0:A:h}/../env.sh"

SCRIPT_DIR="${0:A:h}"
RESULTS="${AURORA_LOG_DIR}"
CSV_DIR="${RESULTS}/profile_csv"

echo "[1/4] LIKWID"
python3 "${SCRIPT_DIR}/likwid_collect.py" --results "${RESULTS}" --output "${CSV_DIR}" || exit 1

echo "[2/4] mpiP"
python3 "${SCRIPT_DIR}/mpip_collect.py" --results "${RESULTS}" --output "${CSV_DIR}" || exit 1

echo "[3/4] DynamoRIO"
AURORA_LOG_DIR="${RESULTS}" python3 "${SCRIPT_DIR}/dynamorio_collect.py" || exit 1

echo "[4/4] Plots"
python3 "${SCRIPT_DIR}/../plotting/profile_plots.py" || exit 1

echo "Done: ${CSV_DIR} and ${RESULTS}/profile_plots"
