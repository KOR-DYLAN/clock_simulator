// SPDX-License-Identifier: BSD-3-Clause
/*
 * Register blocks without a protection: every processor can change them.
 *
 * A chip that protects some of its blocks has a ckc_access.c of its own, which takes the place of
 * this file.
 */

#include "ckc_access.h"

int ckc_access_open(uint32_t block_id)
{
    (void)block_id;

    return 0;
}
