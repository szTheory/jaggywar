/* Host stand-in for the upstream jaguar.h, found instead of it when the recorded
 * hello.c is compiled for the build machine. The program touches one register,
 * the background colour, which becomes a plain variable here. */
#ifndef JW_HOST_JAGUAR_H
#define JW_HOST_JAGUAR_H

#include <stdint.h>

static volatile uint16_t jw_host_bg;
#define BG jw_host_bg

#endif
