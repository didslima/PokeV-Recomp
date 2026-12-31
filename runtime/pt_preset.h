#pragma once
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PT_PACK_UNKNOWN, PT_PACK_MISSING, PT_PACK_NESTED, PT_PACK_VERSION, PT_PACK_INCOMPLETE, PT_PACK_READY };
typedef struct {
    int pack;
    bool painted_maps, external, device_checked, capable, running, rr_active;
    PtOptions startup;
} PtStatus;

void pt_startup(void);
void pt_device_capabilities(bool capable);
void pt_device_status(bool running, bool rr_active);
const PtStatus *pt_status(bool rescan);
bool pt_restart_pending(void);

#ifdef __cplusplus
}
#endif
