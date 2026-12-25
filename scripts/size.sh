#!/bin/sh
# Prints the size of every binary and its sections; fails if a budget is exceeded.
# A binary is a file without extension under build/; <binary>.elf, when present,
# is the same image with its section headers.
cd "$(dirname "$0")/.." || exit 1
status=0

for bin in $(find build -type f ! -name '*.*' 2>/dev/null | sort); do
	if ! awk -v b="$bin" '$1 == b { found = 1 } END { exit !found }' budget.txt; then
		echo "ERREUR : $bin n'a pas de budget dans budget.txt" >&2
		status=1
	fi
done

while read -r bin budget; do
	case $bin in ''|'#'*) continue ;; esac
	if [ ! -f "$bin" ]; then
		echo "ERREUR : $bin absent (lancer make)" >&2
		status=1
		continue
	fi
	size=$(stat -c %s "$bin")
	echo "$bin : $size octets (budget $budget)"
	if [ -f "$bin.elf" ]; then
		size -A -d "$bin.elf" | awk -v total="$size" '
			$1 == ".bss" { bss = $2; next }
			/^\./ { printf "  %-18s %6d\n", $1, $2; sum += $2 }
			END {
				printf "  %-18s %6d\n", "en-têtes ELF", total - sum
				printf "  %-18s %6d  (mémoire seulement)\n", ".bss", bss
			}'
	fi
	if [ "$size" -gt "$budget" ]; then
		echo "ERREUR : $bin dépasse son budget de $((size - budget)) octets" >&2
		status=1
	fi
done < budget.txt

exit $status
