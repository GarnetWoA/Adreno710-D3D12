#!/bin/bash
# compare.sh <evidence A> <evidence B>: tests of B whose outcome is not that of A (exit code, failures, skips).
j() { iconv -f utf-16 -t utf-8 "$1/results.txt" 2>/dev/null | tr -d '\r' | awk -F'|' 'NF>3{split($4,a,", "); print $1 "|" $2 "|" a[1] "|" a[3]}' | sort; }
join -t'|' -a2 -e none -o 0,1.2,1.3,1.4,2.2,2.3,2.4 <(j "$1") <(j "$2") | awk -F'|' '$2$3$4!=$5$6$7{n++; print} END{print NR " tests, " n+0 " changed"}'
