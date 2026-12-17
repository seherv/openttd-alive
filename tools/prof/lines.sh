#!/usr/bin/env bash
# lines.sh <perf.data> <binary> <function> [top]: where a function's own samples fall, by source line with its
# inline chain, since stacks.py stops at the function. Counts only samples whose innermost frame is the function.
set -euo pipefail
DATA=$1; BIN=$2; FUNC=$3; TOP=${4:-25}
base=$(nm -C "$BIN" | awk -v f="$FUNC" '!found && ($3 == f || index($3, f "(") == 1) { print $1; found = 1 }')
[ -n "$base" ] || { echo "no symbol $FUNC" >&2; exit 1; }
offsets=${DATA%.perf.data}.$FUNC.offsets
# The innermost frame is the first frame line after each sample header.
perf script -i "$DATA" -F ip,sym,symoff 2>/dev/null |
	awk -v f="$FUNC" 'NF == 0 { first = 1; next } first { first = 0; if (index($2, f "+0x") == 1 || index($2, f "(") == 1) { n = split($0, part, "+0x"); print part[n] } }' |
	sort | uniq -c | sort -rn > "$offsets"
total=$(awk '{ s += $1 } END { print s }' "$offsets")
echo "$total own samples in $FUNC"
# One addr2line call reads every address. With -a it prints each address before its inline chain, marking where a chain starts.
awk 'NR <= 400 { print $1 }' "$offsets" > "$offsets.counts"
awk 'NR <= 400 { print $2 }' "$offsets" | while read -r offset; do printf '0x%x\n' $((0x$base + 0x$offset)); done |
	addr2line -a -i -e "$BIN" |
	awk '/^0x/ { if (n++) print chain; chain = ""; next } { sub(/.*\/src\//, ""); sub(/ \(discriminator [0-9]*\)/, ""); chain = chain == "" ? $0 : chain " < " $0 } END { if (n) print chain }' |
	paste -d' ' "$offsets.counts" - |
	awk '{ count = $1; $1 = ""; sum[$0] += count } END { for (line in sum) print sum[line], line }' |
	sort -rn | awk -v top="$TOP" 'NR <= top'
rm -f "$offsets.counts"
