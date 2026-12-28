#ifndef INPUT_HAL_IN2_EXPORT_H
#define INPUT_HAL_IN2_EXPORT_H

#include "in2_int.h"
#include "os32_in2.h"

#ifndef IN2_PUBLIC_EXCLUSIVE
#define IN2_PUBLIC_EXCLUSIVE 1
#endif

int input_src_enumerate(u32 index, IN2_DevInfo *out);
void in2_export(const InputEvent *event, u16 seq, IN2_Event *out);

#endif
