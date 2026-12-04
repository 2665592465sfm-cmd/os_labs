#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>

/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void __noreturn forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);
static void switch_pgdir(uintptr_t root);

//lab4 2412396
static void switch_pgdir(uintptr_t root)
{
    write_csr(satp, ((uintptr_t)8 << 60) | (root >> RISCV_PGSHIFT));
    flush_tlb();
}

void proc_run(struct proc_struct *proc)
{
    assert(proc != NULL && proc->state == PROC_RUNNABLE);
    if (proc != current) {
        bool intr_flag;
        local_intr_save(intr_flag);
        struct proc_struct *prev = current;
        current = proc;
        switch_pgdir(proc->pgdir);
        switch_to(&prev->context, &proc->context);
        local_intr_restore(intr_flag);
    }
}

void cpu_idle(void)
{
    while (1) {
        if (current->need_resched) schedule();
    }
}

//lab5 function2 2412396 update alloc_proc
static struct proc_struct *alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(*proc));
    if (proc != NULL) {
        memset(proc, 0, sizeof(*proc));
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->pgdir = boot_pgdir_pa;
        list_init(&proc->list_link);
        list_init(&proc->hash_link);
    }
    return proc;
}


// set_proc_name - set the name of proc
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}






// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void
forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}

//lab5 function2 2412396 update kernel_thread
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    asm volatile("mv %0, gp" : "=r"(tf.gpr.gp));
    asm volatile("mv %0, tp" : "=r"(tf.gpr.tp));
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;
    tf.epc = (uintptr_t)kernel_thread_entry;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}


// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

//lab5 function3 2412396 update copy_mm
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *source = current->mm;
    if (source == NULL) return 0;
    struct mm_struct *mm = source;
    if (!(clone_flags & CLONE_VM)) {
        mm = mm_create();
        if (mm == NULL) return -E_NO_MEM;
        int error = setup_pgdir(mm);
        if (error != 0) {
            mm_destroy(mm);
            return error;
        }
        lock_mm(source);
        error = dup_mmap(mm, source);
        unlock_mm(source);
        if (error != 0) {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
            return error;
        }
    }
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    return 0;
}



//lab5 function2 2412396
static void copy_thread(struct proc_struct *proc, uintptr_t stack, struct trapframe *tf)
{
    uintptr_t top = proc->kstack + KSTACKSIZE;
    proc->tf = (struct trapframe *)(top - sizeof(*tf));
    *proc->tf = *tf;
    proc->tf->gpr.a0 = 0;
    // Keep the initial frame above the active stack of a kernel thread.
    proc->tf->gpr.sp = stack ? stack : (uintptr_t)proc->tf;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}

int do_fork(uint32_t flags, uintptr_t stack, struct trapframe *tf)
{
    if (nr_process >= MAX_PROCESS) return -E_NO_FREE_PROC;
    struct proc_struct *proc = alloc_proc();
    if (proc == NULL) return -E_NO_MEM;
    proc->parent = current;
    int error = setup_kstack(proc);
    if (error != 0) goto drop_pcb;
    error = copy_mm(flags, proc);
    if (error != 0) goto drop_stack;
    copy_thread(proc, stack, tf);
    bool intr_flag;
    local_intr_save(intr_flag);
    proc->pid = get_pid();
    hash_proc(proc);
    set_links(proc);
    wakeup_proc(proc);
    local_intr_restore(intr_flag);
    return proc->pid;
drop_stack:
    put_kstack(proc);
drop_pcb:
    kfree(proc);
    return error;
}


//lab5 function3 2412396
static void release_mm(struct mm_struct *mm)
{
    if (mm != NULL && mm_count_dec(mm) == 0) {
        exit_mmap(mm);
        put_pgdir(mm);
        mm_destroy(mm);
    }
}

static bool read_elf_header(struct elfhdr *elf, const unsigned char *binary, size_t size)
{
    if (size < sizeof(*elf)) return 0;
    memcpy(elf, binary, sizeof(*elf));
    return elf->e_magic == ELF_MAGIC && elf->e_elf[0] == 2 && elf->e_elf[1] == 1 &&
           elf->e_machine == 243 && elf->e_phentsize == sizeof(struct proghdr) &&
           elf->e_phoff <= size && elf->e_phnum <= (size - elf->e_phoff) / sizeof(struct proghdr);
}

static int load_icode(unsigned char *binary, size_t size)
{
    struct elfhdr elf;
    if (!read_elf_header(&elf, binary, size)) return -E_INVAL_ELF;
    assert(current->mm == NULL);

    struct mm_struct *mm = mm_create();
    if (mm == NULL) return -E_NO_MEM;
    int error = setup_pgdir(mm);
    if (error != 0) goto destroy_mm;
    bool entry_ok = 0;
    for (size_t i = 0; i < elf.e_phnum; ++i) {
        struct proghdr ph;
        memcpy(&ph, binary + elf.e_phoff + i * sizeof(ph), sizeof(ph));
        if (ph.p_type != ELF_PT_LOAD) continue;
        error = -E_INVAL_ELF;
        if (ph.p_filesz > ph.p_memsz || ph.p_offset > size || ph.p_filesz > size - ph.p_offset)
            goto destroy_mappings;
        if (ph.p_memsz == 0) continue;
        if (ph.p_va < USERBASE || ph.p_va >= USTACKTOP - USTACKSIZE ||
            ph.p_memsz > USTACKTOP - USTACKSIZE - ph.p_va)
            goto destroy_mappings;
        uintptr_t end = ph.p_va + ph.p_memsz;
        uintptr_t first = ROUNDDOWN(ph.p_va, PGSIZE), limit = ROUNDUP(end, PGSIZE);
        list_entry_t *list = &mm->mmap_list;
        for (list_entry_t *le = list_next(list); le != list; le = list_next(le)) {
            struct vma_struct *vma = le2vma(le, list_link);
            if (first < vma->vm_end && vma->vm_start < limit) goto destroy_mappings;
        }
        uint32_t vm = 0, perm = PTE_U | PTE_A;
        if (ph.p_flags & ELF_PF_R) { vm |= VM_READ; perm |= PTE_R; }
        if (ph.p_flags & ELF_PF_W) { vm |= VM_WRITE | VM_READ; perm |= PTE_W | PTE_R | PTE_D; }
        if (ph.p_flags & ELF_PF_X) {
            vm |= VM_EXEC;
            perm |= PTE_X;
            if (elf.e_entry >= ph.p_va && elf.e_entry < end) entry_ok = 1;
        }
        if (vm == 0) goto destroy_mappings;
        error = mm_map(mm, ph.p_va, ph.p_memsz, vm, NULL);
        if (error != 0) goto destroy_mappings;
        uintptr_t file_end = ph.p_va + ph.p_filesz;
        for (uintptr_t va = first; va < limit; va += PGSIZE) {
            struct Page *page = pgdir_alloc_page(mm->pgdir, va, perm);
            if (page == NULL) { error = -E_NO_MEM; goto destroy_mappings; }
            unsigned char *data = page2kva(page);
            memset(data, 0, PGSIZE);
            uintptr_t low = va < ph.p_va ? ph.p_va : va;
            uintptr_t high = va + PGSIZE < file_end ? va + PGSIZE : file_end;
            if (high > low)
                memcpy(data + (low - va), binary + ph.p_offset + (low - ph.p_va), high - low);
        }
    }
    if (!entry_ok) { error = -E_INVAL_ELF; goto destroy_mappings; }
    error = mm_map(mm, USTACKTOP - USTACKSIZE, USTACKSIZE, VM_READ | VM_WRITE | VM_STACK, NULL);
    if (error != 0) goto destroy_mappings;
    for (uintptr_t va = USTACKTOP - 4 * PGSIZE; va < USTACKTOP; va += PGSIZE) {
        struct Page *page = pgdir_alloc_page(mm->pgdir, va,
                                          PTE_U | PTE_R | PTE_W | PTE_A | PTE_D);
        if (page == NULL) { error = -E_NO_MEM; goto destroy_mappings; }
        memset(page2kva(page), 0, PGSIZE);
    }

    mm_count_inc(mm);
    current->mm = mm;
    current->pgdir = PADDR(mm->pgdir);
    switch_pgdir(current->pgdir);
    struct trapframe *tf = current->tf;
    uintptr_t status = tf->status;
    memset(tf, 0, sizeof(*tf));
    tf->gpr.sp = USTACKTOP;
    tf->epc = elf.e_entry;
    tf->status = (status | SSTATUS_SPIE) & ~(SSTATUS_SPP | SSTATUS_SIE);
    return 0;

destroy_mappings:
    exit_mmap(mm);
    put_pgdir(mm);
destroy_mm:
    mm_destroy(mm);
    return error;
}

int do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    char new_name[PROC_NAME_LEN + 1] = {0};
    struct mm_struct *mm = current->mm;
    if (len == 0 || size < sizeof(struct elfhdr) ||
        !user_mem_check(mm, (uintptr_t)binary, size, 0))
        return -E_INVAL;
    if (len > PROC_NAME_LEN) len = PROC_NAME_LEN;
    if (!copy_from_user(mm, new_name, name, len, 0)) return -E_INVAL;

    // Preserve the user-supplied image before unmapping its source pages.
    struct Page *buffer = NULL;
    size_t count = 0;
    if (mm != NULL) {
        count = (size + PGSIZE - 1) / PGSIZE;
        buffer = alloc_pages(count);
        if (buffer == NULL) return -E_NO_MEM;
        memcpy(page2kva(buffer), binary, size);
        binary = page2kva(buffer);
    }
    struct elfhdr elf;
    if (!read_elf_header(&elf, binary, size)) {
        if (buffer != NULL) free_pages(buffer, count);
        return -E_INVAL_ELF;
    }
    if (mm != NULL) {
        switch_pgdir(boot_pgdir_pa);
        current->pgdir = boot_pgdir_pa;
        current->mm = NULL;
        release_mm(mm);
    }
    int error = load_icode(binary, size);
    if (buffer != NULL) free_pages(buffer, count);
    if (error != 0) {
        if (mm != NULL) do_exit(error);
        return error;
    }
    set_proc_name(current, new_name);
    return 0;
}


//lab5 function4 2412396
int do_exit(int error_code)
{
    if (current == idleproc || current == initproc) panic("cannot exit idle or init");
    struct mm_struct *mm = current->mm;
    if (mm != NULL) {
        switch_pgdir(boot_pgdir_pa);
        current->pgdir = boot_pgdir_pa;
        current->mm = NULL;
        release_mm(mm);
    }
    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *parent = current->parent;
    current->state = PROC_ZOMBIE;
    current->exit_code = error_code;
    if (parent->wait_state == WT_CHILD) wakeup_proc(parent);
    while (current->cptr != NULL) {
        struct proc_struct *child = current->cptr;
        // The sibling chain is newest to oldest; detach its head.
        current->cptr = child->optr;
        if (current->cptr != NULL) current->cptr->yptr = NULL;
        child->parent = initproc;
        child->yptr = NULL;
        child->optr = initproc->cptr;
        if (child->optr != NULL) child->optr->yptr = child;
        initproc->cptr = child;
        if (child->state == PROC_ZOMBIE && initproc->wait_state == WT_CHILD)
            wakeup_proc(initproc);
    }
    schedule();
    local_intr_restore(intr_flag);
    panic("zombie was scheduled");
}

int do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

int do_wait(int pid, int *code_store)
{
    if (pid < 0) return -E_BAD_PROC;
    if (code_store != NULL &&
        !user_mem_check(current->mm, (uintptr_t)code_store, sizeof(*code_store), 1))
        return -E_INVAL;
    for (;;) {
        bool intr_flag;
        local_intr_save(intr_flag);
        struct proc_struct *zombie = NULL;
        bool found = 0;
        for (struct proc_struct *child = current->cptr; child != NULL; child = child->optr) {
            if (pid != 0 && child->pid != pid) continue;
            found = 1;
            if (child->state == PROC_ZOMBIE) { zombie = child; break; }
        }
        if (zombie != NULL) {
            if (code_store != NULL &&
                !copy_to_user(current->mm, code_store, &zombie->exit_code, sizeof(int))) {
                local_intr_restore(intr_flag);
                return -E_INVAL;
            }
            unhash_proc(zombie);
            remove_links(zombie);
            local_intr_restore(intr_flag);
            put_kstack(zombie);
            kfree(zombie);
            return 0;
        }
        if (!found) {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        schedule();
        local_intr_restore(intr_flag);
        if (current->flags & PF_EXITING) do_exit(-E_KILLED);
    }
}

int do_kill(int pid)
{
    if (pid <= 1) return -E_INVAL;
    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *proc = find_proc(pid);
    int error = -E_INVAL;
    if (proc != NULL && proc->state != PROC_ZOMBIE && !(proc->flags & PF_EXITING)) {
        proc->flags |= PF_EXITING;
        if (proc->wait_state & WT_INTERRUPTED) wakeup_proc(proc);
        error = 0;
    }
    local_intr_restore(intr_flag);
    return error;
}


#define __KERNEL_EXECVE(name, binary, size) ({           \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, binary, (size_t)(size));         \
})

#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})

#define __KERNEL_EXECVE2(x, xstart, xsize) ({   \
    extern unsigned char xstart[], xsize[];     \
    __KERNEL_EXECVE(#x, xstart, (size_t)xsize); \
})

#define KERNEL_EXECVE2(x, xstart, xsize) __KERNEL_EXECVE2(x, xstart, xsize)


//lab5 function2 2412396
static __attribute__((noinline)) int kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    // The initial frame is reserved at the kernel stack top by copy_thread.
    current->tf->status = read_csr(sstatus);
    int error = do_execve(name, strlen(name), binary, size);
    if (error == 0) forkrets(current->tf);
    local_intr_restore(intr_flag);
    return error;
}

static int user_main(void *arg)
{
#ifdef TEST
    int ret = KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    int ret = KERNEL_EXECVE(hello);
#endif
    panic("kernel exec failed: %e", ret);
}

static int init_main(void *arg)
{
    size_t available_pages = nr_free_pages() + kmalloc_arena_pages();
    size_t live_heap = kallocated();
    int pid = kernel_thread(user_main, NULL, 0);
    assert(pid > 0);
    while (do_wait(0, NULL) == 0) { }
    cprintf("all user-mode processes have quit.\n");
    assert(current == initproc && initproc->cptr == NULL && nr_process == 2);
    assert(list_next(&proc_list) == &initproc->list_link &&
           list_next(&initproc->list_link) == &proc_list);
    assert(nr_free_pages() + kmalloc_arena_pages() == available_pages);
    assert(kallocated() == live_heap);
    cprintf("init check memory pass.\n");
    panic("EOT: kernel seems ok.");
}

void proc_init(void)
{
    list_init(&proc_list);
    for (size_t i = 0; i < HASH_LIST_SIZE; ++i) list_init(&hash_list[i]);
    idleproc = alloc_proc();
    assert(idleproc != NULL);
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    set_proc_name(idleproc, "idle");
    ++nr_process;
    current = idleproc;
    int pid = kernel_thread(init_main, NULL, 0);
    assert(pid == 1);
    initproc = find_proc(pid);
    assert(initproc != NULL);
    set_proc_name(initproc, "init");
}

uintptr_t user_trap_stack_top(void)
{
    assert(current != NULL && current->kstack != 0);
    return current->kstack + KSTACKSIZE;
}
