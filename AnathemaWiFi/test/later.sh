# later.sh, sourced by run.sh after red.sh: the lists of planted faults take most of the time and share no file they write, so they are
# gathered and run at the end, one per processor.	later MAKER COMMAND...	MAKER: iwl, mt76, qwx or all.
# LISTS_PART=2/3: the second of three shares of about equal time (list_times), the rest on other computers. PART=tests (run.sh): none of them.
# PARTS_LOG=file: the names of all lists and of those run here are added to it, for tools/ci/kext_parts_check.py.	LISTS_AT_ONCE=n: that many. MAKERS="iwl qwx": only those makers' lists and those of all; every other list is named as NOT RUN
LATER=() NOT_RUN=()
later() {
	local m=$1; shift
	local c; c=$(printf '%q ' "$@")
	case " ${MAKERS:-iwl mt76 qwx} all " in
	*" $m "*) LATER+=("$c") ;;
	*) NOT_RUN+=("$(tr ' ' '\n' <<< "$*" | grep '\.sh$') ($m)") ;;
	esac
}
run_one() {	# NUMBER COMMAND
	local s=$SECONDS rc what; what=$(name_of "$2")
	eval "$2" > "$t/later.$1" 2>&1; rc=$?
	echo $rc > "$t/later.$1.rc"; echo "$what" > "$t/later.$1.what"
	until mkdir "$t/later.lock" 2> /dev/null; do sleep 1; done
	echo "== $what: rc $rc, $((SECONDS - s)) s"; cat "$t/later.$1"
	rmdir "$t/later.lock"
}
name_of() {	# COMMAND as later holds it: its name, the same on every computer
	local w what=; eval "set -- $1"
	for w; do case $w in env | bash | *.o | OBJS=* | OBJS_MT=* | OBJS_QWX=* | OI=* | OM=* | OQ=* | OR=* | INC=* | NOINC=*) ;; *) what+="${what:+ }$w" ;; esac; done
	printf '%s' "$what"
}
# LATER becomes share k of n: longest first, each to the share with the least so far (list_times: seconds on GitHub's runner; not in it: 300).
# Every list is in exactly one share, a new one too
share() {	# k n
	local i w name secs load=() least j
	for ((j = 0; j < $2; j++)); do load[j]=0; done
	local all=("${LATER[@]}"); LATER=()
	while read -r secs i; do
		least=0; for ((j = 1; j < $2; j++)); do [ "${load[j]}" -ge "${load[least]}" ] || least=$j; done
		load[least]=$((load[least] + secs))
		[ $((least + 1)) != "$1" ] || LATER+=("${all[i]}")
	done < <(for i in "${!all[@]}"; do
		name=$(name_of "${all[i]}")
		secs=$(awk -F'\t' -v n="$name" '$2 == n { print $1; exit }' test/list_times)
		echo "${secs:-300} $i"
	done | sort -k1,1nr -k2,2n)
	echo "LISTS_PART=$1/$2: ${#LATER[@]} of ${#all[@]} lists, about ${load[$1 - 1]} processor seconds"
}
run_later() {
	local n=0 c k at=${LISTS_AT_ONCE:-$(nproc 2> /dev/null || getconf _NPROCESSORS_ONLN)}
	if [ -n "${PARTS_LOG:-}" ]; then
		echo "part ${part:-all}" >> "$PARTS_LOG"
		for c in "${LATER[@]}"; do echo "list $(name_of "$c")" >> "$PARTS_LOG"; done
	fi
	if [ "${part:-}" = tests ]; then echo "PART=tests: ${#LATER[@]} lists of planted faults run in the other parts"; LATER=()
	elif [ -n "${LISTS_PART:-}" ]; then share "${LISTS_PART%/*}" "${LISTS_PART#*/}"; fi
	for c in "${LATER[@]}"; do
		while [ "$(jobs -rp | wc -l)" -ge "$at" ]; do wait -n || :; done
		n=$((n + 1)); run_one $n "$c" &
	done
	wait
	for ((k = 1; k <= n; k++)); do		# a list that left no result was killed: red as well
		[ "$(cat "$t/later.$k.rc" 2> /dev/null)" = 0 ] || RED+=("list: $(cat "$t/later.$k.what" 2> /dev/null || echo "number $k, no result")")
	done
	for c in "${LATER[@]}"; do
		[ -z "${PARTS_LOG:-}" ] || echo "ran $(name_of "$c")" >> "$PARTS_LOG"
	done
	[ ${#NOT_RUN[@]} = 0 ] || { echo "NOT RUN, ${#NOT_RUN[@]} lists of planted faults (MAKERS=$MAKERS):"; printf '  %s\n' "${NOT_RUN[@]}"; }
}
