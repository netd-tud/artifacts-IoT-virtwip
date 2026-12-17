#ifndef LOG_INTERNALS
#  define LOG_STAGE(x)
#  define LOG_STAGE_INIT()
#  define LOG_STAGE_PRINT()
#else
#include "ztimer.h"
#include "stage_logger.h"

void mp_init_stlg(void);
void mp_record_stage(char *stage);
void mp_print_stages(void);

#define LOG_STAGE_INIT() mp_init_stlg()

#define LOG_STAGE(stg) mp_record_stage(#stg)

#define LOG_STAGE_PRINT() mp_print_stages()
#endif
