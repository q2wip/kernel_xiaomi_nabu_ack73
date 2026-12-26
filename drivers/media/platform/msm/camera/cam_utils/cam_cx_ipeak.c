// SPDX-License-Identifier: GPL-2.0-only
/* Stubbed cx_ipeak voting for ACK 7.3 (soc/qcom/cx_ipeak.h absent in mainline) */

#include "cam_cx_ipeak.h"
#include "cam_debug_util.h"

int cam_cx_ipeak_register_cx_ipeak(struct cam_hw_soc_info *soc_info)
{
	if (soc_info)
		soc_info->cam_cx_ipeak_enable = false;
	return 0;
}

int cam_cx_ipeak_update_vote_cx_ipeak(struct cam_hw_soc_info *soc_info,
	int32_t apply_level)
{
	return 0;
}

int cam_cx_ipeak_unvote_cx_ipeak(struct cam_hw_soc_info *soc_info)
{
	return 0;
}
