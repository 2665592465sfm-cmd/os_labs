#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
make -j4
gdb=${GDB:-riscv64-unknown-elf-gdb}
qemu=${QEMU:-qemu-system-riscv64}
objdump=${OBJDUMP:-riscv64-unknown-elf-objdump}
nm=${NM:-riscv64-unknown-elf-nm}
user_ecall=$("$objdump" -d --disassemble=sys_getpid obj/__user_hello.out |
    awk '$3 == "ecall" {sub(/:$/, "", $1); print "0x" $1}')
guest_sret=$("$nm" bin/kernel | awk '$3 == "__trap_sret" {print "0x" $1}')
[[ -n "$user_ecall" && -n "$guest_sret" ]]
log=$(mktemp)
qemu_args=(-machine virt -nographic -bios default
    -device loader,file=bin/ucore.img,addr=0x80200000 -gdb tcp:127.0.0.1:1234 -S)
if [[ ${1:-} == host ]]; then
    qemu_debug=${QEMU_DEBUG:-$HOME/os-course/toolchains/qemu-4.1.1-debug/riscv64-softmmu/qemu-system-riscv64}
    gdb -q -nx -batch -ex "set \$user_ecall = $user_ecall" -ex "set \$guest_sret = $guest_sret" \
        -x tools/trace_ecall_qemu.gdb --args "$qemu_debug" "${qemu_args[@]}" > "$log" 2>&1 &
else
    "$qemu" "${qemu_args[@]}" > "$log" 2>&1 &
fi
qemu_pid=$!
cleanup() {
    kill "$qemu_pid" 2>/dev/null || true
    cat "$log"
    rm -f "$log"
}
trap cleanup EXIT
sleep 1
kill -0 "$qemu_pid"
timeout 45s "$gdb" -q -nx -batch bin/kernel -ex "set \$user_ecall = $user_ecall" -x tools/trace_ecall.gdb
timeout 10s tail --pid="$qemu_pid" -f /dev/null
wait "$qemu_pid"
grep -Fq 'hello pass.' "$log"
grep -Fq 'init check memory pass.' "$log"
if [[ ${1:-} == host ]]; then
    grep -Fq 'PASS QEMU delegates the user ecall to supervisor' "$log"
    grep -Fq 'PASS QEMU returns the syscall from supervisor to user' "$log"
    grep -Fq 'HOST TCG ECALL' "$log"
    grep -Fq 'HOST TCG SRET' "$log"
fi
