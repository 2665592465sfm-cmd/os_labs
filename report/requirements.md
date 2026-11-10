# Lab4 需求与边界

课程来源：[练习](http://oslab.mobisys.top/lab2026/_book/lab4/lab4_2_1_exercises.html)、[报告要求](http://oslab.mobisys.top/lab2026/_book/lab4/lab4_5_labs_requirement.html)，2026-11-10 抓取。教师原始包 68 个文件，原始哈希见 [source-audit.json](evidence/source-audit.json)。

| 模块 | 接口与要求 | 验收 |
|---|---|---|
| 依赖适配 | lab2 页初始化/Best-Fit；lab3 Trap；保留新 forkrets、kmalloc、Page 布局 | 原内存和 VMA 自检、源码审计 |
| 虚拟页操作 | page_insert/page_remove；引用计数、权限、TLB 和失败回滚 | 教师 PMM；别名/重插/替换/删除/失败/真实访存 |
| 线程创建 | alloc_proc/proc_init/kernel_thread/do_fork/copy_thread/copy_mm | 教师 Process Create；PCB/栈/失败回滚 |
| 调度与切换 | cpu_idle/schedule/proc_run/switch_to | 教师 Schedule；多轮/跳过/回退/寄存器和栈 |
| 扩展思考 | 中断保护；Sv32/Sv39/Sv48；get_pte 查找与分配分离 | 报告文字与实际代码对应 |
| AI 协作 | 四段式模块提示词、真实迭代、原接口与测试保护 | prompt.md、源码差异、运行/GDB 记录 |

重点：本实验是内核线程协作切换；copy_mm 只保持内核共享页表，不是用户 fork。switch_to 的 14 项 context 不等于 Trap 的 36 槽。页表 MODE 必须用 Sv39 64 位 satp，不能使用 lsatp。

教师 default_pmm.c 的 best_fit_pmm.h 引用在代码包中缺失，现有接口要求 default_pmm_manager，需最小兼容修复。原 do_exit 只 panic，保留该边界。指导书含 x86 TSS、iret 和旧地址图等历史解释，实际实现以本包 RV64 的 sret/satp/context 为准。
