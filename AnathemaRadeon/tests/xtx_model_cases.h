/* SPDX-License-Identifier: MIT */
#pragma once
enum xtx_model_case {
	MODEL_NONE, STALL0, STALL1, START_BOTH, LATE_BASE, LATE_RPTR, LATE_WPTR, LATE_ROUTE
};
extern enum xtx_model_case discovery_model;
