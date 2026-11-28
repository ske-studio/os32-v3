#ifndef KDEBUG_RECOVER_WIRE_H
#define KDEBUG_RECOVER_WIRE_H
/* Private module entry, deliberately outside the hwdev shared contract. */
struct recover;
int recover_restore_session(struct recover *r);
int recover_route_test_session(struct recover *r, u32 session);
#include "recover_contract.h"
#endif
