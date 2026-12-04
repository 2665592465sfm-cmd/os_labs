# uCore Lab5 用户进程

本仓库按本学期《riscv64-ucore 操作系统实验指导书》的 Lab5 要求组织。在 Ubuntu 22.04 下使用课程工具链和 QEMU 4.1.1。进入仓库后运行。

```bash
cd labcodes/lab5
source ~/os-course/env.sh
make grade
make -j4
make qemu
```

运行 GDB 陷入跟踪与两种进程复制模式的边界测例。

```bash
bash tools/verify_ecall.sh
bash tools/verify_ecall.sh host
bash tools/verify_lab5.sh eager
bash tools/verify_lab5.sh cow
```

`make grade` 默认使用逐页复制。切换到写时复制重新运行课程评分时使用 `make LAB5_COW=1 grade`。在同一个目录手工切换构建模式前先运行 `make clean`，避免复用另一模式的目标文件。

- [本学期 Lab5 手册](http://oslab.mobisys.top/lab2026/_book/lab5/lab5.html)
