# 操作系统 Lab4：页映射与内核线程

本分支为 Lab4 本地交付，基于教师 lab4.zip，实现页映射维护、内核线程创建及协作调度。官方评分 30/30，补充故障/边界测试及真实 QEMU/GDB 检查通过。

- [实验报告](report/report.md)
- [完整模块提示词](report/prompt.md)
- [实验方法、测例与边界](report/test-plan.md)
- [演示步骤与手动 GDB](report/debug-plan.md)
- [源代码及运行说明](code/README.md)

最终实验报告以本分支 report/report.md 为准。原始运行与调试记录在 report/evidence，截图仅保留报告引用的六张。完整进程退出回收、用户 fork 和抢占调度不在本次实现范围。
