set pagination off
set confirm off
set architecture riscv:rv64
set $kernel_syscall = (void *)syscall
add-symbol-file obj/__user_hello.out
disassemble sys_getpid
target remote localhost:1234

thbreak *do_execve
continue
printf "BOOTSTRAP pid=%d frame=%#lx kernel_top=%#lx\n", current->pid, current->tf, current->kstack + 8192
if (current->tf != (struct trapframe *)(current->kstack + 8192 - 288))
    quit 1
end
thbreak *__trapret
continue
set $frame = (struct trapframe *)$sp
set $entry = $frame->epc
printf "FIRST SRET entry=%#lx stack=%#lx sstatus=%#lx\n", $entry, $frame->gpr.sp, $frame->status
if (($frame->status & 0x100) != 0 || $frame->gpr.sp != 0x80000000)
    quit 1
end
thbreak *$entry
continue
printf "USER ENTRY pc=%#lx sp=%#lx\n", $pc, $sp
x/i $pc

thbreak *$user_ecall
continue
set $call_pc = $pc
set $user_sp = $sp
printf "BEFORE ECALL pc=%#lx a0=%lu user_sp=%#lx\n", $call_pc, $a0, $user_sp
x/i $pc
if ($a0 != 18)
    quit 1
end
thbreak *__alltraps if ($scause == 8 && $a0 == 18)
continue
set $kernel_top = $sscratch
printf "ECALL scause=%lu sepc=%#lx a0=%lu user_sp=%#lx kernel_top=%#lx satp=%#lx\n", $scause, $sepc, $a0, $sp, $kernel_top, $satp
if ($sepc != $call_pc || $sp != $user_sp)
    quit 1
end

thbreak *trap
continue
set $frame = (struct trapframe *)$a0
printf "TRAP FRAME frame=%#lx saved_sp=%#lx saved_pc=%#lx sstatus=%#lx\n", $a0, $frame->gpr.sp, $frame->epc, $frame->status
if ($a0 != $kernel_top - 288 || $frame->gpr.sp != $user_sp || $frame->cause != 8 || $frame->epc != $call_pc)
    quit 1
end

thbreak *$kernel_syscall
continue
set $pid = current->pid
printf "DISPATCH number=%lu resume_pc=%#lx pid=%d\n", $frame->gpr.a0, $frame->epc, $pid
if ($frame->epc != $call_pc + 4 || $frame->gpr.a0 != 18)
    quit 1
end

thbreak *__trap_sret
continue
x/i $pc
printf "SRET sepc=%#lx a0=%lu sp=%#lx sscratch=%#lx\n", $sepc, $a0, $sp, $sscratch
if ($sepc != $call_pc + 4 || $a0 != $pid || $sp != $user_sp || $sscratch != $kernel_top)
    quit 1
end

thbreak *($call_pc + 4)
continue
printf "USER RESUME pc=%#lx return=%lu\n", $pc, $a0
if ($pc != $call_pc + 4 || $a0 != $pid)
    quit 1
end
echo PASS user ecall round trip\n
detach
quit
