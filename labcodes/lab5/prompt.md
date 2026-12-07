# Lab5 模块规格与提示词

依据本学期手册的四个功能模块整理规格和提示语。以 Lab4 已验证的物理内存、页表维护、Trap 返回和线程切换提示词为起点，根据 Lab5 新增的地址空间和特权级过渡调整约束。代码中的课程补全标记使用组长学号 2412396。[课程练习](http://oslab.mobisys.top/lab2026/_book/lab5/lab5_2_1_exercises.html)

## 功能模块一　用户态系统调用

**Prompt**　完成 `exception_handler` 中 U 态系统调用分派和 `syscall.c`。保留课程的 Trapframe 布局、已定义系统调用号、用户接口、校验脚本及测试程序。允许修复调用包装层中影响 ABI 的寄存器读写。

**Rely**　`trapentry.S`、`trap.h`、`riscv.h`、`unistd.h`、`proc.h` 及已有用户库。

**Guarantee**　交付 `syscall()`、用户包装层和 `SAVE_ALL → trap → __trapret` 串联的分派路径。

**Specification**　U 态 `ecall` 从保存的 a0 读取调用号、从 a1 至 a5 读取参数，将保存的 PC 前移 4 字节，返回值写入保存的 a0。未知调用号应返回错误。通过当前 VMA 和 PTE 检查用户指针。U 进程的未处理异常终止相应进程。使用原异常与用户调用用例，并在 GDB 比较陷入和返回时的 PC、栈、调用号和返回值。

## 功能模块二　创建并运行首个用户进程

**Prompt**　实现用户进程从 PCB 初始化和内核引导到 ELF 加载的一整条链。保留进程结构、现有链接器布局和已有用户程序。只扩展装载、引导、Trapframe 恢复和失败回收所需代码。

**Rely**　`proc.h`、`proc.c`、`elf.h`、`pmm.h`、`vmm.h`、`memlayout.h`、`trapentry.S`。

**Guarantee**　交付 `alloc_proc`、`kernel_thread`、`copy_thread`、`init_main`、`user_main`、`kernel_execve`、`load_icode`、`do_execve` 和 `do_wait`。

**Specification**　为 ELF 段建立按权限映射，逐页复制 `p_filesz` 有效载荷并清零其余部分，建立初始用户栈。先在内核缓冲区保存来自用户空间的 ELF，预检后撤销旧 mm，再装载新映像。检查发生在旧映像拆除前时允许返回错误，拆除后失败必须回收并让父进程取得错误码。预留内核栈顶的 Trapframe，成功后直接跳到公共返回路径。首条指令 PC 必须等于 ELF 入口，SP 必须等于 `USTACKTOP`，SPP 必须为 0。以 hello、testbss 和 exec 成功及失败测例验收。

## 功能模块三　复制用户进程

**Prompt**　实现 PCB、内核栈、内存视图和 Trapframe 的整体复制。默认逐页复制，可用编译开关启用 COW 扩展。沿用 Sv39 页表接口、页引用计数和进程链表约定，保留原分配器自检及评分断言。

**Rely**　`struct Page`、`struct proc_struct`、`mm_struct`、`vma_struct`、`get_pte`、`page_insert`、`wakeup_proc`。

**Guarantee**　交付 `do_fork`、`copy_mm`、`dup_mmap`、`copy_range` 及 COW 页保护和解析。

**Specification**　父收到正 PID，子收到 0，失败返回错误并回收已分配资源。私有拷贝保持各页权限及内容，未映射区跳过。COW 模式中先创建全部子端条目，成功后才撤销父端 W 位并刷新 TLB。默认只读页保留只读权限。共享写入分配私有页，独占时恢复原页写权限，处理完成后重试原指令。内核对用户缓冲区写入也必须检查 COW。对比父子写入结果，同时验证进程退出后资源恢复。

## 功能模块四　退出、让出和终止

**Prompt**　按课程现有状态、链表和进程控制接口完成等待、退出、孤儿收养和调度衔接。保留原课程测试的输出验收和结束协议。

**Rely**　`proc_struct` 的亲族指针、`WT_CHILD`、`schedule`、`wakeup_proc`、`copy_to_user` 和内核栈、地址空间释放接口。

**Guarantee**　交付 `do_wait`、`do_exit`、`do_yield`、`do_kill`、`init_main` 回收及内存计数检查。

**Specification**　PID 0 匹配任一直接子进程。目标未退出时使父睡眠，退出后唤醒。先校验并写出退出码，再从链表与哈希表摘除并回收。错误指针、重复 wait 和无目标子进程返回错误。孤儿由 init 回收。运行忙循环的子进程可被时钟抢占，kill 在安全返回点生效。用原 exit、spin、forktest 和补充测例验收。

## 实际迭代

1. 初稿走 S 态 `ebreak`，出现参数寄存器被调用覆盖。对照手册后，把任务改成预留 Trapframe 并进入公共返回路径。向 Codex 提供 `copy_thread`、`forkrets` 和 `RESTORE_ALL`，要求检查活跃 C 栈是否与栈顶帧重叠，再以 GDB 验证帧地址、`SPP` 和首个 U 态 PC。
2. 执行 `exec` 时，ELF 源字节可能仍在即将解除映射的旧页。要求 Codex 对照手册规定的顺序，检查源缓冲区寿命和失败返回路径。最终先复制 ELF 并预检，再释放旧 mm；分别测试无效头部和拆除旧地址空间后装载失败。
3. 首轮在 U 态断点尝试读 S 态 CSR，stub 返回 `E14`。向 Codex 提供报错、GDB 停点和课程 QEMU 版本，要求指明何时可读取 S 态 CSR、如何把用户和内核的符号一起加载，以及在宿主源码如何匹配同一次调用的 `ecall` 与 `sret`。最终先加载用户 ELF，进入 S 态后采集 CSR，在 S 态保存 PID，返回 U 态后用该值对照。
4. 原 `kallocated` 返回常数，SLOB 也会留存后备页。添加真实活动分配统计，对比 init 两端的活动堆字节和可回收页计数。
5. 复测从单项 QEMU 日志发现 `divzero` 偶尔启动上一个测例 `badsegment`。检查后发现切换 `TEST` 值依赖触碰源码时间戳。改为在切换时直接失效 `proc.o` 和它生成的两个镜像文件，保留原评分脚本与断言。
