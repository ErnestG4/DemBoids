// SPDX-License-Identifier: AGPL-3.0-or-later
#include <stdio.h>
#include "same_sound.h"
extern const dem_event EVENTS[];
static int16_t pool[40000];
int main(void)
{
    for (unsigned c = 0; c < SAME_N; c++)
        printf("%08x\n", same_sound(&EVENTS[SAME_CASES[c].event], pool, SAME_CASES[c].mode, SAME_CASES[c].pitch, SAME_CASES[c].hold, 800));
    return 0;
}
