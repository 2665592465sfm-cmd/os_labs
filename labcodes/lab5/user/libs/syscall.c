#include <defs.h>
#include <unistd.h>
#include <syscall.h>

static inline int syscall(uintptr_t num, uintptr_t first, uintptr_t second,
                          uintptr_t third, uintptr_t fourth)
{
    register uintptr_t a0 asm("a0") = num;
    register uintptr_t a1 asm("a1") = first;
    register uintptr_t a2 asm("a2") = second;
    register uintptr_t a3 asm("a3") = third;
    register uintptr_t a4 asm("a4") = fourth;
    register uintptr_t a5 asm("a5") = 0;
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5) : "memory");
    return (int)a0;
}

int sys_exit(int64_t code) { return syscall(SYS_exit, code, 0, 0, 0); }
int sys_fork(void) { return syscall(SYS_fork, 0, 0, 0, 0); }
int sys_wait(int64_t pid, int *store) { return syscall(SYS_wait, pid, (uintptr_t)store, 0, 0); }
int sys_exec(const char *name, size_t length, const void *binary, size_t size)
{
    return syscall(SYS_exec, (uintptr_t)name, length, (uintptr_t)binary, size);
}
int sys_yield(void) { return syscall(SYS_yield, 0, 0, 0, 0); }
int sys_kill(int64_t pid) { return syscall(SYS_kill, pid, 0, 0, 0); }
int sys_getpid(void) { return syscall(SYS_getpid, 0, 0, 0, 0); }
int sys_putc(int64_t c) { return syscall(SYS_putc, c, 0, 0, 0); }
int sys_pgdir(void) { return syscall(SYS_pgdir, 0, 0, 0, 0); }
