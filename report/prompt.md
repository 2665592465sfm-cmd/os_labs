# Lab4 模块提示词

编写日期：2026-11-10。先按模块约定实现，再用实际测试反馈迭代；这些是本次交付 AI 的规格。

## P0 继承依赖与框架兼容

```text
[PROMPT]
把本组 Lab2/3 已验证的页初始化、Best-Fit 和 Trap 实现适配到教师 Lab4 的 lab2/lab3 标记。负责人 2412396。保留 Lab4 新增的 kmalloc、VMM、forkrets、进程结构、同步包装和教师测试。仅补全标记区域；明确记录编译所必需的最小框架修复。
[RELY]
仅使用 Lab4 的 pmm.c/default_pmm.c/default_pmm.h/memlayout.h、trap.c/trapentry.S 及本组 Lab3 的对应实现。Lab4 的 Page 多了 pra_page_link/pra_vaddr，不能沿用 Lab3 的 sizeof(Page)。原 default_pmm.c 引用了未提供的 best_fit_pmm.h，但 pmm.c/default_pmm.h 要求 default_pmm_manager。
[GUARANTEE]
page_init；现有 default_pmm_manager 接口下的 Best-Fit；RESTORE_ALL 和 __alltraps 的 C 调用桥接；interrupt_handler/exception_handler。保持 SAVE_ALL、forkrets、trapframe、结构体、原自检、评分及注入程序不变。Makefile 仅明确 RV64GC/LP64D 目标。
[SPECIFICATION]
从实际 DTB 和 end 计算描述符及可分配区，检查溢出/容量，按 Lab4 新 Page 布局初始化全部字段。Best-Fit 按地址维护空闲块，选择最小足够块并相邻合并；原 basic_check/best_fit_check 原文保留。
把缺失头引用改为实际 default_pmm.h，管理器符号保持 default_pmm_manager，不伪造另一套测试。Trap 恢复与 36 槽布局一致，sp 最后恢复；保留新增 forkrets。按 16/32 位编码更新断点/非法指令 EPC；其他异常诊断。不要修改原 do_exit：教师在 Lab4 用 process exit!! panic 作为尚未实现退出的终点，不能声称该终点是正常关机。
验收：原文件区域审计、默认编译、全部教师检查。
```

## P1 虚拟内存映射维护模块

```text
[PROMPT]
在 kern/mm/pmm.c 的 LAB4 function1 标记实现完整映射维护模块；署名 2412396。仅在该区域添加实现和必要内部辅助函数，保留 get_pte、tlb_invalidate、pte_create、Page 定义和全部原断言。
[RELY]
get_pte(pgdir,la,create)、get_page、pte_create、pte2page/pde2page、page_ref_inc/dec、free_page、PTE_V、PTE_R/W/U、PDX1、PGSIZE、E_NO_MEM。get_pte 最多创建两级表，其中第二次分配失败可能留下新建的第一级表；映射区域须为框架支持的普通页表路径，不能把已有大页叶项当下级表。
[GUARANTEE]
int page_insert(pde_t *, struct Page *, uintptr_t, uint32_t)；void page_remove(pde_t *, uintptr_t)。可添加 page_remove_pte 内部函数。签名不变。
[SPECIFICATION]
目标 la 可以带页内偏移，按 get_pte 所定位的页维护映射，不能拒绝教师 0x100 测例。成功设置目标 PPN 和请求权限及 V 位。
空地址插入让目标页 ref 增 1；同页同地址重插只更新权限，ref 和空闲页数不变；其他页替换时旧页 ref 减 1，仅 ref 到 0 才释放，新页 ref 增 1。一个物理页映射多地址时 ref 计数与实际映射数一致。
删除已有映射清零 PTE、减引用，必要时释放目标数据页，并失效对应 TLB；删除无映射地址安静返回，不创建表页，不回收仍作为页表的中间页。
表页分配失败返回 -E_NO_MEM，目标页 ref 和已有映射不变；若本次 get_pte 新建根下表页后失败，撤销本次新建父项并回收该表页，不能触及先前存在的表。页表更新后执行已有失效接口，不自行改动框架权限规则。
验收：原 check_pgdir/check_boot_pgdir 与教师 PMM；同页重插、别名、替换、幂等删除、两级分配故障及真实访存换页后的新数据。
```

## P2 内核线程创建及初始化模块

```text
[PROMPT]
在 kern/process/proc.c 的 LAB4 function2 区域完成可独立验证的线程创建模块；署名 2412396。不要改既有 get_pid/find_proc、setup_kstack/put_kstack、forkret、init_main、do_exit 或头文件。失败返回真实错误，发布顺序保持一致。
[RELY]
proc.h/context/trapframe、kmalloc/kfree、setup_kstack/put_kstack、bootstack、boot_pgdir_pa、get_pid/hash_proc、proc_list/hash_list/nr_process、wakeup_proc、forkret/forkrets、kernel_thread_entry、read_csr(sstatus)、SPP/SPIE/SIE、CLONE_VM、MAX_PROCESS、错误码及本地中断保护。
[GUARANTEE]
alloc_proc、proc_init、kernel_thread、do_fork、copy_thread、copy_mm；保持现有公开签名，可自行增加私有辅助函数。
[SPECIFICATION]
alloc_proc 成功得到零初始化的 PCB，state=PROC_UNINIT、pid=-1、pgdir=boot_pgdir_pa，mm/parent/tf/context/runs/flags/name 等安全；链表节点初始化。失败返回 NULL。
idleproc 复用 bootstack 和当前执行流，pid=0、PROC_RUNNABLE、need_resched=true、current=idleproc；初始化全局链表及 PID 哈希，nr_process 计入 idle。idle 不作为普通待选节点加入 proc_list，调度器以它为回退。通过 kernel_thread 创建 initproc，核对首个 PID=1，设置 init 名称。
kernel_thread 构造临时 trapframe，把 fn/arg 放入 kernel_thread_entry 所消费的 s0/s1，epc=kernel_thread_entry，SPP/SPIE=1、SIE=0，保留本 ABI 所需 gp/tp，然后调用 do_fork。
copy_thread 在新内核栈顶部放独立 frame，复制模板、子 a0=0、sp=指定 stack 或内核栈顶；context.ra=forkret、context.sp=该 frame，保持 16 字节对齐。
本实验仅内核线程，copy_mm 保持 mm=NULL，不编造用户地址空间复制。
do_fork 在进程数达上限时返回 -E_NO_FREE_PROC；PCB/栈/地址空间阶段失败逐层回收已获得资源，失败节点不能登记，nr_process 不增加。完成现场后，在中断保护下分配唯一 PID、挂哈希和进程链表、计数并唤醒，返回 PID；parent=current。
验收：原 Process Create；完整字段/链表、父子返回值、栈独立与对齐、PCB/栈失败和进程数上限故障注入。
```

## P3 协作调度与寄存器切换模块

```text
[PROMPT]
在 proc.c、sched.c、switch.S 各自 LAB4 function3 标记完成调度与切换；署名 2412396。保留现有 wakeup_proc、context 布局、所有框架函数。不得使用 Sv32 遗留 lsatp，也不能添加评分专用分支。
[RELY]
proc_struct、context 的 ra/sp/s0..s11 共 14 项，current/idleproc/proc_list、need_resched/runs/state、list_next/le2proc、PROC_RUNNABLE、local_intr_save/restore、write_csr、SATP_MODE_SV39、RISCV_PGSHIFT、flush_tlb 及 kernel_thread 首次现场。
[GUARANTEE]
cpu_idle(void)；schedule(void)；proc_run(struct proc_struct *)；switch_to(struct context *from, struct context *to)。汇编调用遵守 RISC-V ABI。
[SPECIFICATION]
cpu_idle 持续检查 current->need_resched，需要时调用 schedule。schedule 在中断保护下清除原 need_resched，从当前普通节点之后开始循环扫描；current 为 idle 时从头扫描，跳过链表头和不可运行节点，至多一圈；无 runnable 节点时选 idle，更新选中者 runs；选中当前实体时不做实际切换。
proc_run 对不同目标保存中断状态，更新 current，用目标 pgdir 的物理页号和 Sv39 MODE 构造完整 64 位 satp，刷新 TLB，再 switch_to。旧执行流恢复时才完成对应 local_intr_restore，不能在现场不一致期间提前开中断。
switch_to 仅按结构偏移保存/恢复 ra、sp、s0..s11，不负责调度决策；不能把 Trap frame 的 36 槽恢复逻辑照搬过来。新线程由 ra=forkret 接到 forkrets -> __trapret -> sret -> kernel_thread_entry -> fn(arg)。
不宣称实现抢占时间片、用户进程、退出回收或 SMP 同步。验收：教师两个工作线程交替；无可运行线程回退、跳过睡眠/僵尸、当前线程自选、开关中断状态；多轮切换 s0..s11 与独立栈哨兵；真实 GDB 观察首次切换和 satp。
```

## P4 测试、边界与 GDB 证据模块

```text
[PROMPT]
新增独立工具验证本次 Lab4，不修改教师 tools/grade.sh、inject.py、test_lab4.c/.h、原 basic_check/best_fit_check/check_pgdir/check_boot_pgdir。先读取评分脚本，实际总分是 30 分，不能改写成 100 分。保留真实失败和修复记录，所有 PASS 对应断言。
[RELY]
最终源码、原教师测试、P0/P1/P2/P3 行为规格、QEMU 4.1.1、交叉 GDB/nm/objdump。补充测试仅注入隔离构建树；故障场景可在 GDB 中调用/替换函数指针，禁止污染正式测试路径。
[GUARANTEE]
默认构建/启动记录；原 make grade；独立测例与失败分支验证；可复用 GDB 命令/脚本和完整原记录；测试方案、需求到证据映射与报告。
[SPECIFICATION]
分别验证同页重插、别页替换、一个物理页多个映射、无映射反复删除、两级表内存不足、映射权限变化、真实读写后旧 TLB 不继续命中。
验证空白 PCB、独立栈/首个 context、进程上限与资源不足回滚；验证可运行节点轮转、不可运行节点跳过、idle 回退、重复切换的被调用者保存寄存器和栈数据。
真实 GDB 跟踪 proc_init -> cpu_idle/schedule -> proc_run -> switch_to -> forkret -> forkrets -> __trapret/sret -> kernel_thread_entry -> init_main，核对 current/PID、frame/context 指针、satp MODE=8/PPN、sp 和 s0/s1 参数。提供交互调试的断点与观察目标。
默认 init_main 返回后教师 do_exit 主动 panic 是实验边界，明确区分它与断言失败；不要为了干净输出擅自实现退出/关机或改原测试。
只有实际运行过的覆盖写通过，未执行项标待验证；报告不编造组员分工、模型或 bug。
```


## P4 的实际迭代：明确多架构 GDB 的目标架构

```text
[PROMPT]
首轮原 make grade 为 0/30，原始诊断显示 GDB 没加载 ELF 时拒绝目标描述并报 Truncated register 37。修复调试启动配置，不改变评分脚本、测试、评分总分或内核行为。
[RELY]
原 grade.sh 在连接前未加载 ELF 或设置架构；当前 riscv64-unknown-elf-gdb 是 multiarch GDB 12.1。Makefile 已有 GDB 工具入口。
[GUARANTEE]
增加最小启动器，完整透传原参数，在原批处理前先设置 riscv:rv64；仅将 Makefile 的 GDB 指向该启动器。
[SPECIFICATION]
原断点和 continue 命令不改；记录首轮错误、显式架构对比与重跑结果。不得把未运行或失败的内核测试改成 PASS。
```

## P4 的实际迭代：按优化后的执行路径观测

```text
[PROMPT]
修复 GDB 观察工具自身的问题，保持内核和教师测试不变。首轮 page_remove 符号被 O2 内联并由链接回收，后续断言行号落入冷失败块；satp 的有符号右移还会把 MODE=8 误读为负数。
[RELY]
真实 ELF/DWARF、check_pgdir 源码、现有完整失败日志、RV64 的 satp 位定义。
[GUARANTEE]
可重复的真实硬件断点和单步脚本，包含原始命令/输出及失败日志。
[SPECIFICATION]
根据实际调用处定位内联 page_remove，单步至 PTE 清零和 ref 减一，设置步数上限避免无限调试；不依赖断言失败分支的源行断点。以 unsigned long 解读 satp 再取高四位，核对根 PPN。真实单步 14 次保存和 14 次恢复，并验证实际首次 sret/函数参数链路。
```
