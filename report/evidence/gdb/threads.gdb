set pagination off
set confirm off
set print pretty on
set trace-commands on
set architecture riscv:rv64
target remote localhost:1238
thbreak *proc_init
continue
printf "PROCESS INITIALIZATION\n"
thbreak *cpu_idle
continue
set $idle = idleproc
set $newproc = initproc
set $newtf = initproc->tf
printf "IDLE AND INIT READY\n"
p current->pid
p nr_process
p sizeof(struct context)
p sizeof(struct trapframe)
p/x $newproc->context
p/x *$newtf
if !(current == $idle && $idle->pid == 0 && $newproc->pid == 1 && nr_process == 2)
  printf "FAIL: initial process identity\n"
  quit 1
end
if !(sizeof(struct context) == 112 && sizeof(struct trapframe) == 288)
  printf "FAIL: context/frame size\n"
  quit 1
end
if !($newproc->context.ra == (unsigned long)forkret && $newproc->context.sp == (unsigned long)$newtf)
  printf "FAIL: initial context chain\n"
  quit 1
end
thbreak *proc_run
continue
printf "SCHEDULER SELECTED INIT\n"
bt
p current->pid
p ((struct proc_struct *)$a0)->pid
if !(current == $idle && $a0 == (unsigned long)$newproc)
  printf "FAIL: schedule target\n"
  quit 1
end
thbreak *switch_to
continue
printf "SWITCH ENTRY AND SV39 SATP\n"
set $from = (struct context *)$a0
set $to = (struct context *)$a1
p current->pid
p/x $satp
p/x $a0
p/x $a1
p/x $sp
if !(current == $newproc && $from == &$idle->context && $to == &$newproc->context)
  printf "FAIL: current/context consistency\n"
  quit 1
end
if !(((unsigned long)$satp >> 60) == 8 && ($satp & 0xfffffffffff) == (boot_pgdir_pa >> 12))
  printf "FAIL: Sv39 root page number\n"
  quit 1
end
set $old_ra = $ra
set $new_ra = $to->ra
set $old_sp = $sp
set $new_sp = $to->sp
set $old_s0 = $s0
set $new_s0 = $to->s0
set $old_s1 = $s1
set $new_s1 = $to->s1
set $old_s2 = $s2
set $new_s2 = $to->s2
set $old_s3 = $s3
set $new_s3 = $to->s3
set $old_s4 = $s4
set $new_s4 = $to->s4
set $old_s5 = $s5
set $new_s5 = $to->s5
set $old_s6 = $s6
set $new_s6 = $to->s6
set $old_s7 = $s7
set $new_s7 = $to->s7
set $old_s8 = $s8
set $new_s8 = $to->s8
set $old_s9 = $s9
set $new_s9 = $to->s9
set $old_s10 = $s10
set $new_s10 = $to->s10
set $old_s11 = $s11
set $new_s11 = $to->s11
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
si
printf "AFTER 28 SWITCH INSTRUCTIONS\n"
p/x *$from
p/x $sp
p/x $ra
if !($from->ra == $old_ra && $ra == $new_ra)
  printf "FAIL: switch register ra\n"
  quit 1
end
if !($from->sp == $old_sp && $sp == $new_sp)
  printf "FAIL: switch register sp\n"
  quit 1
end
if !($from->s0 == $old_s0 && $s0 == $new_s0)
  printf "FAIL: switch register s0\n"
  quit 1
end
if !($from->s1 == $old_s1 && $s1 == $new_s1)
  printf "FAIL: switch register s1\n"
  quit 1
end
if !($from->s2 == $old_s2 && $s2 == $new_s2)
  printf "FAIL: switch register s2\n"
  quit 1
end
if !($from->s3 == $old_s3 && $s3 == $new_s3)
  printf "FAIL: switch register s3\n"
  quit 1
end
if !($from->s4 == $old_s4 && $s4 == $new_s4)
  printf "FAIL: switch register s4\n"
  quit 1
end
if !($from->s5 == $old_s5 && $s5 == $new_s5)
  printf "FAIL: switch register s5\n"
  quit 1
end
if !($from->s6 == $old_s6 && $s6 == $new_s6)
  printf "FAIL: switch register s6\n"
  quit 1
end
if !($from->s7 == $old_s7 && $s7 == $new_s7)
  printf "FAIL: switch register s7\n"
  quit 1
end
if !($from->s8 == $old_s8 && $s8 == $new_s8)
  printf "FAIL: switch register s8\n"
  quit 1
end
if !($from->s9 == $old_s9 && $s9 == $new_s9)
  printf "FAIL: switch register s9\n"
  quit 1
end
if !($from->s10 == $old_s10 && $s10 == $new_s10)
  printf "FAIL: switch register s10\n"
  quit 1
end
if !($from->s11 == $old_s11 && $s11 == $new_s11)
  printf "FAIL: switch register s11\n"
  quit 1
end
thbreak *forkret
si
printf "FIRST FORKRET\n"
p/x $pc
thbreak *forkrets
continue
p/x $a0
if !($a0 == (unsigned long)$newtf)
  printf "FAIL: forkrets frame argument\n"
  quit 1
end
thbreak *__trapret
continue
p/x $sp
if !($sp == (unsigned long)$newtf)
  printf "FAIL: forkrets installed the new frame\n"
  quit 1
end
thbreak *0xffffffffc0200de0
continue
printf "BEFORE FIRST SRET\n"
p/x $sp
p/x $sepc
p/x $sstatus
p/x $s0
p/x $s1
if !($sp == $newproc->kstack + 8192 && $sepc == (unsigned long)kernel_thread_entry)
  printf "FAIL: restored kernel stack/EPC\n"
  quit 1
end
if !($s0 == (unsigned long)init_main && $s1 == $newtf->gpr.s1 && ($sstatus & 0x122) == 0x120)
  printf "FAIL: function/argument/SPP/SPIE/SIE\n"
  quit 1
end
thbreak *kernel_thread_entry
si
printf "KERNEL THREAD ENTRY AFTER SRET\n"
p/x $pc
p/x $sstatus
if !($pc == (unsigned long)kernel_thread_entry && ($sstatus & 0x102) == 2)
  printf "FAIL: sret return state\n"
  quit 1
end
si
if !($a0 == $newtf->gpr.s1)
  printf "FAIL: thread argument moved into a0\n"
  quit 1
end
thbreak *init_main
si
printf "INIT MAIN EXECUTES\n"
p current->pid
x/s $a0
if !(current == $newproc && $pc == (unsigned long)init_main)
  printf "FAIL: init_main reached\n"
  quit 1
end
printf "PASS: threads - Sv39, 14 context registers, first frame/sret and init argument\n"
detach
quit
