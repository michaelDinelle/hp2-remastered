#!/bin/bash
# run.sh SECONDS [arguments]: starts the game unseen and silent, on its own home folder; prints what it reports
s=$1; shift
export COS_ART=$PWD/art/ COS_HIDDEN=${COS_HIDDEN-1} COS_LOG=${COS_LOG-1}
perl -e 'alarm shift; exec @ARGV' $s build/mac/chamber build/game "$@" 2>&1
