// Copyright (c) 2025, Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause

#ifndef GP_LOAD_TA_H
#define GP_LOAD_TA_H

#include "tee_client_api.h"

#define EXAMPLE_GP_APP_NAME "example_gpapp_ta32.mbn"
#define GP_SAMPLE_APP_NAME  "gpsample.mbn"
#define GP_SAMPLE2_APP_NAME "gpsample2.mbn"
#define GP_TEST_APP_NAME    "gptest.mbn"
#define GP_TEST2_APP_NAME   "gptest2.mbn"

enum gp_ta_id {
	GP_TA_TEST2,
	GP_TA_TEST,
	GP_TA_SAMPLE,
	GP_TA_EXAMPLE,
	GP_TA_SAMPLE2,
	GP_TA_COUNT,
};

struct gp_ta {
	const char *name;
	TEEC_UUID uuid;
};

extern const struct gp_ta ta_list[GP_TA_COUNT];

void unload_gp_tas(void);

/* A directory loads all TAs; a name/UUID image path loads only that TA. */
int preload_gp_tas(const char *pathname);

#endif /* GP_LOAD_TA_H */
