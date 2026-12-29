# 操作系统Ⅰ C3 写时复制 COW 实验报告

- 姓名：
- 学号：
- 实验环境：WSL 2，Ubuntu 24.04 LTS，RISC-V GCC 13.3.0，QEMU 8.2.2
- 基线：已完成 C2 的 `ouc-os-vm-c2`
- 分支：个人仓库 `c3`

## 一、实验目标

C3 把 `fork()` 的整页复制改为写时复制。父子进程在 `fork()` 后先共享同一批物理页，双方页表中的可写页清除 `PTE_W` 并设置软件定义的 `PTE_COW`。真正发生写入时，RISC-V 产生 Store/AMO Page Fault，内核再为写入者分配并复制物理页。

本次实现覆盖以下路径。

- `kernel/riscv.h` 增加 `PTE_COW`，使用 RSW 保留位 bit 8。
- `kernel/kalloc.c` 为每个物理页维护引用计数，最后一个引用释放时才回收到 freelist。
- `kernel/vm.c` 将 `uvmcopy()` 改为共享映射，新增 `cowfault()`，并让 `copyout()` 处理 COW 页。
- C2 的 `vmfault()` 在已有有效 PTE 且带有 COW 标志时转入 `cowfault()`。
- 新增 `user/cowtest.c`，验证普通写入、内核 `copyout()` 写入和 lazy 页面 fork。

课程仓库当前没有发布 `c3-lab` 分支，因此本次从已经完成的 C2 本地工作树建立 `c3` 分支，并保留课程原有的 `usyscalltest`、`vmfaulttest` 和 `usertests`。

## 二、设计说明

### 1. PTE_COW 和 PTE_W

`PTE_W` 表示硬件允许用户写入。清除 `PTE_W` 后，硬件会在写入时产生异常。单独把 `PTE_W=0` 当作 COW 标志不够，因为用户代码段和 `USYSCALL` 本来就是合法的只读页。COW 页还需要一个软件标志，代码使用 RSW 区域的 bit 8，也就是 `PTE_COW`。

### 2. 物理页引用计数

`kalloc()` 取出一个物理页时把引用计数设为 1。`uvmcopy()` 让子页表共享该物理页时调用 `pgrefinc()`。解除一个映射时仍调用 `kfree()`，但引用计数大于 1 时只递减，不把页放回 freelist。引用计数降到 0 时才清空页面并加入 freelist。

引用计数索引使用 `(pa - KERNBASE) / PGSIZE`。物理页地址位于 `KERNBASE` 到 `PHYSTOP` 之间，不能直接使用 `pa / PGSIZE` 作为数组索引。

### 3. fork 时共享页面

`uvmcopy()` 遍历父进程 `[0, sz)` 的页表。

- C2 的 lazy 空洞没有有效 PTE，子进程保持同样的空洞，不分配新页。
- 原本可写的页清除 `PTE_W`，设置 `PTE_COW`，父子页表指向同一个物理页。
- 原本只读的代码页保持只读，不被误标成 COW。
- 每建立一个子映射，物理页引用计数加一。
- 父页表权限修改后调用 `sfence_vma()`，避免当前 CPU 继续使用旧的可写 TLB 项。

### 4. 写时复制

`usertrap()` 仍然处理 scause 13 和 15。`vmfault()` 发现已有有效的 COW PTE 且本次是写缺页时，调用 `cowfault()`。

`cowfault()` 有两种情况。

- 引用计数为 1，说明没有其他页表共享该物理页。直接清除 COW、设置 W，然后刷新 TLB。
- 引用计数大于 1，分配新页、复制旧页内容，直接改写当前 PTE 指向新页，清除 COW 并设置 W，刷新 TLB，最后对旧页调用 `kfree()`。

修改后的 PTE 使用直接赋值，避免对已经存在的虚拟地址再次调用 `mappages()` 触发 remap panic。

### 5. copyout 特殊路径

内核函数 `copyout()` 在内核态直接通过物理地址写用户页，不会像用户态指令一样自动进入 `usertrap()`。因此 `copyout()` 在发现 COW PTE 后主动调用 `cowfault()`，再重新读取 PTE 和物理地址。真正只读的页仍然因为没有 `PTE_W` 而返回失败，`USYSCALL` 不会被误当成 COW 页。

## 三、验证过程

在 WSL 中进入 C3 工作树并编译。

```bash
cd ~/os-labs/ouc-os-vm-c3
make clean
make
make qemu
```

在 xv6 shell 中执行测试程序。

```text
$ cowtest
===OUC=== C3: COW TEST PASSED ===

$ usyscalltest
USYSCALL TEST PASSED

$ vmfaulttest
[1] basic lazy allocation...
    PASS
[2] multiple page faults...
    PASS
[3] cross-page access...
    PASS
[4] invalid page fault...
    PASS
=== c2 vmfault test finished ===

$ usertests -q
ALL TESTS PASSED
```

### cowtest 验证内容

1. 父进程申请一页并写入 `7`，子进程写入 `9`。子进程退出后，父进程仍读到 `7`，证明父子写入互不影响。
2. 父进程 fork 后，使用 pipe 让内核 `read()` 通过 `copyout()` 写子进程的共享页。子进程读到 `42`，父进程自己的页仍为 `7`，证明 `copyout()` 没有绕过 COW 破坏共享页。
3. 对尚未实际映射的 `sbrklazy()` 页面进行 fork，子进程首次写入时完成正常的延迟分配。

### 回归测试

在同一个 xv6 会话中还运行了 `usyscalltest`、`vmfaulttest` 和 `usertests -q`。C2 的四项缺页测试全部通过，既有用户测试的 quick 集合也显示 `ALL TESTS PASSED`。非法地址测试中的 `usertrap()` 日志属于测试程序故意触发的异常，随后测试确认该子进程已被正确终止。

## 四、思考题

### 问题 1

使用 PTE 的 RSW bit 8 作为 `PTE_COW`。不能只看 `PTE_W=0`，因为代码段、用户态只读页和 `USYSCALL` 也会清除 W，但它们不能在写缺页时复制成可写页。

### 问题 2

当物理页的引用计数降为 0 时才允许把它放回 freelist。只要还有一个进程页表指向它，就必须保留页面内容。

### 问题 3

改写 PTE 后调用 `sfence_vma()`，刷新当前 hart 的 TLB，保证后续访问使用新的物理地址和权限。

### 问题 4

内核态 `copyout()` 直接通过内核映射写物理页，不会因为用户页的 PTE_W 清除而自动进入用户态 Page Fault。如果不主动处理 COW，它会直接修改父子共享的旧物理页，导致两个进程的数据串改。因此 `copyout()` 必须先调用 `cowfault()`，再写入新的私有页。

### 问题 5

C2 的 lazy 页面已经计入 `p->sz`，但没有有效 PTE。`uvmcopy()` 遇到这种地址时跳过该页，不为父子进程分配物理页。子进程以后第一次访问它时，再由 `vmfault()` 分配清零页。

## 五、提交内容

代码位于个人仓库的 `c3` 分支。COW 实现、`cowtest` 和本报告分别对应以下文件。

- `kernel/riscv.h`
- `kernel/kalloc.c`
- `kernel/defs.h`
- `kernel/vm.c`
- `Makefile`
- `user/cowtest.c`
