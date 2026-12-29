#include "kernel/types.h"
#include "kernel/riscv.h"
#include "user/user.h"

int global_var = 123;

int
main(void)
{
  int local_var = 456;

  // calling vmprint() to print the current process's page table
  uint64 va = (uint64)&local_var;

  printf("\n===OUC===c1: address analysis ===\n");
  printf("stack address : 0x%lx\n", va);
  printf("VPN[2]        : %lu\n", PX(2, va));
  printf("VPN[1]        : %lu\n", PX(1, va));
  printf("VPN[0]        : %lu\n", PX(0, va));
  printf("offset        : 0x%lx\n", va & (PGSIZE - 1));
  printf("\n===OUC===c1: address analysis Done ===\n");

  // calling vmprint() to print the current process's page table
  printf("\n===OUC===c1: vmprint() ===\n");
  if(vmprint() < 0){
    printf("vmprint failed\n");
    exit(1);
  }
  printf("\n===OUC===c1: vmprint() Done ===\n");
  exit(0);
}
