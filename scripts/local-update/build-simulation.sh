#!/bin/bash
# STAGE OUT PREVIOUS_COMPONENT_PLAN PREVIOUS_CUMULATIVE_STAGE
# STAGE is produced by stage_simulation.py with ../ComponentPlan.json.
set -eu
stage=$(realpath "$1")
out=$(realpath "$2")
root=$(dirname "$0")
combined="$stage/../cumulative"
test -n "${4:?The previous cumulative stage is required for upgrades from older builds}"
python3 "$root/stage_cumulative.py" "$4" "$stage" "$stage/../ComponentPlan.json" "$combined"
python3 "$root/inventory.py" "$stage/../ComponentPlan.json" "$combined"
bash "$root/build.sh" "$combined" "$out" "$3" --simulation-only
