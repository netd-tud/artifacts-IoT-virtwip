#include <stdint.h>
#include "helpers.h"

typedef struct {
  int member;
} data;

int benchmark(void *heap)
{
  memarray_t mem;
  data *d;
  bpf_memarray_init(&mem, heap, sizeof(data), 10);
  d = (data *) bpf_memarray_alloc(&mem);
  d->member = 1337;
  bpf_print_debug((unsigned int) &d->member);
  bpf_print_debug(d->member);
  bpf_memarray_free(&mem, (void *) d);

  d = (data *) bpf_memarray_alloc(&mem);
  bpf_print_debug((unsigned int) &d->member);
  bpf_print_debug(d->member);
  d->member = 1337;
  bpf_memarray_free(&mem, (void *) d);

  d = (data *) bpf_memarray_calloc(&mem);
  bpf_print_debug((unsigned int) &d->member);
  bpf_print_debug(d->member);
  bpf_memarray_free(&mem, (void *) d);
  
  return 0;
}

