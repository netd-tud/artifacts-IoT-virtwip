#ifdef FEMTO_CONTAINER_USER_HELPER
#include <stdio.h>

#include "femtocontainer/femtocontainer.h"
#include "femto_contrib.h"
#include "ebpf/shared.h"

static uint32_t user_test_helper(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    (void)regs;
    printf("User test helper called\n");
    return 42;
}

f12r_call_t femto_container_user_helper(uint32_t num)
{
    switch (num) {
    case BPF_FUNC_USER_TEST_HELPER:
        return &user_test_helper;
    default:
        return NULL;
    }
}
#endif
