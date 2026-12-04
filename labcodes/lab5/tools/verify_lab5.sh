#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
mode=${1:-eager}
case "$mode" in
    eager) cow=0 ;;
    cow) cow=1 ;;
    *) printf 'Usage: bash %s [eager|cow]\n' "$0" >&2; exit 2 ;;
esac

scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
tar -C "$root" --exclude=bin --exclude=obj --exclude=.git -cf - . |
    tar -C "$scratch" -xf -
cd "$scratch"
cp tools/tests/lab5_edges.c user/
make -j4 LAB5_COW="$cow" build-lab5_edges

qemu=${QEMU:-qemu-system-riscv64}
timeout 25s "$qemu" -machine virt -nographic -bios default \
    -device loader,file=bin/ucore.img,addr=0x80200000 > run.txt 2>&1 || {
    cat run.txt
    exit 1
}
cat run.txt
for expected in \
    'PASS failed exec preserves old image' \
    'PASS private fork and wait after invalid pointer' \
    'PASS exec replacement exits with status 91' \
    'PASS failed load after old image release exits cleanly' \
    'PASS genuine read-only mapping stays read-only after fork' \
    'PASS orphan ran after original parent exit' \
    'init check memory pass.'; do
    grep -Fq "$expected" run.txt
done
printf 'PASS lifecycle edge cases (%s)\n' "$mode"
