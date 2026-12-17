#!/bin/bash
# benchmark,environment,iterations,iteration,init,load,exec_us,correct

for file in benchmarks/*.lua; do
    [ -f "$file" ] || continue

    sed -i 's/SCALE_FACTOR = 1/SCALE_FACTOR = 128/g' $file
 
    mod="${file##*/}"; mod="${mod%.lua}"
    for ((i = 0; i < 32; i++)); do
        ts=$(date +%s%N)
        result=$(lua $file)
        us=$(( ($(date +%s%N) - ts) / 1000 ))
        echo "$mod,lua,1,32,$i,0,0,$us,$result"
    done
    sed -i 's/SCALE_FACTOR = 128/SCALE_FACTOR = 1/g' $file
done
