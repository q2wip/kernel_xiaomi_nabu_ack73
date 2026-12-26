/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_INPUT_NT36523_PANEL_H
#define _LINUX_INPUT_NT36523_PANEL_H

#include <linux/types.h>

typedef void (*nt36523_powerdown_cb_t)(void);

void nt36523_panel_doubleclick_enable(bool enable);
void nt36523_panel_set_powerdown_callback(nt36523_powerdown_cb_t cb);

#endif /* _LINUX_INPUT_NT36523_PANEL_H */
