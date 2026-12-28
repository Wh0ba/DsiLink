// SPDX-License-Identifier: MIT
#ifndef DSILINK_POWER_PROTOCOL_H
#define DSILINK_POWER_PROTOCOL_H
// Both app cores own USER_01. No I/O or cleanup in IRQ callbacks.
#define DSILINK_POWER_CHANNEL FIFO_USER_01
#define DSILINK_POWER_OFF 0x44534c01u
#define DSILINK_POWER_EXIT 0x44534c02u
#endif
