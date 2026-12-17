#!/bin/bash
# Runs the benchmarks on the desktop (not on RIOT): native (gcc -O2), Lua (lua)
# and JerryScript's sources under node --jitless, SCALE_FACTOR 128, 32 iterations each.
# Usage: ./run_all.sh [output.csv]   (default: /tmp/data)
set -e
out=$(realpath -m "${1:-/tmp/data}")
environments='native lua jerryscript'

echo "STARTING"
echo "benchmark,environment,scale_factor,iterations,iteration,init_runtime_us,load_program_us,execution_time_us,correct" > "$out"
for env in $environments; do
  echo "RUNNING FOR $env"
  pushd "$env" > /dev/null
  ./run_all.sh >> "$out"
  popd > /dev/null
done
echo "DONE: $out"
