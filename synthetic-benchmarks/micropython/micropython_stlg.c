#ifdef LOG_INTERNALS
#include "micropython_stlg.h"

static const char* stages_mp[] = {
  "load_start",
  "load_end",
  "parsing_start",
  "parsing_end",
  "compiling_start",
  "compiling_end",
};

static ztimer_now_t timestamps[sizeof(stages_mp)/sizeof(char *)];

static stlg_state_t state;

void mp_init_stlg(void)
{
    stlg_init(&state, ZTIMER_USEC, stages_mp, timestamps, sizeof(stages_mp)/sizeof(char *));
}

void mp_record_stage(char *stage)
{
    stlg_record_stage(&state, stage);
}

void mp_print_stages(void)
{
    stlg_as_csv(&state);
}
#endif

