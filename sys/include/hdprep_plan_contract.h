#ifndef HDPREP_PLAN_CONTRACT_H
#define HDPREP_PLAN_CONTRACT_H

#include "platform_install_layout.h"

/* 書く範囲を決める。g は hdprep_check_geom を通っていること。 */
int hdprep_plan(const HdprepGeom *g, unsigned long mb, HdprepPlan *out);

#endif
