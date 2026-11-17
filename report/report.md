# 操作系统实验报告

## 实验基本信息

| 项目     | 内容                                      |
| ------ | --------------------------------------- |
| 实验名称   | Lab4：虚拟页操作、内核线程创建与调度                    |
| 小组成员   | 2412396 申丰铭（组长）、2411688 马翔宇、2413992 任诗清 |
| 技术验证日期 | 2026-11-10                              |
| 提交分支   | lab4                                    |

### 小组分工

| 成员  | 本次工作                                                                                                                                                          |
| --- | ------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 申丰铭 | 统筹；模块规格与提示词、代码实现与依赖适配、官方/补充测试、GDB 验证及技术材料整理                                                                                                                   |
| 马翔宇 | 负责模块逻辑复核、边界测例设计与回归测试；复现官方grade评分、故障注入测例，核对资源回收与错误返回行为；整理测试日志，协助定位TLB失效、表页分配失败回滚、PCB/内核栈资源泄漏类问题；校验报告数据与GDB输出一致性                                                |
| 任诗清 | 负责启动阶段的调试分析与记录整理：检查 OpenSBI 传入的 HartID 和 DTB 参数，分析 entry.S 中 boot_hartid、`boot_dtb` 的保存过程；结合 nm、`objdump` 和 GDB 检查内核入口、符号地址及 DTB 物理/虚拟地址映射，整理 DTB 初始化异常的定位过程。 |

## 一、实验目的与整体逻辑

本实验在物理页管理和 Trap 返回能力上，构造可创建、可登记、可切换执行的内核线程。先保证映射、引用计数与 TLB 一致，再构造 PCB、内核栈和初始现场，最后让调度器选择线程并完成真正的寄存器切换。

```text
kern_init -> pmm_init（原页/页表/SLOB 自检）
 -> pic_init / idt_init -> vmm_init（原 VMA 自检）
 -> proc_init（包装 idle、创建 init）-> clock_init / intr_enable
 -> cpu_idle -> schedule -> proc_run -> switch_to
 -> forkret -> forkrets -> __trapret -> sret
 -> kernel_thread_entry -> init_main(arg) -> 原 do_exit 占位终点
```

课程依据：[练习要求](http://oslab.mobisys.top/lab2026/_book/lab4/lab4_2_1_exercises.html)、[报告要求](http://oslab.mobisys.top/lab2026/_book/lab4/lab4_5_labs_requirement.html)。教师包原始 68 文件及哈希见 [source-audit.json](evidence/source-audit.json)，课程快照来源见 [course-sources.json](evidence/course-sources.json)，需求映射见 [requirements.md](requirements.md)。

## 二、实验环境与 AI 协作

| 项目           | 本次环境                                                |
| ------------ | --------------------------------------------------- |
| 系统           | WSL2 / Ubuntu 22.04.5 LTS                           |
| QEMU / 固件    | QEMU 4.1.1 / OpenSBI 0.4                            |
| 交叉 GCC / GDB | riscv64-unknown-elf GCC 10.2.0 / multiarch GDB 12.1 |
| 目标           | RV64GC / LP64D，单 hart，默认 128 MiB                    |
| 验证方式         | 独立构建树与临时测例树；Lab2/Lab3 保持独立                          |

版本输出见 [environment.txt](evidence/environment.txt)。

| 成员  | 工具      | 底层模型                                                              |
| --- | ------- | ----------------------------------------------------------------- |
| 申丰铭 | chatgpt | GPT-6                                                             |
| 马翔宇 | chatgpt | GPT-6                                                             |
| 任诗清 | chatgpt | 辅助分析 RISC-V 启动流程、`entry.S` 汇编、GDB 寄存器输出及 DTB 地址映射；具体模型版本以当时会话记录为准 |

先依据原始框架编写闭合模块的 Prompt / Rely / Guarantee / Specification，再生成实现，以原测试、构造测例、资源故障和 GDB 验证。

## 三、依赖适配与保护范围

Lab4 的 Page 新增 pra_page_link/pra_vaddr，当前 RV64 下 sizeof(Page)=64。默认 32768 个描述符占 2097152 字节，不能沿用 Lab3 的 40 字节；实际日志中描述符 VA=0xffffffffc020e000，空闲起点 PA=0x8040e000，初始空闲 31730 页。地址会随链接布局变化，以本次记录为准。

原本 default_pmm.c 引用不存在的 best_fit_pmm.h，而其头文件和 pmm.c 使用 default_pmm_manager。本次将引用改为实际 default_pmm.h，在现有接口下移植已验证 Best-Fit，原 basic_check/best_fit_check 不动。page_init 按本次 DTB、end、实际 Page 大小登记空闲区，并保留 Lab4 同步包装。Trap 只填 lab3 位置，保留 SAVE_ALL、forkrets、trapframe 和其他原函数。

Makefile 明确 RV64GC/LP64D，并用最小 GDB 启动器设置目标架构。教师 grade.sh、inject.py、test_lab4.c/.h、check_pgdir/check_boot_pgdir、kmalloc/VMM、头文件布局、进程入口和原 do_exit 均保持原样。必要修改共八个原文件，详细区域与新增工具见源码审计。

## 四、模块设计与实现

### 4.1 虚拟内存页操作

[page_insert/page_remove](../code/kern/mm/pmm.c) 通过既有 get_pte 查找或创建普通页表路径。la 可带页内偏移，原始 0x100 测例仍映射所属页。成功写入目标 PPN、请求权限和 PTE_V，并调用原 tlb_invalidate。

插入新映射增加目标引用；同页同址重插抵消临时引用增加，只更新权限，不释放页面；不同页替换先撤销旧映射并减少旧引用，仅最后引用变为零时释放。多个 VA 指向一页时逐个计数。删除无映射地址不分配表页也不报错；有效删除清 PTE、失效 TLB、减少引用并按需释放，保留中间表页。

get_pte 的第二次表页分配失败时可能已创建父表。本模块记录调用前根项，仅在本次新建父表后失败时撤销并回收它，返回 -E_NO_MEM。已有父表和旧映射不动。补充测试分别限制可成功分配次数为 0、1，核对引用、表项和空闲页数恢复。

原始部分检查以 perm=0 检查映射元数据，不能把这种 PTE 直接解释为可供硬件访问的普通 RW 叶页；真实访存用例使用 PTE_R|PTE_W。对已存在大页的拆分不是此模块能力。

### 4.2 进程创建及初始化

[proc.c](../code/kern/process/proc.c) 的 alloc_proc 分配并清零 PCB，state=PROC_UNINIT、pid=-1、pgdir 指向内核根页表，其他指针/计数/context/name 归零，链表节点自连。

proc_init 初始化进程链表与 PID 哈希，把当前启动流包装为 idleproc：PID0、PROC_RUNNABLE、复用 bootstack、need_resched=1、current=idle。idle 计入 nr_process，但不作为普通节点加入 proc_list；调度器显式以它保底。随后创建 PID1 的 initproc 并命名 init。

kernel_thread 构造临时 Trap frame：s0=函数、s1=参数、epc=kernel_thread_entry，SPP/SPIE=1、SIE=0，并保留 ABI 所需 gp/tp。do_fork 依次分配 PCB、独立两页内核栈、处理内核 mm 占位、构造首次现场；完成后在中断保护下分配 PID、登记哈希/链表、增加计数并唤醒。

copy_thread 将 frame 放在新栈顶下方，子 a0=0，sp 取指定值或新栈顶，context.ra=forkret、context.sp=frame。此时还没有执行新线程，后续由切换/Trap 恢复链首次进入。copy_mm 只保持 mm=NULL，不实现用户 fork。各资源阶段失败沿反方向回收，未完成对象不登记；数量到 MAX_PROCESS 返回 -E_NO_FREE_PROC。

### 4.3 调度与上下文切换

[schedule](../code/kern/schedule/sched.c) 在本 hart 中断保护下清 need_resched，从当前普通节点之后开始一圈扫描；idle 从头扫描。只选择 PROC_RUNNABLE，跳过链表头、睡眠和僵尸节点，无合适线程时选 idle，增加选中者 runs；自选时不做实际切换。

[proc_run](../code/kern/process/proc.c) 更新 current，以目标 pgdir 的物理页号构造 Sv39 satp（MODE=8），刷新 TLB 后调用 switch_to。不能使用框架保留的 Sv32 lsatp。原执行流重新运行时才完成其 local_intr_restore；新线程的首次中断状态则由初始 Trap frame 和 sret 决定。

[switch_to](../code/kern/process/switch.S) 保存/恢复 ra、sp、s0..s11，共 14 项、112 字节。它是同步函数调用边界，调用者按 ABI 处理仍需保留的 caller-saved 值，不需要复制 36 槽 Trap frame，也不能保证所有 caller-saved 寄存器跨普通函数调用保持原值。

首次切换恢复 ra=forkret，经 forkrets 把 sp 设置到新 frame；__trapret 恢复现场，sret 进入 kernel_thread_entry，再将 s1 放进 a0，通过 s0 调用 init_main。该链路在真实 GDB 中逐段验证，不只是打印函数名。

### 4.4 实际迭代与问题处理

1. 首轮内核编译和默认启动已成功，但 make grade 得到 0/30，提示没有 QEMU 记录。保留 [首轮评分](evidence/grade-first.txt)。进一步复现发现无 ELF 的 multiarch GDB 连接拒绝目标描述，出现 Truncated register 37，目标未运行；见 [诊断记录](evidence/grade-gdb-break.txt)。新增 grade_gdb.sh，在透传参数前设置 riscv:rv64，原评分和测试不改，复跑 30/30。
2. 首次 GDB 页删除观察使用 page_remove 符号，但 O2 内联后独立函数被链接回收；改用真实调用点。随后把断言行作为停止点时落入冷失败块，正常路径不会停住；改为沿实际内联代码单步至 PTE=0、ref=1，设置步数上限。失败记录见 [第一次](evidence/gdb/first-attempt-mappings.txt)、[第二次](evidence/gdb/second-attempt-mappings.txt)，最终真实路径单步 89 条后观察到目标效果。
3. 工具把 satp 当作有符号值右移，误判 MODE；实际寄存器已是 0x8000000000080208。改为 unsigned long 再右移，核对 MODE=8 和 PPN。保留 [首次线程观察](evidence/gdb/first-attempt-threads.txt)。这些是测试/调试工具迭代，不编造为内核算法 bug。

## 五、实验方法、测例、边界与调试

### 5.1 实验方法

采用原样自检和评分作为基线，构造映射/调度状态序列，逐次断言结构、引用、页数和执行结果；用隔离故障注入覆盖失败清理；通过真实访存检查旧 TLB 不继续提供旧页；通过汇编区别值和栈哨兵检查多轮切换；最后用 GDB 观察运行中的 CSR、frame/context 和指令。

### 5.2 测例与边界摘要

| 测例                           | 结果与检查                                                  |
| ---------------------------- | ------------------------------------------------------ |
| 原默认运行                        | 页分配/页表/SLOB/VMA 自检通过，init PID1 和 Hello world 输出        |
| 原官方评分                        | PMM 10/10；Process Create 10/10；Schedule 10/10；合计 30/30 |
| 同页重插、权限变化、别名及替换              | 引用数和空闲页数符合每步状态                                         |
| 无映射反复删除、带偏移 la               | 不重复释放或创建表页，按所属页处理                                      |
| 第一级/第二级表页不足，已有父表下不足          | -E_NO_MEM，目标引用/已有父表不变，测试页数恢复                           |
| 真实 VA 先映射 A 再改 B             | 实际读到 B，写入由 B 的内核映射可见                                   |
| PCB/栈/mm 失败，进程上限             | 负错误码，未挂半成品、未增加计数，资源回收                                  |
| 两线程各 25 次切换                  | s0..s11 区别值、返回链、栈哨兵保持                                  |
| sleeping/zombie、当前自选、idle 回退 | 跳过不可运行；自选无实际切换；idle 为合成选择验证                            |
| SIE 原开/关                     | 返回后原状态保持                                               |

详细每个输入、目的和覆盖边界见 [test-plan.md](test-plan.md)。原官方评分不覆盖全部边界，不能只用分数替代测试。

### 5.3 QEMU/GDB 调试流程

1. 构建保留调试符号的实际内核，QEMU 从复位暂停，GDB 加载 ELF、选择 RV64 并连接。
2. 在 page_insert 入口核对参数，返回后核对 PPN 与 ref=1；在实际别名删除路径单步至 ref 2→1、PTE 清零。
3. 在 cpu_idle 停止：current PID0、init PID1、进程数 2；检查 context=112B、frame=288B、独立栈和初始返回链。
4. 调度选中 init 后在 switch_to 停止：current 已更新，a0/a1 指向旧/新 context，satp MODE=8、PPN=boot_pgdir_pa>>12。
5. 实际单步 14 条保存和 14 条恢复，逐项核对旧 context 和新寄存器。随后 ret 到 forkret，再跟踪 forkrets 和 __trapret。
6. 到实际 sret 前检查新栈、EPC、s0/s1、SPP/SPIE/SIE；单步 sret 后到 kernel_thread_entry，再检查参数进入 a0 并执行 init_main。

本次实际 satp=0x8000000000080208；新 frame=0xffffffffc0411ee0，新栈顶=0xffffffffc0412000；sret=0xffffffffc0200de0；kernel_thread_entry=0xffffffffc020323a。以上地址仅对应本次默认构建，修改后应重新从 ELF 获取。

完整命令与运行记录：[映射命令](evidence/gdb/mappings.gdb)、[映射输出](evidence/gdb/mappings.txt)、[线程命令](evidence/gdb/threads.gdb)、[线程输出](evidence/gdb/threads.txt)。交互式双终端演示见 [debug-plan.md](debug-plan.md)。

### 5.4 测试截图

![官方评分](images/grade.png)

![默认内核线程运行](images/default-run.png)

![补充测例与边界](images/extra.png)

![页映射与引用的真实调试](images/gdb-mappings.png)

![上下文和页表切换](images/gdb-switch.png)

![首次 sret 与线程函数](images/gdb-entry.png)

说明：以上图片为真实运行日志展示页面的截图，不是终端窗口截图。图中是原始输出节选；完整命令、编译、运行、评分及调试记录保存在 [report/evidence/](evidence/)，图片与原记录的对应行及哈希见 [image-sources.json](evidence/image-sources.json)。

### 5.5 复现命令

```bash
source ~/os-course/env.sh
cd ~/os-course/os-labs-lab4/code
make -j4
make qemu
make grade
make -j4
python3 tools/run_validation.py --out /tmp/lab4-extra
python3 tools/debug_threads.py --out /tmp/lab4-gdb
```

正式测试摘要见 [extra/summary.json](evidence/extra/summary.json) 和 [gdb/summary.json](evidence/gdb/summary.json)。默认线程函数返回后原 do_exit 触发 process exit!! panic，原 kmonitor 再调用 SBI 关机，实际退出码 0；这不表示实现了进程退出、资源回收或 wait。

## 六、扩展思考与 OS 原理

### 6.1 local_intr_save/restore

宏先保存原 SIE，再关闭本 hart 的中断；退出时只有原先开中断才重新开启。嵌套调用内层记录原状态为关闭，所以内层退出不应提前开中断。它能保护单 hart 的链表与 current/页表/寄存器切换一致性，不能代替多核锁或内存屏障。

### 6.2 Sv32、Sv39、Sv48 与重复代码

三种模式都由虚拟页号逐级索引，非叶项指向下一级表，叶项提供物理页号和权限。Sv32 两级、每级 10 位索引、4 字节 PTE；Sv39 三级、每级 9 位、8 字节 PTE；Sv48 四级、每级 9 位、8 字节 PTE，基础页均为 4KiB。get_pte 中两段类似逻辑对应 Sv39 到最终页表之前的两级：检查、必要时分配清零、登记、进入下一级。高位规范地址、权限和大页叶项也要符合各模式规则。

### 6.3 查找与创建是否分离

合并接口对教学代码简洁，但 create 参数掩盖内存分配、失败回滚和并发副作用。只读 lookup 与可失败 ensure_path 分离能让调用者更明确；进一步可提取统一逐级遍历和事务式创建。重构必须兼容原接口和测试，本次保持教师 get_pte 不动，由 page_insert 回收本次新建父表的失败路径。

### 6.4 知识点对应与范围

| 本次实现                      | OS 原理       | 关系与限制                  |
| ------------------------- | ----------- | ---------------------- |
| PTE/ref/TLB 同步            | 地址翻译和资源引用管理 | 软件表项更新不等于缓存自动更新        |
| PCB、PID、内核栈               | 执行实体与线程私有状态 | 本次共享内核地址空间，不是独立用户进程    |
| 调度扫描与 proc_run            | 调度策略与切换机制   | 选择对象和搬运状态分属不同层         |
| 14 项 context 与 36 槽 frame | ABI 与异常上下文  | 同步函数边界和异步 Trap 的保存范围不同 |
| SPP/SPIE 与首次 sret         | 特权返回        | 本次返回 S 模式，不能固定解释成 U 模式 |
| 本地关中断                     | 临界区原子性      | 单 hart 防中断，不等于 SMP 安全  |

尚未完整对应：用户空间 fork/exec、缺页按需调入、写时复制、系统调用、进程退出与回收、阻塞唤醒完整生命周期、时间片抢占、公平性和多核调度。本实验不能据一次 init 执行就宣称已实现通用进程管理。

## 七、模块规格与提示词

以下为本次交付 AI 的完整模块规格与真实工具迭代，与 [prompt.md](prompt.md) 一致。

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

## 八、个人总结

申丰铭：本次把页映射一致性、线程资源生命周期和首次执行链拆成可独立验证的模块。映射失败不只影响返回值，还可能遗留中间表页；线程创建成功不只需要 PCB，还必须满足栈、frame、context 和 ABI 的一致性。通过故障注入、实际访存和寄存器单步，分别核对资源状态、缓存行为和真实执行路径。调试时还需要辨别优化后的源码位置与工具自身的数据类型，避免把工具错误直接解释成内核错误。

马翔宇：本次实验我主要承担代码复核、测试验证与问题复现工作。针对虚拟内存模块，重点核对`page_insert`、`page_remove`的引用计数变更逻辑，复现同页重映射、别名映射、替换映射、幂等删除等边界场景，验证ref计数、空闲页数量、TLB刷新行为是否符合预期；针对get_pte表页分配失败的回滚逻辑，复现两级页表分配失败场景，确认不会残留孤儿中间表页，错误码与资源状态保持一致。

在进程与调度模块，对`alloc_proc`、`do_fork`资源申请‑回收链路做走查，模拟PCB分配失败、内核栈分配失败、进程数达到上限等故障，确认半成品对象不会加入全局链表、nr_process不会错误累加。同时跟踪`switch_to`汇编上下文保存恢复、`forkret‑forkrets‑__trapret‑sret`完整执行链路，核对context与trapframe二者保存范围的区别，确认被调用者保存寄存器s0‑s11跨线程切换保持不变，区分开同步上下文切换与异步Trap帧恢复两套机制。

任诗清：本次我主要参与 Lab4 启动阶段的分析与调试。首先阅读 kern/init/entry.S，梳理 OpenSBI 通过 a0 和 a1 分别传入 HartID 与 DTB 物理地址的启动参数约定，并结合反汇编检查 boot_hartid、`boot_dtb` 的保存指令及其目标地址。随后使用 nm 和 objdump 查看 kern_entry、`kern_init`、`boot_page_table_sv39`、`boot_hartid` 和 boot_dtb 等符号的布局，并通过 GDB 在内核物理入口、参数保存位置和 dtb_init 处设置断点，检查寄存器和内存内容。

调试过程中，我确认内核入口处 a0=0、`a1=0x87000000`，并检查到 boot_dtb 中保存的值为 0x87000000。进一步检查 DTB 物理地址 0x87000000 和高地址映射位置 0xffffffffc7000000，两处均观察到 FDT 文件头字节 d0 0d fe ed。这些检查帮助我理解了 OpenSBI 向 S-mode 内核传递启动参数的过程，以及 Sv39 高地址映射与 DTB 访问之间的关系。

在后续调试中，`dtb_init` 尚未稳定完成，QEMU 出现重复输出 DTB Init 并最终超时的情况。因此，我继续围绕 DTB 虚拟地址计算、FDT 头部解析和初始化调用流程整理问题，并记录了相应的 GDB 观察结果。通过这部分工作，我加深了对 RISC-V 启动过程、页表映射、汇编指令和底层调试方法的理解，也认识到仅验证启动参数和文件头可读，并不能代替内核完整启动及功能测试。
