#!/usr/bin/env bash

target_dir="${1:-USB_DATA}"
cd -- "$target_dir" || exit 1

for n in {001..100}; do
    filename="$n.txt"
    if [[ -e "$filename" || -L "$filename" ]]; then
        printf '同名のファイルがあります: %s\n' "$filename" >&2
        exit 1
    fi
done

set -o noclobber
for n in {001..100}; do
    filename="$n.txt"
    printf '%s' "$filename" > "$filename" || exit 1
done
