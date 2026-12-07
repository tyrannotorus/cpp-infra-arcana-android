#!/usr/bin/env bash

set -eu

# Script used for normalizing .ogg audio files to 44100 Hz.
#
# NOTE: Requires ffmpeg.
#
# E.g. "sudo apt install ffmpeg"
#
#
# NOTE: To see information from an audio file, run:
#
#  ffprobe -i <filename>
#

probe() {
    # $1 = stream field, $2 = file
    ffprobe \
        -v error \
        -select_streams a:0 \
        -show_entries "stream=$1" \
        -of \
        default=noprint_wrappers=1:nokey=1 \
        "$2"
}

for f in "$@"; do
    rate=$(probe sample_rate "$f")
    channels=$(probe channels "$f")

    if [[ "${rate}" == 44100 && "${channels}" == 1 ]]; then
        continue
    fi

    echo "Normalizing: ${f} (${rate} Hz, ${channels} ch)"
    tmp_file="$(dirname "$f")/tmp.$(basename "$f")"
    ffmpeg -nostdin -v error -y -i "$f" -map 0:a:0 -ar 44100 -ac 1 "${tmp_file}"
    mv "${tmp_file}" "$f"
done
