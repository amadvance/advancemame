#!/bin/bash
#
# Set the git repository in the current directory exactly as another local one,
# like a pull from it followed by a git reset --hard.
#
# Usage: ./reset_from.sh <source directory>
#
# It's only for the test repositories, cloned from GitHub with https and without
# the possibility to push. It refuses to run on the main one, that uses ssh.
#
# The uncommitted changes and the local commits of the current directory are lost.
# The untracked and ignored files, like obj/, are kept.
#

set -e

if [ $# -ne 1 ]; then
	echo "Usage: $0 <source directory>" >&2
	exit 1
fi

SRC=$(readlink -e "$1") || { echo "Missing directory $1" >&2; exit 1; }

cd "$(git rev-parse --show-toplevel)"

# the reset would destroy the work in a repository used for the development
URL=$(git remote get-url --push origin)
case "$URL" in
https://*/advancemame|https://*/advancemame.git)
	;;
*)
	echo "Refusing to run on $PWD, it is not a read-only clone of AdvanceMAME." >&2
	echo "It can push to $URL" >&2
	exit 1
	;;
esac

git fetch "$SRC" master
git checkout -f master
git reset --hard FETCH_HEAD
