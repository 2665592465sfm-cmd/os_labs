# Lab5 评分与现场调试

在已配置的 Ubuntu 终端进入仓库中的 `labcodes/lab5`。从 Windows Terminal 开始时，在两个 PowerShell 标签页分别执行 `wsl -d Ubuntu-22.04`，将这两个标签页记为 A 和 B。[课程双 GDB 分支任务](http://oslab.mobisys.top/lab2026/_book/lab5/lab5_4_gdb_ecall.html)

```bash
source ~/os-course/env.sh
export QEMU_DEBUG="$HOME/os-course/toolchains/qemu-4.1.1-debug/riscv64-softmmu/qemu-system-riscv64"
"$QEMU_DEBUG" --version
make clean && make qemu QEMU="$QEMU_DEBUG"
make grade QEMU="$QEMU_DEBUG"
make -j4
```

上面的命令在 A 依次执行。先确认默认 `hello` 正常运行并退出，再等 `make grade` 显示总分，最后重建默认镜像，供 GDB 加载 `bin/kernel` 与 `obj/__user_hello.out`。`QEMU_DEBUG` 指向实际安装的、带调试符号的 QEMU 4.1.1。评分和双 GDB 都使用端口 1234，依次运行。

## 自动回归与完整观测点

```bash
bash tools/verify_ecall.sh
bash tools/verify_ecall.sh host
```

第二条将带符号的 QEMU 4.1.1 启动在宿主 GDB 中，同时用 RISC-V GDB 连接客体。启动脚本从预配置的 `~/os-course/toolchains/qemu-4.1.1-debug` 寻找二进制，也可通过 `QEMU_DEBUG` 指定路径。

| 观察位置 | 现场解释 |
| --- | --- |
| 客体 `do_execve` | PID 2 的内核线程使用预留在内核栈顶的 Trapframe。装载完成后经 `forkrets` 进入公共返回路径。 |
| 首次 `__trapret` 和用户入口 | 待恢复的 PC 为 `0x800020`，用户栈为 `0x80000000`，SPP 为 0。 |
| 客体 `sys_getpid` 和宿主 `trans_ecall` | 加载用户 ELF 的符号，在 `0x800096` 的 `ecall` 执行前停住。TCG 翻译产生异常 helper 调用并结束翻译块。 |
| 宿主 `riscv_cpu_do_interrupt` | QEMU 读到 U 态调用和异常号 8。由于 `medeleg[8]=1`，把客体 PC 保存为 `sepc=0x800096`，切到 S 态并跳到 `stvec`。 |
| 客体 `__alltraps → trap` | 入口仍可读到原用户 SP，完成 `SAVE_ALL` 后用内核栈建立 288 字节 Trapframe。 |
| 客体 `syscall` | `a0=18` 对应 `getpid`，保存的 EPC 已由 `0x800096` 加 4。 |
| 宿主 `trans_sret` 和 `helper_sret` | TCG 翻译生成 helper 调用。helper 以 `SPP=0` 恢复 U 态，从 `SPIE` 恢复中断使能，返回 `sepc=0x80009a`。 |
| 客体 `__trap_sret` 和用户返回指令 | 恢复 `a0=2` 及用户 SP，客体到达 `0x80009a`。 |

## 手动双 GDB

A 控制宿主 QEMU，B 控制客体 uCore。按下面顺序切换窗口。进入 `(gdb)` 后，每输入一条命令就按一次回车。

### 1. A 启动宿主 QEMU 并等待 B 连接

```bash
gdb -q -nx --args "$QEMU_DEBUG" -machine virt -nographic -bios default \
  -device loader,file=bin/ucore.img,addr=0x80200000 \
  -gdb tcp:127.0.0.1:1234 -S
```

在 A 的 GDB 中设条件断点。异常号 8、`priv=0` 和 `gpr[10]=18` 将停点限定在 U 态的 `getpid`。`-S` 让客体在复位处等待连接。

```gdb
set pagination off
set disable-randomization off
tbreak riscv_cpu_do_interrupt if cs->exception_index == 8 && ((RISCVCPU *)cs)->env.priv == 0 && ((RISCVCPU *)cs)->env.gpr[10] == 18
run
```

### 2. B 停到 `ecall` 并单步

在 B 的 Ubuntu 终端进入和 A 相同的 `labcodes/lab5`，启动客体 GDB。

```bash
gdb-multiarch -q -nx bin/kernel
```

```gdb
set pagination off
set confirm off
set architecture riscv:rv64
set remotetimeout unlimited
add-symbol-file obj/__user_hello.out
disassemble sys_getpid
target remote localhost:1234
```

`add-symbol-file` 加载用户程序的符号。以下 `0x800096` 是本次镜像中 `ecall` 的地址，重编译后以 `disassemble sys_getpid` 显示的地址为准。

```gdb
thbreak *0x800096
continue
x/i $pc
p $a0
set $resume = $pc + 4
thbreak *__alltraps if $scause == 8 && $a0 == 18
si
```

执行 `si` 前，确认当前指令是 `ecall`、`a0=18`。`$resume` 记录正常返回时的下一条用户指令。执行 `si` 后切到 A，B 会等待宿主继续。

### 3. A 核对 U 态陷入 S 态

等 A 显示命中 `riscv_cpu_do_interrupt` 且当前栈帧可见参数 `cs`，再输入。

```gdb
set $env = &((RISCVCPU *)cs)->env
set $call_pc = $env->pc
p $env->priv
finish
p $env->priv
p $env->scause
p/x $env->sepc
tbreak helper_sret if env->priv == 1 && env->sepc == $call_pc + 4
continue
```

`finish` 让宿主跑完异常处理函数。`priv` 从 0 变为 1，`scause=8`，`sepc=0x800096`。设好返回断点并继续后，切回 B，B 应停在 `__alltraps`。

### 4. B 停到 `sret` 并单步

```gdb
thbreak *__trap_sret
continue
x/i $pc
p/x $sepc
p $a0
thbreak *$resume
si
```

执行 `si` 前，确认当前指令是 `sret`。内核已将 `sepc` 改为 `0x80009a`，`a0=2` 是 `getpid` 的返回值。执行 `si` 后切到 A，A 应命中 `helper_sret`。

### 5. A 核对回到 U 态，B 核对 PC 和返回值

在 A 执行。

```gdb
p $env->priv
finish
p $env->priv
continue
```

`priv` 从 1 变为 0。A 继续后切回 B，在用户态返回地址核对结果。

```gdb
p/x $pc
p/x $resume
p $a0
detach
quit
```

`$pc` 和 `$resume` 相等，本次均为 `0x80009a`，`a0` 为 2。B 断开后，等 A 的 QEMU 退出并回到 `(gdb)`，在 A 输入 `quit`。

## 边界测例

```bash
bash tools/verify_lab5.sh eager
bash tools/verify_lab5.sh cow
```

脚本在临时目录加入 `tools/tests/lab5_edges.c`。无效文件头应返回错误并继续执行旧映像，拆除旧映像后装载失败应回收并报告错误。子进程写入全局页后，父读出的初值应保持原值。向地址 `1` 回填状态应失败，随后合法调用仍能成功回收。有效 ELF 应从新程序入口执行，以 91 退出。子进程写原始只读页应触发页异常并退出，父进程仍读到原值。孤儿继续运行并由 init 回收。
