#!/bin/bash
# benchmark,environment,iterations,iteration,init,load,exec_us,correct

for file in benchmarks/*.js; do
    [ -f "$file" ] || continue

    mod="${file##*/}"; mod="${mod%.js}"
    sed -i 's/SCALE_FACTOR = 1/SCALE_FACTOR = 128/g' $file
    for ((i = 0; i < 32; i++)); do
        ts=$(date +%s%N)
        result=$(node --jitless $file)
        us=$(( ($(date +%s%N) - ts) / 1000 ))
        echo "$mod,jerryscript,1,32,$i,0,0,$us,$result"
    done
    sed -i 's/SCALE_FACTOR = 128/SCALE_FACTOR = 1/g' $file
done
