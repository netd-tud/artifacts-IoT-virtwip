#!/bin/bash
# benchmark,environment,iterations,iteration,init,load,exec_us,correct

for file in benchmarks/*.c; do
    [ -f "$file" ] || continue

    cp "$file" /tmp/prog.c
    echo 'int main(void){return benchmark();}' >> /tmp/prog.c
    sed -i 's/SCALE_FACTOR = 1/SCALE_FACTOR = 128/g' /tmp/prog.c

    gcc -O2 /tmp/prog.c -o /tmp/prog
    mod="${file##*/}"; mod="${mod%.c}"
    for ((i = 0; i < 32; i++)); do
        ts=$(date +%s%N)
        result=$(/tmp/prog)
        us=$(( ($(date +%s%N) - ts) / 1000 ))
        echo "$mod,native,1,32,$i,0,0,$us,$result"
    done
done
