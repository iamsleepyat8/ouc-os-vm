#include "kernel/types.h"
#include "user/user.h"

static int
parse_hex(const char *s, uint64 *address)
{
  uint64 value = 0;

  if(s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
    s += 2;
  if(*s == '\0')
    return -1;

  for(; *s; s++){
    uint64 digit;
    if(*s >= '0' && *s <= '9')
      digit = *s - '0';
    else if(*s >= 'a' && *s <= 'f')
      digit = *s - 'a' + 10;
    else if(*s >= 'A' && *s <= 'F')
      digit = *s - 'A' + 10;
    else
      return -1;
    if(value > (~(uint64)0 >> 4))
      return -1;
    value = (value << 4) | digit;
  }

  *address = value;
  return 0;
}

int
main(int argc, char *argv[])
{
  uint64 va;
  if(argc != 2 || parse_hex(argv[1], &va) < 0){
    fprintf(2, "usage: uvmlookup <virtual_address>\n");
    exit(1);
  }

  printf("=== OUC uvmlookup ===\n");
  printf("query VA : 0x%lx\n", va);
  exit(vmlookup(va) < 0);
}
