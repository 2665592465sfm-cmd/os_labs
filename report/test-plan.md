# Lab4 实验方法、测例与边界

验证日期：2026-11-10。QEMU 4.1.1 / OpenSBI 0.4，Ubuntu 22.04，RV64GC/LP64D，单 hart。以下结果来自实际运行；人员复现不等于技术工具运行，由成员另行确认。

## 实验方法

1. 保留教师代码包、哈希及原断言，先运行原始 make grade；每项 10 分，总分 30 分。
2. 构造明确的页映射序列，逐次核对 PTE、引用数、空闲页数；切换到独立测试页表进行真实 load/remap/store。
3. 在隔离构建树设置资源故障；正式代码、教师测试和原断言均不注入故障开关。
4. 用两个工作线程各执行 25 次主动让出，汇编写入 s0..s11 区别值并逐次比较，栈中放哨兵。
5. 启动真实 QEMU/GDB，核对实际调用、CSR、内存结构和单步后的寄存器，保留完整脚本和输出。

## 测例与预期结果

| ID | 输入/操作 | 期望与实际覆盖 |
|---|---|---|
| T01 | make -j4、make qemu | 原页分配、页表、SLOB、VMA 自检通过；init PID=1，输出 Hello world |
| T02 | make grade | PMM 10/10、Process Create 10/10、Schedule 10/10，30/30 |
| T03 | 以 va+0x88 插入普通物理页 | 允许页内偏移，定位所属 PTE，ref=1 |
| T04 | 同页同址重插并由 RW 改 R | ref=1、空闲页数不变，请求权限位更新 |
| T05 | 同一页两个地址，再用其他页替换第二个映射 | ref 1→2→1，替换页 ref=1；最后映射移除才释放 |
| T06 | 连续删除同一映射、删除缺失上级表的地址 | PTE=0，第二次不增减引用，不分配任何表页 |
| T07 | 真实读取 A，重映射为 B，再读写同一 VA | 读取 B 数据，写入结果在 B 的内核映射中可见 |
| T08 | 新根路径的表页分配预算设为 0、1 | -E_NO_MEM，目标 ref 不变，新父项撤销，页数恢复 |
| T09 | 已有父表下分配新子表失败 | 原父项不变，已有映射不破坏，页数不变 |
| T10 | 映射测试清理全部自建数据/表页 | nr_free_pages 恢复测试前值 |
| T11 | alloc_proc 后逐字段检查 | UNINIT、pid=-1、内核 pgdir、零 context/name、空链表节点 |
| T12 | PCB、内核栈、copy_mm 阶段分别注入失败 | -E_NO_MEM，进程数和链表不变，已获得资源回收 |
| T13 | 临时设置 nr_process=MAX_PROCESS | -E_NO_FREE_PROC，不分配资源或登记节点 |
| T14 | 创建两个内核线程 | PID/哈希可查，parent 正确，独立内核栈、frame/context 对齐，a0=0 |
| T15 | 两个线程各 25 次 yield | s0..s11、返回链和栈哨兵保持，两个线程均完成 |
| T16 | 可运行链表夹入 sleeping/zombie | 不执行这两个节点，runs 保持 0 |
| T17 | 无 runnable 的合成选择场景 | current 临时设为 idle、全部普通节点非 runnable，选择 idle；不冒称执行了真实 init→idle 切换 |
| T18 | 只剩当前线程可运行、proc_run(current) | 不发生实际切换，runs/need_resched 依规格更新 |
| T19 | SIE 原开/关两种情况下调度与自选 | 返回后恢复原中断状态，不在切换中途开中断 |
| T20 | GDB 观察实际 check_pgdir | ref 0→1、PTE 的 PPN 正确，别名删除 ref 2→1 且 PTE=0 |
| T21 | GDB 观察实际首次线程切换 | context=112B、frame=288B、satp MODE=8/正确 PPN，28 条保存/恢复指令后 14 个字段一致 |
| T22 | GDB 观察首次 sret 和入口 | 新栈恢复；SPP/SPIE/SIE 正确；fn=init_main、arg=Hello world!! |

## 运行方式与证据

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

证据：[官方评分](evidence/grade.txt)、[默认运行](evidence/default-run.txt)、[补充摘要](evidence/extra/summary.json)、[补充运行](evidence/extra/qemu.txt)、[GDB 摘要](evidence/gdb/summary.json)、[页操作 GDB](evidence/gdb/mappings.txt)、[线程 GDB](evidence/gdb/threads.txt)。

测试中的 copy_mm 失败由隔离树注入，正式内核的 copy_mm 为内核线程占位并总是成功。空闲回退是合成选择验证；多线程往返与首次 idle→init 切换则为真实动态执行。权限降级验证 PTE 位，未故意执行写只读页产生权限异常。

## 尚未覆盖的功能

用户地址空间复制、任意地址合法性验证、对大页叶项的拆分、用户线程/系统调用、完整进程退出与回收、抢占调度、SMP 同步、浮点/向量上下文。教师 get_pte 的原始页表项语义保持不变，不声称在新版本硬件上验证了所有权限组合。

默认 init_main 返回后原 do_exit 会 panic("process exit!!.")，原 kmonitor 随即 sbi_shutdown，实际 QEMU 退出码为 0。这个现象是教师框架边界，不等于完成了正常进程退出，也不作为未处理的断言失败忽略。
