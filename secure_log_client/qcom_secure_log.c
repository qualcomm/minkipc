// SPDX-License-Identifier: GPL-2.0-only
/*
 * Qualcomm TZ diagnostic log userspace dumper
 *
 * Copyright (c) 2026 Qualcomm Innovation Center, Inc. All rights reserved.
 */

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define le32_to_cpu(x) (x)
#else
#define le32_to_cpu(x) __builtin_bswap32(x)
#endif

#define QCOM_SECURE_LOG_DEV	"/dev/secure_log"
#define QCOM_SECURE_LOG_SIZE	0x3000U

#define TZDBG_RING_OFF_OFFSET	28U
#define TZDBG_RING_LEN_OFFSET	32U
#define TZDBG_LOG_POS_V2_SIZE	8U

struct tzdbg_log_pos_v2 {
	uint32_t wrap;
	uint32_t offset;
};

static uint32_t load_le32(const void *ptr)
{
	uint32_t val;

	memcpy(&val, ptr, sizeof(val));
	return le32_to_cpu(val);
}

static void print_usage(const char *prog)
{
	fprintf(stderr,
		"usage: %s --logs [--device PATH] [--once] [--follow]\n",
		prog);
}

static int get_ring_info(const uint8_t *buf, size_t size,
			 uint32_t *ring_off, uint32_t *ring_len)
{
	uint32_t off, len;

	if (size < TZDBG_RING_LEN_OFFSET + sizeof(uint32_t))
		return -EINVAL;

	off = load_le32(buf + TZDBG_RING_OFF_OFFSET);
	len = load_le32(buf + TZDBG_RING_LEN_OFFSET);

	if (off < TZDBG_LOG_POS_V2_SIZE || off >= size || !len)
		return -EINVAL;

	if (len > size - off)
		return -EINVAL;

	*ring_off = off;
	*ring_len = len;

	return 0;
}

static void get_producer(const uint8_t *buf, uint32_t ring_off,
			 struct tzdbg_log_pos_v2 *pos)
{
	const uint8_t *posp = buf + ring_off - TZDBG_LOG_POS_V2_SIZE;

	pos->wrap = load_le32(posp);
	pos->offset = load_le32(posp + sizeof(uint32_t));
}

static int dump_log_v2(const uint8_t *buf, size_t size,
		       struct tzdbg_log_pos_v2 *start)
{
	struct tzdbg_log_pos_v2 prod;
	uint32_t ring_off, ring_len;
	uint32_t wrap_cnt;
	size_t len = 0;
	int ret;

	ret = get_ring_info(buf, size, &ring_off, &ring_len);
	if (ret)
		return ret;

	get_producer(buf, ring_off, &prod);
	if (prod.offset >= ring_len)
		return -EINVAL;

	if (start->offset >= ring_len) {
		start->wrap = prod.wrap;
		start->offset = prod.offset;
	}

	if (prod.wrap >= start->wrap)
		wrap_cnt = prod.wrap - start->wrap;
	else
		wrap_cnt = 2;

	if (wrap_cnt > 1) {
		fprintf(stderr, "qcom_secure_log: log data overwritten\n");
		start->wrap = prod.wrap - 1;
		start->offset = (prod.offset + 1) % ring_len;
	} else if (wrap_cnt == 1 && prod.offset > start->offset) {
		fprintf(stderr, "qcom_secure_log: log data overwritten\n");
		start->offset = (prod.offset + 1) % ring_len;
	}

	while (start->offset != prod.offset && len < size) {
		putchar(buf[ring_off + start->offset]);
		start->offset = (start->offset + 1) % ring_len;
		if (!start->offset)
			start->wrap++;
		len++;
	}

	if (len)
		fflush(stdout);

	return (int)len;
}

int main(int argc, char **argv)
{
	static const struct option opts[] = {
		{ "logs", no_argument, NULL, 'l' },
		{ "device", required_argument, NULL, 'd' },
		{ "follow", no_argument, NULL, 'f' },
		{ "once", no_argument, NULL, '1' },
		{ "help", no_argument, NULL, 'h' },
		{}
	};
	const char *dev = QCOM_SECURE_LOG_DEV;
	struct tzdbg_log_pos_v2 start = { 0 };
	bool dump_logs = false;
	bool follow = true;
	const struct timespec sleep_ts = {
		.tv_sec = 0,
		.tv_nsec = 50 * 1000 * 1000,
	};
	uint8_t *buf;
	int fd, opt;

	while ((opt = getopt_long(argc, argv, "ld:f1h", opts, NULL)) != -1) {
		switch (opt) {
		case 'l':
			dump_logs = true;
			break;
		case 'd':
			dev = optarg;
			break;
		case 'f':
			follow = true;
			break;
		case '1':
			follow = false;
			break;
		case 'h':
			print_usage(argv[0]);
			return 0;
		default:
			print_usage(argv[0]);
			return 1;
		}
	}

	if (!dump_logs) {
		print_usage(argv[0]);
		return 1;
	}

	fd = open(dev, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		perror(dev);
		return 1;
	}

	buf = mmap(NULL, QCOM_SECURE_LOG_SIZE, PROT_READ, MAP_SHARED, fd, 0);
	if (buf == MAP_FAILED) {
		perror("mmap");
		close(fd);
		return 1;
	}

	for (;;) {
		int ret;

		ret = dump_log_v2(buf, QCOM_SECURE_LOG_SIZE, &start);
		if (ret < 0) {
			fprintf(stderr, "qcom_secure_log: invalid TZ log buffer\n");
			break;
		}

		if (!follow)
			break;

		if (!ret)
			nanosleep(&sleep_ts, NULL);
	}

	munmap(buf, QCOM_SECURE_LOG_SIZE);
	close(fd);

	return 0;
}
