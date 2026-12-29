# 操作系统Ⅰ xv6 虚拟内存管理综合实验报告

- 姓名：
- 学号：
- 实验环境：WSL 2，Ubuntu 24.04 LTS，RISC-V GCC 13.3.0，QEMU 8.2.2
- 课程仓库：`erenphy/ouc-os-vm`

## C0 虚拟地址观察

### 运行与观察

在 Ubuntu 终端执行自动测试，再启动 xv6 查看完整输出。

```bash
cd ~/os-labs/ouc-os-vm
python3 test-xv6.py vmobserve
make qemu
```

在 xv6 的 `$` 提示符下输入 `vmobserve`。退出 QEMU 时先按 `Ctrl+A`，松开后按 `x`。

自动测试输出 `OK`。脚本会编译内核、重建包含 `vmobserve` 的 xv6 文件系统，再启动 QEMU 并向 xv6 shell 发送命令。它检查程序的开始和结束标记、各地址字段以及 4096 字节的堆增长。`mkfs` 输出的块数是 xv6 文件系统镜像的构建记录。

本次手动运行得到以下虚拟地址。

| 观察项 | 实测值 | 来源 |
| --- | --- | --- |
| 代码地址 | `0x0` | 用户程序入口函数 `main` 的地址 |
| 全局变量地址 | `0x1000` | `&global_var`，位于数据段 |
| 栈变量地址 | `0x3FAC` | `&local_var`，位于用户栈 |
| 申请前的堆边界 | `0x4000` | 第一次 `sbrk(0)` |
| 申请后的堆边界 | `0x5000` | `sbrk(4096)` 后再次读取 |

结合程序输出和 `kernel/exec.c` 的栈分配代码，可以画出这次运行的低地址空间布局。

```text
高地址
0x5000  申请后的堆边界
0x4000  新分配的堆页起点，也是原来的堆边界
0x3FAC  栈变量，位于 0x3000–0x3FFF
0x2000  栈保护页起点
0x1000  数据段中的全局变量
0x0000  代码段中的 main
低地址
```

`sbrk(0)` 查询进程当前的内存边界。`sbrk(4096)` 在这次实验走立即分配路径，经 `sys_sbrk()`、`growproc()`、`uvmalloc()` 分配并映射一页，所以堆边界增加 4096 字节。`malloc()` 是用户态分配器，先用自己的空闲块，空间不足时由 `morecore()` 调用 `sbrk()` 扩展堆，然后再切分给调用者。`vmobserve` 直接调用 `sbrk()`，因此可以观察这次增长。

### 拆分 Sv39 地址

`0x3FAC` 的 `VPN[2] = 0`、`VPN[1] = 0`、`VPN[0] = 3`，页内偏移为 `0xFAC`。也就是虚拟页起点 `0x3000` 加上偏移 `0xFAC`。

- 页面大小为 `4096 = 2^12` 字节，最低 12 位用于选择页内字节。
- 一个页表页可存放 `4096 / 8 = 512` 个 PTE，每级需要 9 位索引。
- Sv39 的虚拟页号共 `39 - 12 = 27` 位，由三个 9 位索引组成。三级页表可以按需创建下级页表，稀疏地址空间只需为用到的区域建立页表页。

### C0-2 的调用路径

课程分支已启用 `user/vmobserve.c` 中的 `vmprint()` 调用。用户态入口由 `user/usys.pl` 生成，设置 `a7` 中的系统调用号并通过 `ecall` 进入内核。`usertrap()` 识别系统调用，`syscall()` 分派给 `kernel/sysproc.c` 的 `sys_vmprint()`，最终调用 `kernel/vm.c` 的 `vmprint(p->pagetable)`。实测打印了当前进程名 `vmobserve` 和页表根地址 `0x0000000087f25000`。C0 提供的 `vmprint_walk()` 在此处打印进入 C1 的提示，C1 再实现遍历。

## C1 页表结构与地址映射

### 地址解析和递归打印

`user/vmobserve.c` 通过 `PX(level, va)` 提取三级索引，用 `va & (PGSIZE - 1)` 提取页内偏移。实测解析结果与 C0 的手工推导一致。

`kernel/vm.c` 的 `vmprint_walk()` 从根页表递归遍历。`PTE_V` 为 1 的条目才打印。对于 R、W、X 都为 0 的有效条目，用 `PTE2PA()` 定位下一级页表。对叶条目，同一宏给出映射的物理页起点。递归中把当前层索引放到对应的虚拟地址位段，打印相应的虚拟地址起点。输出中的 `..` 数量表示层级。

```text
stack address : 0x3FAC
VPN[2]        : 0
VPN[1]        : 0
VPN[0]        : 3
offset        : 0xFAC
..0: Pte 0x21fc7801 PA 0x87f1e000 VA 0x0
.. ..0: Pte 0x21fc7401 PA 0x87f1d000 VA 0x0
.. .. ..3: Pte 0x21fc68d7 PA 0x87f1a000 VA 0x3000
```

### USYSCALL 只读页

`USYSCALL` 是每个进程用户页表里的固定虚拟地址 `0x3fffffd000`，位于 `TRAPFRAME` 下一页。`allocproc()` 在分配 trapframe 后另分配一个物理页，清零并写入该进程的 PID。`proc_pagetable()` 将这页以 `PTE_R | PTE_U` 映射到 `USYSCALL`。映射失败时回收已经建立的页表映射，进程创建的清理路径负责释放物理页。正常回收时先解除映射，再释放进程持有的物理页。

每个进程使用相同的 `USYSCALL` 虚拟地址，各自映射到自己的物理页。`getpid()` 通过系统调用进入内核，`ugetpid()` 则从该页直接读取 PID。运行 `usyscalltest` 时，实测两者都返回 `4`，并显示 `USYSCALL TEST PASSED`。前面的 `USYSCALL VA : 0x3fffffd000` 是 `allocproc()` 在成功建立进程页表后打印的地址。

### 查询虚拟地址

`uvmlookup` 解析十六进制地址，通过 `vmlookup` 系统调用查询当前进程页表。内核先检查地址是否在 xv6 支持的虚拟地址范围，再调用 `walk(pagetable, va, 0)`。找到有效叶 PTE 后，`PTE2PA(*pte)` 得到物理页起点，物理地址等于页起点加页内偏移。

| xv6 命令 | 实测结果 |
| --- | --- |
| `uvmlookup` | 显示参数用法 |
| `uvmlookup 0x12` | PTE 为 `0x21fcbc5b`，物理页起点 `0x87f2f000`，偏移 `0x12`，物理地址 `0x87f2f012` |
| `uvmlookup 0x333333` | 显示 `not mapped` |
| `uvmlookup 0x3fffffd000` | PTE 为 `0x21fd4813`，低 5 位为 `0x13`，对应 `V=1, R=1, W=0, X=0, U=1`，验证用户态只读 |
| `uvmlookup 0x4000000000` | 显示 `not mapped`，查询后仍能回到 xv6 shell |

运行方法如下。物理地址和 PID 会随当次运行而变化。

```bash
cd ~/os-labs/ouc-os-vm-c1
make qemu
```

在 xv6 shell 中执行。

```text
vmobserve
usyscalltest
uvmlookup 0x12
uvmlookup 0x333333
uvmlookup 0x3fffffd000
```

## C2 延迟分配与缺页异常

### 实现过程

`sbrklazy()` 通过 `sys_sbrk()` 增大进程的内存边界 `p->sz`。新区域最初只登记虚拟地址范围。第一次读写未映射的页面时，硬件进入 `usertrap()`。`scause=13` 表示读缺页，`scause=15` 表示写缺页，`stval` 提供触发异常的虚拟地址。

`vmfault()` 检查地址是否在当前进程的合法范围、页表中是否已有有效映射，然后按页对齐、分配并清零一个物理页，以用户可读写权限建立映射。如果分配或映射失败，会释放本次分配的物理页并返回失败。`usertrap()` 在合法缺页得到处理后返回用户态重新执行原指令。遇到越界访问或已映射页面的权限故障时，内核结束当前进程。用户态读写和系统调用复制用户缓冲区都可触发对合法延迟页的分配。`fork()` 和内存回收沿用课程代码中跳过未映射页的处理。

### 验证与复现

手册 C2 环境步骤沿用了 C1 的分支名。实际从课程的 `c2-lab` 分支开始，在独立的 `c2` 工作目录中实现。

```bash
cd ~/os-labs/ouc-os-vm-c2
make qemu
```

在 xv6 shell 中执行 `vmfaulttest`。实测结果如下。

| 测试 | 观察内容 | 结果 |
| --- | --- | --- |
| 单页延迟分配 | 首次写入触发分配并能读回 | PASS |
| 多页缺页 | 三个页面可以分别首次访问并保留各自的数据 | PASS |
| 跨页访问 | 相邻两页边界上的字节都能正确读写 | PASS |
| 非法访问 | 子进程向虚拟地址 `0xb000` 写入时触发写缺页并被内核终止 | PASS |

第四项运行时出现 `usertrap(): invalid page fault scause=0xf pid=4 stval=0xb000`，随后测试显示 `PASS`。这条日志对应测试程序故意发起的越界访问。另运行了 `usyscalltest`、`usertests lazy_alloc`、`usertests lazy_unmap`、`usertests lazy_copy` 和 `usertests -q`，均通过。

## 实验中发现和解决的问题

- 课程版用户态 `printf()` 虽然从参数中读取 64 位整数，但转换时把它放入 32 位临时变量，导致 `uvmlookup` 回显的高地址被截断。C1 和 C2 改用 64 位临时变量，查询 `0x3fffffd000` 已能显示完整位数。
- 虚拟地址超出 xv6 的 `MAXVA` 时，直接传给 `walk()` 会触发内核断言。查询入口在调用 `walk()` 前检查地址范围，因此能安全报告未映射。
- 编译 C2 时，`proc.h` 和 `proc.c` 重复引入了 `struct usyscall` 的定义。`proc.h` 中的指针声明只需要结构体标签，因此让使用完整结构体的 C 源文件包含该头文件即可。
