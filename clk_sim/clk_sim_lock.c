// SPDX-License-Identifier: BSD-3-Clause
/* In a file of its own to keep windows.h away from the driver headers. */

#include "clk_sim_lock.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static SRWLOCK g_lock = SRWLOCK_INIT;

void clk_sim_lock(void)
{
    AcquireSRWLockExclusive(&g_lock);
}
void clk_sim_unlock(void)
{
    ReleaseSRWLockExclusive(&g_lock);
}
#else
#include <pthread.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

void clk_sim_lock(void)
{
    pthread_mutex_lock(&g_lock);
}
void clk_sim_unlock(void)
{
    pthread_mutex_unlock(&g_lock);
}
#endif
