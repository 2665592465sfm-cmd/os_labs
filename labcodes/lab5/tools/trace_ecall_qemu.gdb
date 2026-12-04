set pagination off
set confirm off
set disable-randomization off
tbreak trans_ecall if ctx->base.pc_next == $user_ecall
commands
    silent
    printf "HOST TCG ECALL guest_pc=%#lx\n", ctx->base.pc_next
    continue
end
tbreak trans_sret if ctx->base.pc_next == $guest_sret
commands
    silent
    printf "HOST TCG SRET guest_pc=%#lx\n", ctx->base.pc_next
    continue
end
tbreak riscv_cpu_do_interrupt if cs->exception_index == 8 && ((RISCVCPU *)cs)->env.priv == 0 && ((RISCVCPU *)cs)->env.gpr[10] == 18
run
set $env = &((RISCVCPU *)cs)->env
set $call_pc = $env->pc
printf "HOST BEFORE priv=%lu cause=%d pc=%#lx a0=%lu medeleg=%#lx stvec=%#lx\n", $env->priv, cs->exception_index, $call_pc, $env->gpr[10], $env->medeleg, $env->stvec
if (($env->medeleg & 0x100) == 0)
    quit 1
end
bt 4
finish
printf "HOST AFTER priv=%lu scause=%lu sepc=%#lx pc=%#lx\n", $env->priv, $env->scause, $env->sepc, $env->pc
if ($env->priv != 1 || $env->scause != 8 || $env->sepc != $call_pc || $env->pc != ($env->stvec & ~3))
    quit 1
end
echo PASS QEMU delegates the user ecall to supervisor\n

tbreak helper_sret if env->priv == 1 && env->sepc == $call_pc + 4 && env->gpr[10] == 2
continue
set $return_env = env
set $return_pc = env->sepc
printf "HOST SRET BEFORE priv=%lu pc=%#lx sepc=%#lx spp=%lu spie=%lu\n", env->priv, cpu_pc_deb, $return_pc, (env->mstatus >> 8) & 1, (env->mstatus >> 5) & 1
if (($return_env->mstatus & 0x100) != 0)
    quit 1
end
finish
printf "HOST SRET AFTER priv=%lu sepc=%#lx sie=%lu\n", $return_env->priv, $return_env->sepc, ($return_env->mstatus >> 1) & 1
if ($return_env->priv != 0 || $return_env->sepc != $return_pc)
    quit 1
end
echo PASS QEMU returns the syscall from supervisor to user\n
continue
