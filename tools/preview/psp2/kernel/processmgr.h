#pragma once
#include <stdlib.h>
unsigned long long sceKernelGetProcessTimeWide(void);
#define sceKernelExitProcess(x) exit(x)
