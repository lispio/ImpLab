/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Memory budget probe (build only), see budget_probe.c.
 */

#ifndef IMPLAB_NEXUS_BUDGET_PROBE_H_
#define IMPLAB_NEXUS_BUDGET_PROBE_H_

#if defined(CONFIG_IMPLAB_BUDGET_PROBE)
void budget_probe(void);
#else
static inline void budget_probe(void)
{
}
#endif

#endif /* IMPLAB_NEXUS_BUDGET_PROBE_H_ */
