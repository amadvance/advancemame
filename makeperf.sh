#!/bin/sh
# Profile AdvanceMAME from the repository root.
# Usage: sh makeperf.sh [AdvanceMAME options] GAME
# Example: sh makeperf.sh -playback evilngt-perf.inp evilngt
# Defaults to -bench_emu 60. Pass -bench_video SECONDS to include video effects.
#
# Each run goes into profiles/GAME/YYYYMMDDHHMMSS-COMMITID[-dirty].
# Set PERFADV_DIR to use a different archive directory. The -dirty suffix
# indicates that tracked files differ from HEAD.
#
# The run directory contains perf.data, perf.log, the exact executable used,
# a copy of the playback file when available, and run.txt with the command,
# commit, configuration entries and INP hash.
# Playback files are looked up in ${ADVANCE:-$HOME/.advance}/inp by default.
# code.diff captures staged and unstaged changes to tracked files against HEAD.

set -eu

advance_dir=${ADVANCE:-$HOME/.advance}
config=advmame.rc
game=
playback=
inp_dir=$advance_dir/inp
option=
benchmark=
for arg do
	if [ -n "$option" ]; then
		case $option in
			cfg) config=$arg ;;
			playback) playback=$arg ;;
			dir_inp) inp_dir=$arg ;;
		esac
		option=
		continue
	fi
	case $arg in
		-cfg|--cfg|-playback|--playback|-dir_inp|--dir_inp)
			option=${arg#-}
			option=${option#-}
			;;
		-bench_emu|--bench_emu|-misc_bench_emu|--misc_bench_emu|-bench_video|--bench_video|-misc_bench_video|--misc_bench_video)
			benchmark=yes
			option=skip
			;;
		-record|--record|-output|--output|-*_*|--*_*)
			case $arg in
				-no*|--no*|-misc_jit|--misc_jit|-misc_smp|--misc_smp) ;;
				*) option=skip ;;
			esac
			;;
		-*|''|*[!a-zA-Z0-9_]*) ;;
		*) game=$arg ;;
	esac
done

case $config in
	/*|./*) ;;
	*) config=$advance_dir/$config ;;
esac

playback_path=
if [ -n "$playback" ]; then
	case $playback in
		*.*) playback_path=$playback ;;
		*) playback_path=$playback.inp ;;
	esac
	case $playback_path in
		/*) ;;
		*)
			case $inp_dir in
				/*|./*) ;;
				*) inp_dir=$advance_dir/$inp_dir ;;
			esac
			playback_path=$inp_dir/$playback_path
			;;
	esac
	if [ -z "$game" ] && [ -f "$playback_path" ] && [ -r "$playback_path" ] &&
		[ "$(head -c 7 -- "$playback_path")" = ADVINP1 ]; then
		game=$(dd if="$playback_path" bs=1 skip=8 count=33 2>/dev/null | tr -d '\000')
	fi
fi
game=$(printf '%s' "$game" | tr '[:upper:]' '[:lower:]')
case $game in
	''|*[!a-z0-9_]*) game=unknown-game ;;
esac

commit=$(git rev-parse HEAD)
label=$(git rev-parse --short=12 "$commit")
if ! git diff --quiet "$commit" --; then
	label=$label-dirty
fi

parent=${PERFADV_DIR:-profiles}/$game
mkdir -p -- "$parent"
run_dir="$(cd -- "$parent" && pwd -P)/$(date +%Y%m%d%H%M%S)-$label"
(umask 077; mkdir -- "$run_dir")
git diff --binary --no-color --no-ext-diff "$commit" -- > "$run_dir/code.diff"

# Profile the archived copy so perf can resolve the recorded path after a rebuild.
cp --reflink=auto -- ./advmame "$run_dir/advmame"
archived_playback=
if [ -f "$playback_path" ] && [ -r "$playback_path" ]; then
	archived_playback=$run_dir/replay.inp
	cp --reflink=auto -- "$playback_path" "$archived_playback"
	# The last -playback option wins. Use the copy so the hash describes the input read by the emulator.
	set -- "$@" -playback "$archived_playback"
fi
if [ -z "$benchmark" ]; then
	set -- -bench_video 120 "$@"
fi
set -- perf record -o "$run_dir/perf.data" -D 500 -e cycles:u -F 1000 -g --call-graph dwarf -- "$run_dir/advmame" -display_magnify 1 -output window "$@"
{
	printf 'commit: %s\nworking directory: %s\nconfig: %s\n' "$commit" "$PWD" "$config"
	printf 'command:'
	for arg do
		printf " '"
		printf '%s' "$arg" | sed "s/'/'\\\\''/g"
		printf "'"
	done
	printf '\n'
	if [ -r "$config" ]; then
		printf 'config entries:\n'
		awk '$1 ~ /(^|\/)(misc_jit|misc_smp|sync_fps|sync_speed|display_frameskip)$/ { print }' "$config"
	fi
	if [ -n "$playback_path" ]; then
		printf 'playback: %s\n' "$playback"
		if [ -n "$archived_playback" ]; then
			printf 'playback source: %s\n' "$playback_path"
			printf 'playback SHA-256: '
			sha256sum -- "$archived_playback"
		else
			printf 'playback SHA-256 unavailable at %s\n' "$playback_path"
		fi
	fi
} > "$run_dir/run.txt"

printf 'Profile directory: %s\n' "$run_dir"
"$@"
perf report -i "$run_dir/perf.data" --stdio --no-children --sort symbol --percent-limit 0.5 > "$run_dir/perf.log"
cat -- "$run_dir/perf.log"
