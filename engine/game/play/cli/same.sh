#!/usr/bin/env bash
# Is the game the same one way as another? From every save of a folder the player goes on twice, with the same seed and the
# same thumbs, once each way, and what would be saved is compared second by second. Where the two part it is played again up
# to there, step by step, and the first step and the things that are not the same are named.
#
#   same.sh RAGE_PLAY GAMEDIR SAVES [COMMAND...]
#
#   A="..."    options of the one way (none)
#   B="..."    options of the other way (--draws). Others that should be the same as none: "--draws --pictures", "--asks";
#              and with A="--frames 60": B="--frames 30", 15, 120 or uneven
#   SECONDS_EACH=60   so long is each played. Whoever is done earlier, or stands about most of the time, has not been
#              compared: that is a failure as well
#   JOBS=4  SEED=500  OUT=folder for what they tell (one of its own, which is thrown away)
#
# The saves are copied, never changed. 0: all the same, but for looks. 1: some are not. 2: some could not be compared.
set -u
[ $# -ge 3 ] || { sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'; exit 64; }
export PLAY=$(realpath "$1") GAME=$(realpath "$2") A=${A:-} B=${B:---draws} SEED=${SEED:-500}
saves=$(realpath "$3"); shift 3
[ $# -gt 0 ] || set -- wait 12 try close try arrow 25 try hunt 15 try arrow 25 try wander 20 300 try arrow 30 try hunt 60 try wander 20 300
if [ -n "${OUT:-}" ]; then mkdir -p "$OUT"; OUT=$(realpath "$OUT"); else OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT; fi
export OUT TICKS=$((${SECONDS_EACH:-60} * 60))

one() {
    save=$1; shift
    n=$(basename "$save" .sav); d=$OUT/$n; mkdir -p "$d"
    # A thought of the bot with --frames is four steps long.
    per=60; case "$A $B" in *--frames*) per=15;; esac
    end=$((TICKS * per / 60))
    go() {  # NAME OPTIONS MORE COMMANDS
        name=$1 how=$2 more=$3; shift 3
        cp "$save" "$d/$name.sav"
        # shellcheck disable=SC2086
        "$PLAY" "$GAME" continue --seed "$SEED" $how $more --save "$d/$name.sav" --out "$d" "$@" > "$d/$name.txt" 2>&1
    }
    # What is drawn is another matter where only one of them has pictures.
    seen=1; case "$A $B" in *--pictures*) seen=0;; esac
    sums() { grep -a ' sums: kept' "$d/$1.txt" | awk -v s=$seen '{print $4, s ? $6 : "", $NF}' > "$d/$1.sums"; }
    go a "$A" "--sums --end-at $end" "$@"; go b "$B" "--sums --end-at $end" "$@"
    sums a; sums b
    at=$(cmp "$d/a.sums" "$d/b.sums" 2>&1 | sed -n 's/.*line \([0-9]*\).*/\1/p')
    if [ -z "$at" ]; then
        for w in a b; do
            grep -aq "^ended after $end steps" "$d/$w.txt" && continue
            echo "NOT COMPARED  $n: way $w was over after $(wc -l < "$d/$w.sums") s: $(tail -n 1 "$d/$w.txt" | cut -c1-110)"; return
        done
        # One who only stands about shows nothing.
        busy=$(awk '{print $NF}' "$d/a.sums" | uniq | wc -l); all=$(wc -l < "$d/a.sums")
        if [ $((busy * 4)) -lt "$all" ]; then echo "NOT COMPARED  $n: he did something in only $busy of $all s"; return; fi
        echo "same          $n"; return
    fi
    if cmp -s <(awk '{print $1, $NF}' "$d/a.sums") <(awk '{print $1, $NF}' "$d/b.sums"); then
        echo "LOOKS OTHER   $n: all that a save holds is the same, but from second $at on not what is drawn or shown"; return
    fi
    from=$(((at - 1) * per)); [ "$from" -gt 0 ] || from=1
    go a2 "$A" "--sums --things-from $from --things-to $((at * per)) --end-at $((at * per))" "$@"
    go b2 "$B" "--sums --things-from $from --things-to $((at * per)) --end-at $((at * per))" "$@"
    for w in a2 b2; do grep -a '^thing' "$d/$w.txt" | sort -t "$(printf '\t')" -k2,2n -s > "$d/$w.things"; done
    # Of the first step that is not the same all that is not.
    awk -F '\t' -v n="$n" -v at="$at" '
        { k = $2 "\t" $4 } NR == FNR { a[k] = $5; when[k] = $3; next } { b[k] = $5; when[k] = $3 }
        END {
            first = -1
            for (k in when) if (a[k] != b[k]) { split(k, p, "\t"); if (first < 0 || p[1] + 0 < first) first = p[1] + 0 }
            if (first < 0) { print "NOT THE SAME  " n ": in second " at ", but nothing that has a name; see what is drawn or pressed"; exit }
            line = ""; more = 0
            for (k in when) if (a[k] != b[k]) { split(k, p, "\t"); if (p[1] + 0 == first) { t = when[k]; if (p[2] ~ /^the rest/) rest = 1; else if (++more <= 6) line = line (line == "" ? "" : "; ") p[2] } }
            if (more > 6) line = line "; and " more - 6 " more"
            if (line == "") line = "only the rest of the level: random numbers, clocks or who comes next"
            print "NOT THE SAME  " n ": step " first ", " t " s of the level: " line
        }' "$d/a2.things" "$d/b2.things"
}
export -f one
begun=$(date +%s)
find "$saves" -maxdepth 1 -name '*.sav' -size +0 | sort | xargs -r -d '\n' -P "${JOBS:-4}" -I{} bash -c 'one "$@"' _ {} "$@" | tee "$OUT/all"
all=$(wc -l < "$OUT/all") same=$(grep -c '^same' "$OUT/all") looks=$(grep -c '^LOOKS' "$OUT/all") other=$(grep -c '^NOT THE SAME' "$OUT/all")
echo "$same of $all the same, $looks but for its looks, $other not, $((all - same - looks - other)) not compared; [$A] against [$B], $(($(date +%s) - begun)) s"
[ "$all" -gt 0 ] || exit 2
[ "$other" -eq 0 ] || exit 1
[ $((same + looks)) -eq "$all" ] || exit 2
