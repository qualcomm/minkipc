// Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
// SPDX-License-Identifier: BSD-3-Clause

#ifndef _FSP_INTERNAL_H_
#define _FSP_INTERNAL_H_

#include <stddef.h>
#include <stdio.h>

#include "object.h"

#define LOG_INFO(fmt, ...) printf(fmt, ##__VA_ARGS__)

#define LOG_ERR(fmt, ...)                                                     \
	fprintf(stderr, "FSP_CLIENT ERROR [%s:%d]: " fmt, __func__, __LINE__, \
		##__VA_ARGS__)

/* Command IDs accepted on the CLI (-c / --cmd_id). */
enum fsp_cmd {
	FSP_GET_PUBLIC_KEY = 1,
	FSP_PROVISION_KEY = 2,
};

/* Buffer shared with QTEE via a MinkCom memory object. */
struct fsp_buf {
	void *cpu_va;
	size_t size;
	Object memory_obj;
};

#endif /* _FSP_INTERNAL_H_ */
