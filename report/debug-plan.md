# Lab4 现场演示与 QEMU/GDB 调试

## 基本演示

Windows PowerShell 输入 `wsl -d Ubuntu-22.04`，Ubuntu 输入：

```bash
source ~/os-course/env.sh
cd ~/os-course/os-labs-lab4/code
git branch --show-current
qemu-system-riscv64 --version
make -j4
make qemu
make grade
make -j4
python3 tools/run_validation.py --out /tmp/lab4-extra
python3 tools/debug_threads.py --out /tmp/lab4-gdb
```

展示原内存与 VMA 自检、init PID=1、Hello world、原 do_exit 占位终点；官方总分为 30/30。make grade 清理构建，所以后续 GDB 前重新 make。脚本是实际启动 QEMU/GDB 和发送调试命令，不是读取历史日志伪造运行。

```bash
less /tmp/lab4-extra/qemu.txt
less /tmp/lab4-gdb/mappings.txt
less /tmp/lab4-gdb/threads.txt
```

## 双终端交互调试

终端 A（Ubuntu）：

```bash
source ~/os-course/env.sh
cd ~/os-course/os-labs-lab4/code
make -j4
make debug
```

终端 B（另开 Ubuntu）：

```bash
source ~/os-course/env.sh
cd ~/os-course/os-labs-lab4/code
make gdb
```

GDB 中输入：

```gdb
set pagination off
thbreak *cpu_idle
continue
p current->pid
p initproc->pid
p sizeof(struct context)
p sizeof(struct trapframe)
p/x initproc->context
p/x *initproc->tf
thbreak *switch_to
continue
p current->pid
p/x $satp
p/x $a0
p/x $a1
p/x $sp
x/14gx $a0
x/14gx $a1
si
```

到 cpu_idle 时 current 是 idle PID0，init PID1 已创建；context 112 字节，frame 288 字节。到 switch_to 时 current 已更新为 init，a0/a1 分别指向旧/新 context，satp 高四位为 8。刚才单步执行的是第一条保存指令。若从 switch_to 入口重新调试，`si 28` 对应 14 次保存及 14 次恢复；已经输入过一次 si 时，再输入 `si 27`。

继续观察首次恢复链（已停在 ret 前）：

```gdb
thbreak *forkret
si
thbreak *forkrets
continue
p/x $a0
thbreak *__trapret
continue
p/x $sp
disassemble __trapret
thbreak *kernel_thread_entry
continue
p/x $pc
p/x $sp
p/x $sstatus
p/x $s0
p/x $s1
si
x/s $a0
thbreak *init_main
si
p current->pid
```

forkrets 的 a0 是新 frame；__trapret 的 sp 等于该 frame；到 kernel_thread_entry 时 sret 已完成，sp 是新内核栈顶，s0=init_main，s1=字符串参数。入口第一条把 s1 移到 a0，第二条 jalr s0 执行线程函数。sret 按 SPP 返回 S 模式，返回后 SPP 清零不代表刚刚返回了 U 模式。

需要对着实际 sret 单步时，先用 `disassemble __trapret` 找到本次构建的 sret 地址，使用 `thbreak *实际地址`；再在 kernel_thread_entry 设置临时硬件断点并 `si`，避免旧版 QEMU 仅依赖 sret 单步时没有稳定停止。不要照抄报告中的固定地址到改动后的内核。

## 页表观察

另一次全新 QEMU 启动时，在 `page_insert` 入口用硬件断点观察 a0=pgdir、a1=Page、a2=la、a3=perm，再观察返回后 PTE 的 PPN 与 ref。`page_remove` 可能被 O2 内联并移除独立符号，要在实际 check_pgdir 调用处设断点或沿内联代码单步。完整可直接检查的命令见 [mappings.gdb](evidence/gdb/mappings.gdb)。普通 `break` 会改写指令，观察 Trap/切换优先使用 `thbreak`。

## 现场讲解对应代码

- [pmm.c](../code/kern/mm/pmm.c)：同页重插、别页替换、最后引用释放、TLB 失效、表页失败回滚。
- [proc.c](../code/kern/process/proc.c)：PCB/栈/首次 frame、发布顺序、失败清理、Sv39 切换。
- [sched.c](../code/kern/schedule/sched.c)：一圈扫描、跳过不可运行、idle 回退。
- [switch.S](../code/kern/process/switch.S)：14 项 context 与 ABI。
- [trapentry.S](../code/kern/trap/trapentry.S)、[entry.S](../code/kern/process/entry.S)：首次运行如何接到 sret 和 fn(arg)。
