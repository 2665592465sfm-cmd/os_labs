# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| 实验名称 | Lab5 用户进程 |
| 小组成员 | 2412396 申丰铭（组长）、2411688 马翔宇、2413992 任诗清 |

### 小组分工

| 成员 | 负责的练习或模块 | 报告分工 |
| --- | --- | --- |
| 2412396 申丰铭（组长） | 四个功能模块和 COW 扩展的规格、实现与验证，双 GDB 调试 | 整理实现过程、测试结果和调试记录 |
| 2411688 马翔宇 | COW 场景下内存资源泄漏专项验证；复现各类偶现测试故障，协助定位 Makefile 构建依赖、镜像缓存类问题 | 核对报告数据、格式与引用；补充个人实验记录与实验总结收获 |
| 2413992 任诗清 | 功能模块二至四的需求分析、AI 提示词设计、函数调用关系分析、关键边界条件梳理、环境复现与问题排查、测试方案设计 | 负责模块二至四的技术分析、提示词设计说明、个人实验记录及报告相关内容整理 |

## 一、实验目的

1. 理解用户程序从 U 态发起系统调用、进入内核并返回的过程。
2. 掌握首个用户进程的创建和 ELF 加载，理解 fork、exec、wait、exit 如何衔接。
3. 通过双 GDB 对照客体寄存器和宿主 QEMU 的指令翻译与执行，使用分模块规格、测例和调试结果验证 AI 辅助实现。

实验按 Lab5 实验手册开展。[实验内容](http://oslab.mobisys.top/lab2026/_book/lab5/lab5_2_1_exercises.html) · [报告要求](http://oslab.mobisys.top/lab2026/_book/lab5/lab5_5_lab_requirement.html)

## 二、实验环境

| 项目 | 本次环境 |
| --- | --- |
| 操作系统 | WSL2 / Ubuntu 22.04.5 LTS |
| 模拟器及固件 | QEMU 4.1.1 / OpenSBI 0.4 |
| 交叉编译器 | riscv64-unknown-elf GCC 10.2.0 |
| 调试器 | GDB 12.1，客体使用 RISC-V 调试，宿主使用带符号的 QEMU 4.1.1 |
| 构建目标 | RV64GC / LP64D |

[环境版本原始输出](report/evidence/environment.txt)

| 成员 | AI 编程工具 | 底层模型 |
| --- | --- | --- |
| 2412396 申丰铭 | Codex | GPT-6 |
| 2411688 马翔宇 | chatgpt | GPT-6 |
| 2413992 任诗清 | chatgpt | chatgpt |

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

本实验在内核线程和虚拟内存的基础上建立用户进程的执行环境。用户程序通过固定的系统调用 ABI 获得内核服务，内核通过页表权限、进程状态及 Trapframe 控制访问与返回。父进程等待并回收已退出的子进程，完成整个生命周期。

### 3.2 功能的逐步实现

1. 先完成系统调用分派，确定陷入原因、参数寄存器、返回值和返回地址。
2. 再从内核线程装载 ELF，准备首个用户进程的栈、页表及返回现场，建立可实际调用系统接口的用户程序。
3. 已能运行用户程序后，补全 fork 对 PCB、地址空间和 Trapframe 的复制，并核对父子进程各自的返回值。
4. 最后衔接退出、等待、主动让出 CPU 和终止进程，检查资源在进程生命周期末尾归还。

### 3.3 依赖适配

沿用物理页初始化、Best-Fit 分配器、Sv39 页表映射和内核线程切换。补充 `page_insert` 建立中间页表失败时的回滚，及 `exit_range` 释放空中间页表。页表页全部无有效项后才能归还，避免释放相邻 VMA 仍使用的表。内核堆记录活动分配大小及留在 SLOB 内的后备页。

按实验手册补全标记位置，保留原评分脚本、注入脚本、评分断言和用户测例。[源码核验](report/evidence/source-audit.json)

## 四、实验内容与实现

### 4.1 功能模块一　用户态系统调用

**负责人**　2412396 申丰铭

#### 模块功能描述

需要实现或修改的函数如下。

```c
void exception_handler(struct trapframe *tf);
void syscall(void);
static int sys_exit(uint64_t a[]);
static int sys_fork(uint64_t a[]);
static int sys_wait(uint64_t a[]);
static int sys_exec(uint64_t a[]);
static int sys_yield(uint64_t a[]);
static int sys_kill(uint64_t a[]);
static int sys_getpid(uint64_t a[]);
static int sys_putc(uint64_t a[]);
static int sys_pgdir(uint64_t a[]);
```

`exception_handler` 将 `CAUSE_USER_ECALL` 转给 `syscall`。用户包装层以 `a0` 传调用号、`a1…a5` 传参数。U 态 `ecall` 触发 `scause=8`，入口通过 `sscratch` 换到内核栈并保存 36 槽 Trapframe。`exception_handler` 将保存的 `epc` 加 4，`syscall` 将结果写入保存的 `a0`。未知调用号返回 `-E_INVAL`。各 `sys_*` 包装分别调用进程管理层或查询 PID、输出字符、查看有效页表映射。内核处理 `exec` 及 `waitpid` 中的用户指针时核对 VMA、实际 PTE 与权限。

#### 最终提示词

**Prompt**　完成 `exception_handler` 中 U 态系统调用分派和 `syscall.c`。保留课程的 Trapframe 布局、已定义系统调用号、用户接口、校验脚本及测试程序。允许修复调用包装层中影响 ABI 的寄存器读写。

**Rely**　`trapentry.S`、`trap.h`、`riscv.h`、`unistd.h`、`proc.h` 及已有用户库。

**Guarantee**　交付 `syscall()`、用户包装层和 `SAVE_ALL → trap → __trapret` 串联的分派路径。

**Specification**　U 态 `ecall` 从保存的 a0 读取调用号、从 a1 至 a5 读取参数，将保存的 PC 前移 4 字节，返回值写入保存的 a0。未知调用号应返回错误。通过当前 VMA 和 PTE 检查用户指针。U 进程的未处理异常终止相应进程。使用原异常与用户调用用例，并在 GDB 比较陷入和返回时的 PC、栈、调用号和返回值。

#### 实现迭代过程

首轮在 U 态断点尝试读 S 态 CSR，stub 返回 `E14`。向 Codex 提供报错、GDB 停点和课程 QEMU 版本，要求指明何时可读取 S 态 CSR、如何把用户和内核的符号一起加载，以及在宿主源码如何匹配同一次调用的 `ecall` 与 `sret`。最终先加载用户 ELF，进入 S 态后采集 CSR，在 S 态保存 PID，返回 U 态后用该值对照。

验收时，GDB 在 U 态调用前读到 `a0=18`，在用户返回地址读到 `a0=2`。原评分中的非法调用及其它用户异常用例通过。

### 4.2 功能模块二　创建并加载第一个用户进程

**负责人**　2412396 申丰铭

#### 模块功能描述

需要实现或修改的函数如下。

```c
void proc_init(void);
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static void copy_thread(struct proc_struct *proc, uintptr_t stack, struct trapframe *tf);
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
```

`proc_init` 建立 `idleproc` 和 `initproc`。后者创建运行 `user_main` 的内核线程，再经 `do_wait` 等待和回收用户进程。子线程首次被调度时，`switch_to → forkret → forkrets → __trapret` 使用预置的 Trapframe 进入 `kernel_thread_entry`，再执行 `user_main`。

`kernel_execve` 借用内核栈顶预留的 Trapframe。它在 S 态调用 `do_execve`，成功后主动通过 `forkrets` 将 SP 指向该帧并跳转 `__trapret`。`load_icode` 把 `epc` 设为 ELF 入口、`sp` 设为 `USTACKTOP`，设置 `SPP=0`、`SPIE=1`。返回代码把内核栈顶写入 `sscratch`，恢复 `sstatus`、`sepc` 和通用寄存器，最后用 `sret` 进入 U 态。双 GDB 实测首条用户指令地址为 `0x800020`。

用户态调用 `exec` 时，`do_execve` 先检查用户指针并复制出 ELF，预检文件头后切回内核根页表，解除对旧 `mm` 的引用。之后 `load_icode` 检查段范围、文件与内存长度以及可执行入口，按 `PT_LOAD` 建立 VMA 和用户页，逐页清零再拷贝文件段中的数据。BSS 保持为零，用户栈初始映射顶部四页。新页表就绪后切换 `satp` 并刷新 TLB。预检失败返回原调用点，旧映像拆除后若装载失败则回收新建资源，以错误码结束当前进程。[课程首个用户进程章节](http://oslab.mobisys.top/lab2026/_book/lab5/lab5_3_4_first_user.html)

##### 用户程序何时进入内存

构建时，`user/hello.c` 被链接为 `obj/__user_hello.out`，ELF 文件经二进制目标转换后作为字节嵌入内核，链接器导出其起点和长度。QEMU 在启动时把 `bin/ucore.img` 装到物理地址 `0x80200000`，该用户 ELF 的原始字节已随镜像进入内存。内核调度到 `user_main` 后，才依据 ELF 把各段映射到进程的用户虚拟地址，建立栈和执行现场。常用操作系统的 `exec` 通常从文件系统取得 ELF，可通过文件映射和缺页按需填充。Lab5 用内嵌二进制是为了在文件系统尚未接入时独立验证进程装载、隔离和系统调用。[课程进程创建章节](http://oslab.mobisys.top/lab2026/_book/lab5/lab5_3_2_create_user_process.html)

#### 最终提示词

**Prompt**　实现用户进程从 PCB 初始化和内核引导到 ELF 加载的一整条链。保留进程结构、现有链接器布局和已有用户程序。只扩展装载、引导、Trapframe 恢复和失败回收所需代码。

**Rely**　`proc.h`、`proc.c`、`elf.h`、`pmm.h`、`vmm.h`、`memlayout.h`、`trapentry.S`。

**Guarantee**　交付 `alloc_proc`、`kernel_thread`、`copy_thread`、`init_main`、`user_main`、`kernel_execve`、`load_icode`、`do_execve` 和 `do_wait`。

**Specification**　为 ELF 段建立按权限映射，逐页复制 `p_filesz` 有效载荷并清零其余部分，建立初始用户栈。先在内核缓冲区保存来自用户空间的 ELF，预检后撤销旧 mm，再装载新映像。检查发生在旧映像拆除前时允许返回错误，拆除后失败必须回收并让父进程取得错误码。预留内核栈顶的 Trapframe，成功后直接跳到公共返回路径。首条指令 PC 必须等于 ELF 入口，SP 必须等于 `USTACKTOP`，SPP 必须为 0。以 hello、testbss 和 exec 成功及失败测例验收。

#### 实现迭代过程

初稿走 S 态 `ebreak`，出现参数寄存器被调用覆盖。对照手册后，把任务改成预留 Trapframe 并进入公共返回路径。向 Codex 提供 `copy_thread`、`forkrets` 和 `RESTORE_ALL`，要求检查活跃 C 栈是否与栈顶帧重叠，再以 GDB 验证帧地址、`SPP` 和首个 U 态 PC。

执行 `exec` 时，ELF 源字节可能仍在即将解除映射的旧页。要求 Codex 对照手册规定的顺序，检查源缓冲区寿命和失败返回路径。最终先复制 ELF 并预检，再释放旧 mm；分别测试无效头部和拆除旧地址空间后装载失败。

### 4.3 功能模块三　复制用户进程

**负责人**　2413992 任诗清

#### 模块功能描述

需要实现或修改的函数如下。

```c
int do_fork(uint32_t flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
```

默认路径中，`do_fork` 依次分配 PCB、内核栈、地址空间并准备子进程 Trapframe。普通 `fork` 调用 `dup_mmap` 复制 VMA，再由 `copy_range` 遍历有效叶项，分配新物理页、复制 4 KiB 并安装同权限映射。父进程从系统调用收到子 PID，子进程 Trapframe 中 `a0=0`。缺页表的区间按页表覆盖范围跳过。失败时从未发布子进程，回收已获得的资源。`CLONE_VM` 共享同一 `mm` 并增加其引用计数。

#### 最终提示词

**Prompt**　实现 PCB、内核栈、内存视图和 Trapframe 的整体复制。默认逐页复制，可用编译开关启用 COW 扩展。沿用 Sv39 页表接口、页引用计数和进程链表约定，保留原分配器自检及评分断言。

**Rely**　`struct Page`、`struct proc_struct`、`mm_struct`、`vma_struct`、`get_pte`、`page_insert`、`wakeup_proc`。

**Guarantee**　交付 `do_fork`、`copy_mm`、`dup_mmap`、`copy_range` 及 COW 页保护和解析。

**Specification**　父收到正 PID，子收到 0，失败返回错误并回收已分配资源。私有拷贝保持各页权限及内容，未映射区跳过。COW 模式中先创建全部子端条目，成功后才撤销父端 W 位并刷新 TLB。默认只读页保留只读权限。共享写入分配私有页，独占时恢复原页写权限，处理完成后重试原指令。内核对用户缓冲区写入也必须检查 COW。对比父子写入结果，同时验证进程退出后资源恢复。

#### 实现迭代过程

将规格补充到页表分配失败的路径。私有复制失败时回收已分配的页、表页和内核栈，尚未就绪的子进程不得登记。扩展路径先准备全部子页表，成功后才撤销父端写权限。用父子数据隔离及 COW 构建中的只读页测试核对。

### 4.4 功能模块四　其余系统调用和进程生命周期

**负责人**　2412396 申丰铭

#### 模块功能描述

需要实现或修改的函数如下。

```c
int do_exit(int error_code);
int do_yield(void);
int do_wait(int pid, int *code_store);
int do_kill(int pid);
```

`do_exit`、`do_yield`、`do_kill` 分别负责退出、主动让出 CPU 和标记待退出。S 态时钟中断标记重调度，允许父进程从忙循环的子进程取回执行机会。用户地址空间可在退出时先释放，PCB 与内核栈等到 `do_wait` 回收，避免释放正在运行的内核栈。

| 操作 | 对状态与资源的影响 |
| --- | --- |
| `fork` | 建立 `PROC_UNINIT` 子 PCB，全部初始化后用 `wakeup_proc` 设为 `PROC_RUNNABLE`。父进程继续执行。 |
| `exec` | 同一 PID 更换用户映像与返回现场。预检失败返回原调用点，旧映像拆除后装载失败则退出。 |
| `wait` | 有活孩子且尚无可回收者时，父进程以 `WT_CHILD` 进入 `PROC_SLEEPING`。可回收时读退出码，再删除 PCB、PID 哈希项及内核栈。 |
| `exit` | 切回内核根页表，释放地址空间，记录退出码并转为 `PROC_ZOMBIE`，唤醒等待父进程。孤儿交给 `initproc`。 |
| `kill` | 标记 `PF_EXITING`，唤醒可中断的等待者，在返回用户态或离开等待路径时退出。 |

```text
PROC_UNINIT --fork 初始化完成--> PROC_RUNNABLE
PROC_RUNNABLE --schedule 选中--> 正在运行（state 仍为 PROC_RUNNABLE）
正在运行 --yield 或时钟调度--> PROC_RUNNABLE
正在运行 --wait 且目标子进程未退出--> PROC_SLEEPING
PROC_SLEEPING --子退出或可中断唤醒--> PROC_RUNNABLE
正在运行 --exit / 未处理用户异常 / kill 生效--> PROC_ZOMBIE
PROC_ZOMBIE --父进程或 initproc wait--> PCB 与内核栈释放
```

#### 最终提示词

**Prompt**　按课程现有状态、链表和进程控制接口完成等待、退出、孤儿收养和调度衔接。保留原课程测试的输出验收和结束协议。

**Rely**　`proc_struct` 的亲族指针、`WT_CHILD`、`schedule`、`wakeup_proc`、`copy_to_user` 和内核栈、地址空间释放接口。

**Guarantee**　交付 `do_wait`、`do_exit`、`do_yield`、`do_kill`、`init_main` 回收及内存计数检查。

**Specification**　PID 0 匹配任一直接子进程。目标未退出时使父睡眠，退出后唤醒。先校验并写出退出码，再从链表与哈希表摘除并回收。错误指针、重复 wait 和无目标子进程返回错误。孤儿由 init 回收。运行忙循环的子进程可被时钟抢占，kill 在安全返回点生效。用原 exit、spin、forktest 和补充测例验收。

#### 实现迭代过程

原 `kallocated` 返回常数，SLOB 也会留存后备页。添加真实活动分配统计，对比 init 两端的活动堆字节和可回收页计数。

补充两类等待边界。坏指针返回错误后子进程仍可被合法调用回收，重复等待返回错误。用 `spin` 检查时钟抢占与 `kill`，并用孤儿用例检查接管。

### 4.5 Challenge　写时复制

**负责人**　2412396 申丰铭

扩展构建 `LAB5_COW=1` 为父子保留独立页表，子 PTE 先映射原始物理页并增加引用。全部映射完成后才将父端可写项改为只读加软件位 `PTE_COW`，并刷新 TLB。原本只读的页直接共享且保持只读；已带 COW 的页再次 fork 时保留标记。父子之间到此只共享页内容，任一方修改自己的映射都不会改变对方的 PTE。

| 事件 | 页表变化 | 物理页变化 |
| --- | --- | --- |
| fork 成功 | 可写叶项变为 `W=0,COW=1` | 父子引用同一页 |
| 写入共享 COW 页且引用大于一 | 当前进程映射新页，恢复 W 并清除 COW | 拷贝一页，旧页引用减一 |
| 写入仅剩一个引用的 COW 页 | 原页恢复 W 并清除 COW | 原页保留 |
| 写入原本只读的非 COW 页 | 按非法访问处理 | 页的写权限保持原样 |
| 退出或 exec | 清除旧地址空间对应映射 | 叶页引用归零后释放 |

用户存储发生页异常时，成功拆分后保留 `sepc`，由 CPU 重试原始指令。内核 `copy_to_user` 先完成全部目标页的写权限检查，并主动处理 COW 页，再写入数据，例如 `waitpid` 回填退出码。资源不足时不授予共享页写权限。实现基于本实验的单核调度与地址空间锁。

课程提到的 Dirty COW 体现了检查可写资格与实际写入对象之间的时序问题。这里的核心不变量是原始只读页始终没有 COW 写资格，允许写入的 VMA 经权限检查和拆分后，才可修改目标页。扩展测例在 fork 后让子进程尝试写入原始只读页，预期子进程退出且父进程仍读到原值；同时检查 `waitpid` 的内核写回路径。

#### COW 实测结果

`make LAB5_COW=1 grade` 通过全部 13 项，得分 **130/130**。补充用例验证父子写入隔离、原始只读页保护、`waitpid` 写回和退出后的内存回收。[COW 评分](report/evidence/grade-cow.txt) · [边界测例日志](report/evidence/edges-cow.txt)

在 QEMU 4.1.1 中运行 `lab5_edges`，用客体 GDB 读取父子进程虚拟地址 `0x802000` 对应的叶 PTE。子进程首次写入触发存储页异常（`scause=15`），在 `cow_resolve_page` 执行前后记录同一虚拟页的映射。

| 观测点 | 父进程 PID 2 | 子进程 PID 3 | 物理页引用计数 |
| --- | --- | --- | --- |
| 处理写异常前 | `PA=0x804d2000`，`W=0, COW=1` | `PA=0x804d2000`，`W=0, COW=1` | 共享页为 2 |
| 处理写异常后 | `PA=0x804d2000`，`W=0, COW=1` | `PA=0x804e1000`，`W=1, COW=0` | 原页、新页各为 1 |

两次观测的 `sepc` 都是 `0x80066e`。恢复用户态后会从触发异常的存储指令重试。父进程保留原映射，子进程只在实际写入时得到私有页。[页表实测记录](report/evidence/cow-pte-trace.txt)

## 五、测试与验证

### 5.1 实验方法

先在 QEMU 运行默认 `hello`，确认 ELF 加载、用户态执行及进程回收。再用原评分脚本分别验证逐页复制和 COW 构建，用补充用例核对边界。最后在同一次 `getpid` 调用中对照宿主与客体 GDB。

复测从单项 QEMU 日志发现 `divzero` 偶尔启动上一个测例 `badsegment`。检查后发现切换 `TEST` 值依赖触碰源码时间戳。改为在切换时直接失效 `proc.o` 和它生成的两个镜像文件，保留原评分脚本与断言。

### 5.2 测例与边界

| 方法 | 覆盖范围 | 运行记录 |
| --- | --- | --- |
| `make grade` 与 `make LAB5_COW=1 grade` | 非法访问及异常、hello、BSS、页表调用、yield、坏参数、退出、时钟抢占、并发 fork。两种构建均通过 13 项，130/130。 | [逐页复制评分](report/evidence/grade.txt) · [写时复制评分](report/evidence/grade-cow.txt) |
| 宿主与客体 GDB 跟踪 `getpid` | 用户符号、首次用户指令、`ecall` 和 `sret` 的 TCG 翻译与运行、`sepc + 4` 和 PID 返回值 | [双 GDB 原始输出](report/evidence/ecall-dual.txt) |
| 自建用例，逐页复制 | fork 数据隔离、坏指针和重复 wait、exec 成功及两类失败、孤儿接管 | [逐页复制用例](report/evidence/edges-eager.txt) |
| 同一自建用例，COW | 父子写入隔离、原始只读页权限、`waitpid` 内核写回、退出回收 | [写时复制用例](report/evidence/edges-cow.txt) |
| 客体 GDB 实测 COW 叶 PTE | 首次写入前共享，缺页处理后子进程映射新页，父端保留原映射 | [页表实测记录](report/evidence/cow-pte-trace.txt) |

`initproc` 回收后检查进程数、进程链表、物理页与 SLOB 后备页合计、堆对象活动字节。最后的 `EOT: kernel seems ok.` 是框架使用的结束信号。[调试与复现](report/debug-plan.md)

### 5.3 分支任务　双 GDB 调试系统调用和返回

客体 GDB 先加载 `obj/__user_hello.out` 的符号，用 `sys_getpid` 的反汇编在 U 态 `ecall` 前停住，再观测 `__alltraps`、内核 `syscall`、`__trap_sret` 和返回后的首条用户指令。宿主 GDB 在同次运行捕捉 QEMU 的 `trans_ecall`、`trans_sret`、`riscv_cpu_do_interrupt` 和 `helper_sret`。宿主实测 U 态调用在 `0x800096` 发生，异常号 8 委托到 S 态，`helper_sret` 根据 `SPP=0` 恢复 U 态，客体最后在 `0x80009a` 取到 PID 2。

TCG 在翻译块的生成阶段把客体指令变成中间操作。QEMU 4.1.1 的 `trans_ecall` 生成异常 helper 调用，实际异常由 `riscv_cpu_do_interrupt` 根据 `medeleg` 选择 S 态入口。`trans_sret` 生成 `helper_sret` 调用，helper 按 `SPP` 和 `SPIE` 恢复特权级与中断状态，将 `sepc` 返回给生成代码以写入客体 PC。两种指令都结束当前翻译块。内核线程在启动阶段已执行相同地址的 `sret`，所以日志中的 SRET 翻译记录早于 `getpid`。本次调用对应的 SRET 执行记录由 `sepc=0x80009a` 和 `a0=2` 匹配。Lab2 的地址翻译实验同样经过 TCG，观察点落在访存的软 MMU 快路径及 TLB 未命中的页表遍历。

首次把断点打在用户库源码时需要先加载用户 ELF 符号，内核符号表只能解析内核一侧。此前在 U 态读 S 态 CSR 得到 `E14`，改在进入 S 态的第一条指令处取值。原始跟踪记录用执行前后的硬件断点锁定同一轮调用。手动复现时，在两条指令前先设置目标停点，再执行 `si`，以便在跨特权级后观察预期位置。[课程双 GDB 分支任务](http://oslab.mobisys.top/lab2026/_book/lab5/lab5_4_gdb_ecall.html) · [双 GDB 原始记录](report/evidence/ecall-dual.txt)

#### 双终端手动复现

终端 A 用 GDB 调试带符号的 QEMU，终端 B 用 `gdb-multiarch` 调试客体 uCore。启动命令、断点条件、两端切换时机及预期输出见 [逐条操作命令](report/debug-plan.md#手动双-gdb)。

| 顺序 | 手动操作 | 当场核对 |
| --- | --- | --- |
| 1 | A 设 `riscv_cpu_do_interrupt` 条件断点，以 `-S` 启动的 QEMU 等待客体连接 | 条件锁定 U 态 `getpid`（异常号 8、`a0=18`） |
| 2 | B 加载用户 ELF，停在 `sys_getpid` 的 `ecall`，设置 `__alltraps` 停点后 `si` | `ecall` 在 `0x800096`，A 命中异常处理断点 |
| 3 | A 在异常处理函数中 `finish`，设置本次调用的 `helper_sret` 断点后继续 | `priv` 从 0 变为 1，`scause=8`，B 停在 `__alltraps` |
| 4 | B 继续到 `__trap_sret`，设置返回地址停点后 `si` | `sepc=0x80009a`、`a0=2`，A 命中 `helper_sret` |
| 5 | A 执行 `finish` 后继续，B 确认返回位置和结果 | A 的 `priv` 从 1 变为 0，B 的 `pc=0x80009a`、`a0=2` |

### 5.4 运行记录与终端截图

**图 1　编译并生成内核镜像**

![编译终端输出，末尾生成 bin/ucore.img](report/images/build-terminal.png)

**图 2　QEMU 启动并运行 hello**

![QEMU 终端输出，显示 hello pass 和内存自检通过](report/images/qemu-terminal.png)

**图 3　默认构建评分 130/130**

![make grade 输出尾部，显示总分 130/130](report/images/grade-terminal.png)

**图 4　客体 GDB 观察 `getpid` 的陷入与返回**

![客体 GDB 终端截图，显示 ecall、内核分派及用户态返回值](report/images/guest-gdb-terminal.png)

图 4 为在 WSL 终端复跑同一双 GDB 脚本时截取的关键输出。[完整复跑记录](report/evidence/guest-gdb-rerun.txt)

**图 5　宿主 GDB 观察 QEMU 的特权级切换**

![宿主 GDB 终端截图，显示 U 态陷入 S 态及 sret 回到 U 态](report/images/host-gdb-terminal.png)

完整输出见 [编译日志](report/evidence/build.txt)、[QEMU 运行日志](report/evidence/default-run.txt)、[评分记录](report/evidence/grade.txt)和 [双 GDB 记录](report/evidence/ecall-dual.txt)。

### 5.5 复现命令

在仓库的 `labcodes/lab5` 目录中运行。默认 `hello` 运行结束后执行评分，再构建一次默认镜像供手动调试。

```bash
source ~/os-course/env.sh
make clean && make qemu
make grade
make -j4
```

随后按 [手动双 GDB 步骤](report/debug-plan.md#手动双-gdb) 调试。退出两个 GDB 后，可单独运行以下回归命令。

```bash
bash tools/verify_ecall.sh host
bash tools/verify_lab5.sh eager
bash tools/verify_lab5.sh cow
make LAB5_COW=1 grade
```

## 六、实验总结与收获

### 对操作系统的理解

| OS 原理 | Lab5 中对应的实现 | 联系与差异 |
| --- | --- | --- |
| 系统调用与受控特权切换 | `ecall` 陷入，`syscall` 分派，`sret` 返回。 | 硬件处理特权级和 PC，软件保存通用寄存器并核对调用号和用户指针。 |
| 进程上下文与调度 | `switch_to` 切换 PCB 中的 `context`，异常返回恢复 Trapframe。 | 两者都能恢复执行。前者用于跨进程切换内核现场，后者用于恢复被陷入打断的现场或启动用户进程。 |
| 虚拟内存与地址空间隔离 | `mm_struct` 管理地址空间，VMA 描述区间，Sv39 页表决定映射及页权限。 | VMA 表达操作系统允许的访问，CPU 依据 PTE 执行逐页权限检查。 |
| 进程生命周期 | `exit` 释放用户地址空间，`wait` 读取退出码并回收 PCB 和内核栈。 | 保留僵尸态使父进程可以在子进程退出之后读取退出状态。 |
| 写时复制 | COW 模式先共享物理页，写入时根据页引用计数拆分页或恢复独占页权限。 | 普通构建在 fork 时复制，COW 构建把复制推迟到共享页首次写入。 |

### 本实验未覆盖的 OS 原理

- **文件系统与按需分页**。从文件系统读取可执行文件，并在缺页时按需装入。
- **多核地址空间同步**。修改共享页表后，让其他处理器上的旧 TLB 项失效。
- **分时调度策略**。依据优先级、公平性与时间片分配 CPU。

### AI 协作开发的经验

将提示词按 Prompt、Rely、Guarantee、Specification 写清修改边界、依赖、接口和分支行为，可以直接把规格转成测试。定位首次用户态切换时，用栈帧地址、`SPP` 和入口 PC 检查控制流。核对评分波动时，逐项 QEMU 日志能确认实际启动了哪个 ELF。碰到 GDB 读寄存器失败时，应先确认当前特权级和符号来源，再选择取值和断点的位置。[提示词和迭代记录](prompt.md)

### 马翔宇实验总结与收获

Lab5实验目标是搭建完整用户进程运行环境，实现系统调用、进程创建、ELF加载、fork/exec/wait/exit生命周期管理以及COW写时复制优化。本实验不仅是内核C代码编写，同时涉及构建系统、QEMU模拟器行为、GDB双端调试、自动化测试、日志证据采集等工程环节。前面实验完成内核线程、物理内存、Sv39虚拟内存，Lab5在此基础上增加用户态隔离，实现U‑S特权切换，管理多用户进程完整生命周期。

实验整体工作流：环境搭建 → 内核编码实现 → 编写测试用例 → QEMU运行验证 → GDB调试定位问题 → 自动化评分脚本校验 → 收集日志截图证据。我主要聚焦测试、构建环境、自动化验证这条链路。

### 任诗清实验总结与收获

通过本次 Lab5 用户进程实验，我对操作系统中进程管理、系统调用和虚拟内存管理之间的关系有了更加系统的认识。

在实验开始之前，我对进程创建、fork、exec、wait 和 exit 的理解更多停留在操作系统原理层面。本次实验让我进一步认识到，这些功能并不是相互独立的操作，而是需要通过 PCB、Trapframe、内核栈、页表、物理页面和进程状态等多个数据结构共同完成。

在参与实验的过程中，我重点围绕功能模块二至四进行了需求分析、函数调用关系梳理、Spec 和 Prompt 设计，并对 ELF 加载、进程复制、资源回收和异常处理中的关键问题进行了分析。特别是在 AI 辅助开发过程中，我认识到，提示词的质量直接影响生成代码的正确性。对于操作系统这种底层软件，仅仅描述功能目标是不够的，还必须明确已有接口、寄存器约定、资源管理规则、异常处理方式和验收条件。

此外，本次实验也让我更加重视测试和调试。程序能够编译通过并不代表实现正确，只有结合 QEMU 运行结果、GDB 寄存器状态和边界测试，才能判断功能是否真正实现。通过对普通 fork 和 COW 两种实现方式的分析，我也进一步理解了操作系统在功能正确性和运行效率之间进行权衡的设计思想。

总的来说，本次实验不仅帮助我理解了用户进程的完整生命周期，也让我掌握了将操作系统理论知识转化为具体代码实现和可验证测试的基本方法。
