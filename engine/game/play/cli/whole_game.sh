#!/usr/bin/env bash
# The whole game, played by the bot from the Ark to the names at the end, once for each seed.
#
#   whole_game.sh RAGE_PLAY GAMEDIR OUT SEED...
#
#   RAGE_PLAY   the program, built with optimization
#   GAMEDIR     the player's own copy of the game: base, virtualtextures
#   OUT         a folder outside of the repository: a log and a save for each seed. They are made from the game: never publish them.
#
#   JOBS=N      so many at the same time; 2 if it is not given
#   OPTIONS=..  instead of "--person --damage 0.6 --files"; leave out --files where virtualtextures is not there
#   FROM=FILE   on from this save instead of from the Ark
#   STILL=S     seconds of the game without a new level or a change of any job after which a run counts as standing still; 5400
#   ONEGO=1     all in one process that never reads its save, as in the app while it runs; without it every change of level and
#               every "resume" goes through the save. What is right only after loading, or only without, shows by the difference
#   KEEP=1      keeps a save of every level as it was entered, so that a place can be played again from there
#
# After a mission that failed it goes on from the last save, as the app does.
# One line for each seed at the end: END with the falls and the missions lost, or STANDS STILL, STOPPED (a crash, or no more to do) with the
# level and the save to go on from. Fails if any of them did not get to the end.
# Fails, too, if a level's script went round without an end, other than where the game's own script is known to.
# The same program, seed, options and save give the same run, step by step: a fault comes again, and one mended goes on from it.
set -u
if [ $# -lt 4 ]; then sed -n '2,/^set/{/^set/d;s/^# \{0,1\}//;p}' "$0"; exit 2; fi

one() {
    local play=$1 game=$2 out=$3 seed=$4 log=$3/$4.txt save=$3/$4.sav rounds="" i pid
    local common="--seed $seed --size 64x36 --out $out/$seed.pictures --able --thrifty --log ${OPTIONS:---person --damage 0.6 --files}"
    local begun=$SECONDS first=""
    # The first settlement, Wellspring and the way to the doctor go by a list of steps, all the rest only by the arrow.
    if [ -n "${FROM:-}" ]; then
        cp "$FROM" "$save" && : > "$log"
        if [ -n "${ONEGO:-}" ]; then common="$common --loads never"; fi
    elif [ -n "${ONEGO:-}" ]; then
        rm -f "$save" && : > "$log"
        common="$common --loads never" first="ark loop story town things resume"
    else
        rm -f "$save"
        "$play" "$game" step:ark --save "$save" $common ark loop story town things resume > "$log" 2>&1
    fi
    # "no" is for the start of a mail run, which it may have said yes to and would stand before for ever.
    for i in $(seq 350); do rounds="$rounds try press no try outfit try arrow 120 try fetch 5 try hunt 20 try fetch 5 try talk 40 event try agree try talk 30 event close try restart try press no try travel"; done
    "$play" "$game" $([ -n "$first" ] && echo step:ark || echo continue) --save "$save" $common $first try resume $rounds state things >> "$log" 2>&1 &
    pid=$!
    local entered=0 now
    while kill -0 $pid 2> /dev/null; do
        sleep 10
        now=$(grep -c '^loaded: ' "$log")
        if [ -n "${KEEP:-}" ] && [ "$now" -gt "$entered" ]; then cp "$save" "$out/$seed.$(printf %03d "$now").sav" 2> /dev/null; fi
        entered=$now
        if [ "$(still "$log")" -gt "${STILL:-5400}" ]; then kill $pid 2> /dev/null; echo "STANDS STILL" >> "$log"; break; fi
    done
    wait $pid 2> /dev/null
    local code=$? how=STOPPED
    if grep -q '^the end of the game' "$log"; then how=END; elif grep -q '^STANDS STILL' "$log"; then how="STANDS STILL"; fi
    echo "$seed: $how in $(grep '^loaded: ' "$log" | tail -1 | sed 's/^loaded: \([^,]*\),.*/\1/'), $(grep -c '^loaded: ' "$log") levels, $(grep -c ' Died player1' "$log") falls, $(grep -c '  mission failed$' "$log") missions lost, $(((SECONDS - begun) / 60)) minutes, code $code, $save" | tee "$out/$seed.result"
}

# How long, in seconds of the game, nothing has got on. The clock begins anew with each level.
still() {
    awk '/^loaded: /{since = 0; last = 0} $1 ~ /^[0-9]+\.[0-9]+$/{ last = $1 } / LevelTransition | JobChanged /{since = $1} END{printf "%d\n", (last > since) ? last - since : 0}' "$1"
}

export -f one still
play=$(realpath "$1") game=$(realpath "$2")
mkdir -p "$3" && out=$(realpath "$3") || exit 2
shift 3
cd "$out" || exit 2
printf '%s\n' "$@" | xargs -P "${JOBS:-2}" -I{} bash -c 'one "$@"' _ "$play" "$game" "$out" {}
bad=0
# There somebody who is taken away is asked to go on moving; the machine lets it try twice a second.
known='power_surge: no end in searchLoop$'
for seed in "$@"; do
    grep -q ': END ' "$out/$seed.result" || bad=1
    endless=$(grep "  the script of .*: no end in " "$out/$seed.txt" | grep -v "$known" | sed 's/^ *[0-9.]* *//' | sort -u)
    if [ -n "$endless" ]; then echo "$seed: $endless"; bad=1; fi
done
exit $bad
