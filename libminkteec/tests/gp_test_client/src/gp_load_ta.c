// Copyright (c) 2025, Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "MinkCom.h"

#include "CAppLoader.h"
#include "IAppController.h"
#include "IAppLoader.h"
#include "IClientEnv.h"

#include "gp_load_ta.h"

#define TA_PATH_LEN 1024
#define UUID_FILENAME_LEN 48 /* Capacity for UUID, ".mbn", and NUL */

const struct gp_ta ta_list[GP_TA_COUNT] = {
	[GP_TA_TEST2] = {
		.name = GP_TEST2_APP_NAME,
		.uuid = { 0x23914957, 0xC174, 0x4EA6,
			  { 0x54, 0xD1, 0xDA, 0x82, 0x0F, 0x77, 0xB4, 0xB0 } },
	},
	[GP_TA_TEST] = {
		.name = GP_TEST_APP_NAME,
		.uuid = { 0xCAD10542, 0x34E4, 0x452D,
			  { 0x61, 0x56, 0xE9, 0x79, 0xAA, 0x6E, 0x61, 0xBC } },
	},
	[GP_TA_SAMPLE] = {
		.name = GP_SAMPLE_APP_NAME,
		.uuid = { 0x5AF8C3E6, 0xD9DF, 0x446E,
			  { 0x4F, 0xF2, 0xD4, 0xD5, 0x8E, 0x8C, 0xA4, 0x9B } },
	},
	[GP_TA_EXAMPLE] = {
		.name = EXAMPLE_GP_APP_NAME,
		.uuid = { 0x11111111, 0x1111, 0x1111,
			  { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11 } },
	},
	[GP_TA_SAMPLE2] = {
		.name = GP_SAMPLE2_APP_NAME,
		.uuid = { 0xC02CAC07, 0x2639, 0x4EF0,
			  { 0xBC, 0x12, 0xC4, 0xAF, 0x1F, 0xB3, 0xE2, 0x76 } },
	},
};

static Object appController[GP_TA_COUNT] = { Object_NULL };

static bool uuid_is_empty(const TEEC_UUID *uuid)
{
	size_t i;

	if (uuid->timeLow || uuid->timeMid || uuid->timeHiAndVersion)
		return false;

	for (i = 0; i < sizeof(uuid->clockSeqAndNode); i++) {
		if (uuid->clockSeqAndNode[i])
			return false;
	}

	return true;
}

static bool uuid_filename(const TEEC_UUID *uuid, char *filename)
{
	if (uuid_is_empty(uuid))
		return false;

	snprintf(filename, UUID_FILENAME_LEN,
		 "%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X.mbn",
		 (unsigned int)uuid->timeLow, (unsigned int)uuid->timeMid,
		 (unsigned int)uuid->timeHiAndVersion,
		 (unsigned int)uuid->clockSeqAndNode[0],
		 (unsigned int)uuid->clockSeqAndNode[1],
		 (unsigned int)uuid->clockSeqAndNode[2],
		 (unsigned int)uuid->clockSeqAndNode[3],
		 (unsigned int)uuid->clockSeqAndNode[4],
		 (unsigned int)uuid->clockSeqAndNode[5],
		 (unsigned int)uuid->clockSeqAndNode[6],
		 (unsigned int)uuid->clockSeqAndNode[7]);
	return true;
}

static size_t find_ta(const char *filename)
{
	char uuid_name[UUID_FILENAME_LEN] = { 0 };
	size_t i;

	for (i = 0; i < GP_TA_COUNT; i++) {
		if (!strcmp(filename, ta_list[i].name))
			return i;
		if (uuid_filename(&ta_list[i].uuid, uuid_name) &&
		    !strcasecmp(filename, uuid_name))
			return i;
	}

	return GP_TA_COUNT;
}

static size_t test_get_file_size(FILE *file)
{
	ssize_t size;

	if (fseek(file, 0, SEEK_END)) {
		printf("%s\n", strerror(errno));
		return 0;
	}

	size = ftell(file);
	if (size < 0) {
		printf("%s\n", strerror(errno));
		return 0;
	}

	if (fseek(file, 0, SEEK_SET)) {
		printf("%s\n", strerror(errno));
		return 0;
	}

	return size;
}

static int test_read_file(const char *filename, char **buffer, size_t *size)
{
	int ret = -1;
	FILE *file;
	char *file_buf;
	size_t file_size;

	file = fopen(filename, "r");
	if (!file) {
		printf("%s\n", strerror(errno));
		return -errno;
	}

	file_size = test_get_file_size(file);
	if (!file_size)
		goto out;

	file_buf = malloc(file_size);
	if (!file_buf) {
		printf("malloc,\n");
		goto out;
	}

	printf("File %s, size: %zu Bytes.\n", filename, file_size);

	if (fread(file_buf, 1, file_size, file) != file_size) {
		printf("fread.\n");
		free(file_buf);
		goto out;
	}

	*buffer = file_buf;
	*size = file_size;

	ret = 0;
out:
	fclose(file);

	return ret;
}

static int test_read_ta(const char *filename, size_t i,
			char **buffer, size_t *size)
{
	char uuid_name[UUID_FILENAME_LEN] = { 0 };
	char alternate[TA_PATH_LEN] = { 0 };
	const char *base;
	const char *fallback;
	size_t directory_len;
	int length;
	int ret;

	ret = test_read_file(filename, buffer, size);
	if (ret != -ENOENT)
		return ret;

	base = strrchr(filename, '/');
	base = base ? base + 1 : filename;
	directory_len = (size_t)(base - filename);
	if (!strcmp(base, ta_list[i].name)) {
		if (!uuid_filename(&ta_list[i].uuid, uuid_name))
			return ret;
		fallback = uuid_name;
	} else {
		fallback = ta_list[i].name;
	}

	length = snprintf(alternate, sizeof(alternate), "%.*s%s",
			  (int)directory_len, filename, fallback);
	if (length < 0 || (size_t)length >= sizeof(alternate))
		return -ENAMETOOLONG;

	return test_read_file(alternate, buffer, size);
}

static int load_ta(const char *filename, size_t i)
{
	int ret = 0;
	Object rootEnv = Object_NULL;
	Object clientEnv = Object_NULL;
	Object appLoader = Object_NULL;
	char *buffer;
	size_t size;

	ret = MinkCom_getRootEnvObject(&rootEnv);
	if (ret)
		goto exit;
	ret = MinkCom_getClientEnvObject(rootEnv, &clientEnv);
	if (ret)
		goto exit;
	ret = IClientEnv_open(clientEnv, CAppLoader_UID, &appLoader);
	if (ret)
		goto exit;

	/* Both filename styles use the same explicit TA loading operation. */
	ret = test_read_ta(filename, i, &buffer, &size);
	if (ret)
		goto exit;

	ret = IAppLoader_loadFromBuffer(appLoader, (uint8_t *)buffer, size,
					&appController[i]);
	if (!ret)
		printf("TA load succeeded: %s (%zu bytes)\n", ta_list[i].name, size);

	free(buffer);
exit:
	Object_ASSIGN_NULL(appLoader);
	Object_ASSIGN_NULL(rootEnv);
	Object_ASSIGN_NULL(clientEnv);

	return ret;
}

void unload_gp_tas(void)
{
	size_t i = 0;

	for (; i < GP_TA_COUNT; i++) {
		if (!Object_isNull(appController[i])) {
			/* Unload the GP TA */
			IAppController_unload(appController[i]);
			Object_release(appController[i]);
		}
	}
}

int preload_gp_tas(const char *pathname)
{
	int ret = 0;
	size_t i = 0;
	char filename[1024] = { 0 };
	char uuid_name[UUID_FILENAME_LEN] = { 0 };
	struct stat info;
	const char *base;
	const char *directory;
	const char *image_name;
	size_t first = 0;
	size_t end = GP_TA_COUNT;
	size_t base_len;
	size_t dir_len;
	size_t selected;
	bool uuid_first = false;
	bool has_suffix;
	int length;
	int error;

	if (!pathname || !pathname[0])
		return -EINVAL;

	ret = stat(pathname, &info);
	if (ret && errno != ENOENT) {
		error = errno;
		printf("Cannot inspect %s: %s\n", pathname, strerror(error));
		return -error;
	}

	if (!ret && S_ISDIR(info.st_mode)) {
		directory = pathname;
		dir_len = strlen(pathname);
		if (dir_len >= sizeof(filename))
			return -ENAMETOOLONG;
	} else {
		base = strrchr(pathname, '/');
		if (base) {
			directory = pathname;
			dir_len = (size_t)(base - pathname);
			if (!dir_len)
				dir_len = 1;
			base++;
		} else {
			directory = ".";
			dir_len = 1;
			base = pathname;
		}
		if (dir_len >= sizeof(filename))
			return -ENAMETOOLONG;

		base_len = strlen(base);
		if (!base_len)
			return -ENOENT;
		has_suffix = base_len >= 4 &&
			     !strcmp(base + base_len - 4, ".mbn");
		length = snprintf(filename, sizeof(filename), "%s%s", base,
				  has_suffix ? "" : ".mbn");
		if (length < 0 || (size_t)length >= sizeof(filename))
			return -ENAMETOOLONG;

		selected = find_ta(filename);
		if (selected == GP_TA_COUNT) {
			printf("Unknown TA name or UUID: %s\n", base);
			return -ENOENT;
		}
		uuid_first = strcmp(filename, ta_list[selected].name) != 0;
		first = selected;
		end = first + 1;
	}

	while (dir_len > 1 && directory[dir_len - 1] == '/')
		dir_len--;

	for (i = first; i < end; i++) {
		image_name = ta_list[i].name;

		if (uuid_first) {
			if (!uuid_filename(&ta_list[i].uuid, uuid_name))
				return -EINVAL;
			image_name = uuid_name;
		}

		memset(filename, 0, sizeof(filename));
		length = snprintf(filename, sizeof(filename), "%.*s%s%s",
				  (int)dir_len, directory,
				  directory[dir_len - 1] == '/' ? "" : "/",
				  image_name);
		if (length < 0 || (size_t)length >= sizeof(filename))
			ret = -ENAMETOOLONG;
		else
			ret = load_ta(filename, i);
		if (ret) {
			printf("TA load failed: %s (ret=%d)\n", ta_list[i].name, ret);
			unload_gp_tas();
			return ret;
		}
	}

	return ret;
}
