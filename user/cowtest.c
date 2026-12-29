#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
fail(char *message)
{
  printf("COW TEST FAILED: %s\n", message);
  exit(1);
}

int
main(void)
{
  char *page = sbrk(4096);
  if(page == (char*)SBRK_ERROR)
    fail("sbrk");
  page[0] = 7;

  int pid = fork();
  if(pid < 0)
    fail("fork");
  if(pid == 0){
    page[0] = 9;
    if(page[0] != 9)
      fail("child write");
    exit(0);
  }

  int status;
  wait(&status);
  if(status != 0 || page[0] != 7)
    fail("parent isolation");

  int pipefd[2];
  if(pipe(pipefd) < 0)
    fail("pipe");
  pid = fork();
  if(pid < 0)
    fail("second fork");
  if(pid == 0){
    close(pipefd[1]);
    if(read(pipefd[0], page, 1) != 1 || page[0] != 42)
      fail("copyout COW");
    exit(0);
  }

  close(pipefd[0]);
  char value = 42;
  if(write(pipefd[1], &value, 1) != 1)
    fail("pipe write");
  wait(&status);
  if(status != 0 || page[0] != 7)
    fail("copyout isolation");

  page = sbrklazy(4096);
  if(page == (char*)SBRK_ERROR)
    fail("sbrklazy");
  pid = fork();
  if(pid < 0)
    fail("lazy fork");
  if(pid == 0){
    page[0] = 55;
    exit(0);
  }
  wait(&status);
  if(status != 0)
    fail("lazy child");

  printf("===OUC=== C3: COW TEST PASSED ===\n");
  exit(0);
}
