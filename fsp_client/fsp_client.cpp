// Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
// SPDX-License-Identifier: BSD-3-Clause

/*
 * fsp_client — Factory Safe Provisioning (FSP) client
 *
 * Loads the fspapp Trusted Application into QTEE and invokes its IFSPApp
 * interface to read a device's public key or provision a key from a keybox.
 */

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "CAppLoader.h"
#include "CFSPApp.h"
#include "IAppController.h"
#include "IAppLoader.h"
#include "IClientEnv.h"
#include "IFSPApp.h"
#include "MinkCom.h"
#include "fsp_internal.h"
#include "object.h"

using namespace std;

/* TA_DIR is set by the top-level CMakeLists.txt. */
#define DT_COMPATIBLE_PATH "/sys/firmware/devicetree/base/compatible"

#define MAX_TA_IMAGE_SIZE (32u << 20)
#define MAX_KEYBOX_SIZE (1u << 20)
#define MAX_APP_NAME_LEN 64
#define MAX_PUBLIC_KEY_SIZE 64

static void fsp_client_help_usage(void)
{
	LOG_INFO(
		"Usage: fsp_client -a <app_name> -c <cmd_id> -d <feature_id> [OPTIONS]\n\n"
		"Options:\n"
		"  -a, --app_name <name>     Name of the secure app\n"
		"  -c, --cmd_id <id>         Command ID:\n"
		"                              1 - get_public_key\n"
		"                              2 - provision_key\n"
		"  -d, --feature_id <id>     Feature ID of the key\n"
		"  -f, --file <path>         Keybox file (required for provision_key)\n"
		"  -e, --encrypted <0|1>     Keybox encryption status (0=clear, 1=encrypted,\n"
		"                            default 1)\n"
		"  -h, --help                Show this help message\n");
}

/* Parse an unsigned 32-bit number, rejecting empty, signed and trailing-garbage input. */
static int parse_u32(const char *str, uint32_t *val)
{
	unsigned long v;
	char *end;

	if (!isdigit((unsigned char)str[0]))
		return -1;

	errno = 0;
	v = strtoul(str, &end, 0);
	if (errno || *end != '\0' || v > UINT32_MAX)
		return -1;

	*val = (uint32_t)v;
	return 0;
}

/* The app name becomes part of a file path, so keep it to a plain file name. */
static bool is_valid_app_name(const char *name)
{
	size_t len = strlen(name);

	if (len == 0 || len > MAX_APP_NAME_LEN || name[0] == '.')
		return false;

	for (size_t i = 0; i < len; i++) {
		if (!isalnum((unsigned char)name[i]) && name[i] != '_' &&
		    name[i] != '-' && name[i] != '.')
			return false;
	}

	return true;
}

/* Feature IDs for which the TA accepts a provisioned key. */
static bool is_valid_provision_feature_id(uint32_t feature_id)
{
	return feature_id == UIE_KEY_0_FEATURE_ID ||
	       feature_id == UIE_KEY_1_FEATURE_ID;
}

/*
 * Read a whole regular file of at most max_size bytes into vec. On failure
 * returns -1 with errno set, so callers can tell a missing file apart.
 */
static int read_file(const string &path, size_t max_size, vector<uint8_t> &vec)
{
	struct stat st;
	size_t done = 0;
	int err = 0;
	int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);

	if (fd < 0)
		return -1;

	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
	    (uint64_t)st.st_size > max_size) {
		close(fd);
		errno = EINVAL;
		return -1;
	}

	vec.resize((size_t)st.st_size);
	while (done < vec.size()) {
		ssize_t n = read(fd, vec.data() + done, vec.size() - done);

		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0) {
			err = errno;
			break;
		}
		if (n == 0) {
			/* File shrank while reading. */
			err = EIO;
			break;
		}
		done += (size_t)n;
	}

	close(fd);
	if (err) {
		errno = err;
		return -1;
	}

	return 0;
}

/*
 * Return the device names from the device tree "compatible" property, most
 * specific first, with the vendor prefix stripped (e.g. "qcom,sa8775p" ->
 * "sa8775p"). TAs are installed under <TA_DIR>/<device name>/.
 */
static vector<string> get_device_names(void)
{
	vector<string> names;
	ifstream file(DT_COMPATIBLE_PATH, ios::binary);
	string raw((istreambuf_iterator<char>(file)),
		   istreambuf_iterator<char>());
	size_t start = 0;

	while (start < raw.size()) {
		size_t end = raw.find('\0', start);
		string entry;

		if (end == string::npos)
			end = raw.size();

		entry = raw.substr(start, end - start);
		if (entry.find(',') != string::npos)
			entry = entry.substr(entry.find(',') + 1);
		if (!entry.empty() && entry[0] != '.' &&
		    entry.find('/') == string::npos)
			names.push_back(entry);

		start = end + 1;
	}

	return names;
}

/* Read "<TA_DIR>/<device name>/<app_name>.mbn" for the running device into elf. */
static int read_trusted_app(const char *app_name, vector<uint8_t> &elf)
{
	for (const string &name : get_device_names()) {
		string path =
			string(TA_PATH) + "/" + name + "/" + app_name + ".mbn";

		if (read_file(path, MAX_TA_IMAGE_SIZE, elf) == 0) {
			LOG_INFO("Loading %s\n", path.c_str());
			return 0;
		}

		if (errno != ENOENT) {
			LOG_ERR("failed to read %s: %s\n", path.c_str(),
				strerror(errno));
			return -1;
		}
	}

	LOG_ERR("%s.mbn not found under %s for this device\n", app_name,
		TA_PATH);
	return -1;
}

/*
 * Push the TA image to QTEE and fetch its IFSPApp object. On success the
 * caller owns app_controller and fsp_ta; on failure nothing is left loaded.
 */
static int load_trusted_app(Object root, const char *app_name,
			    Object *app_controller, Object *fsp_ta)
{
	int ret = -1;
	int32_t rv;
	Object client_env = Object_NULL;
	Object app_loader = Object_NULL;
	Object controller = Object_NULL;
	Object ta = Object_NULL;
	vector<uint8_t> elf;

	if (read_trusted_app(app_name, elf))
		return -1;

	rv = MinkCom_getClientEnvObject(root, &client_env);
	if (Object_isERROR(rv)) {
		LOG_ERR("MinkCom_getClientEnvObject failed: %d\n", rv);
		return -1;
	}

	rv = IClientEnv_open(client_env, CAppLoader_UID, &app_loader);
	if (Object_isERROR(rv)) {
		LOG_ERR("IClientEnv_open(CAppLoader_UID) failed: %d\n", rv);
		goto out;
	}

	rv = IAppLoader_loadFromBuffer(app_loader, elf.data(), elf.size(),
				       &controller);
	if (Object_isERROR(rv)) {
		LOG_ERR("IAppLoader_loadFromBuffer failed: %d\n", rv);
		goto out;
	}

	rv = IAppController_getAppObject(controller, &ta);
	if (Object_isERROR(rv)) {
		LOG_ERR("IAppController_getAppObject failed: %d\n", rv);
		IAppController_unload(controller);
		goto out;
	}

	*app_controller = controller;
	*fsp_ta = ta;
	controller = Object_NULL;
	ta = Object_NULL;
	ret = 0;

out:
	Object_ASSIGN_NULL(ta);
	Object_ASSIGN_NULL(controller);
	Object_ASSIGN_NULL(app_loader);
	Object_ASSIGN_NULL(client_env);
	return ret;
}

static void unload_trusted_app(Object *app_controller, Object *fsp_ta)
{
	int32_t rv;

	Object_ASSIGN_NULL(*fsp_ta);

	if (!Object_isNull(*app_controller)) {
		rv = IAppController_unload(*app_controller);
		if (Object_isERROR(rv))
			LOG_ERR("IAppController_unload failed: %d\n", rv);
		Object_ASSIGN_NULL(*app_controller);
	}
}

static int allocate_buffer(struct fsp_buf &buf, Object root, size_t size)
{
	int32_t rv;

	rv = MinkCom_getMemoryObject(root, size, &buf.memory_obj);
	if (Object_isERROR(rv)) {
		LOG_ERR("MinkCom_getMemoryObject failed: %d\n", rv);
		return -1;
	}

	rv = MinkCom_getMemoryObjectInfo(buf.memory_obj, &buf.cpu_va,
					 &buf.size);
	if (Object_isERROR(rv)) {
		LOG_ERR("MinkCom_getMemoryObjectInfo failed: %d\n", rv);
		Object_ASSIGN_NULL(buf.memory_obj);
		return -1;
	}

	if (buf.size < size) {
		LOG_ERR("memory object too small: %zu < %zu\n", buf.size, size);
		Object_ASSIGN_NULL(buf.memory_obj);
		return -1;
	}

	return 0;
}

/* Scrub the buffer before releasing it, it can hold key material. */
static void deallocate_buffer(struct fsp_buf &buf)
{
	if (buf.cpu_va)
		explicit_bzero(buf.cpu_va, buf.size);

	Object_ASSIGN_NULL(buf.memory_obj);
	buf.cpu_va = nullptr;
}

static int get_public_key(const char *app_name, uint32_t feature_id)
{
	int ret = -1;
	int32_t rv;
	Object root = Object_NULL;
	Object app_controller = Object_NULL;
	Object fsp_ta = Object_NULL;
	uint8_t pub_key[MAX_PUBLIC_KEY_SIZE] = { 0 };
	size_t pub_key_len = 0;

	rv = MinkCom_getRootEnvObject(&root);
	if (Object_isERROR(rv)) {
		LOG_ERR("MinkCom_getRootEnvObject failed: %d\n", rv);
		return -1;
	}

	if (load_trusted_app(root, app_name, &app_controller, &fsp_ta))
		goto out;

	rv = IFSPApp_get_public_key(fsp_ta, feature_id, pub_key,
				    sizeof(pub_key), &pub_key_len);
	if (Object_isERROR(rv)) {
		LOG_ERR("IFSPApp_get_public_key failed: %d\n", rv);
		goto out;
	}

	if (pub_key_len > sizeof(pub_key)) {
		LOG_ERR("invalid public key length: %zu\n", pub_key_len);
		goto out;
	}

	LOG_INFO("ECC Public Key for %s TA: ", app_name);
	for (size_t i = 0; i < pub_key_len; i++)
		LOG_INFO("%02x", pub_key[i]);
	LOG_INFO("\n");
	ret = 0;

out:
	unload_trusted_app(&app_controller, &fsp_ta);
	Object_ASSIGN_NULL(root);
	return ret;
}

static int provision_key(const char *app_name, uint32_t feature_id,
			 const string &in_file, uint32_t is_encrypted)
{
	int ret = -1;
	int32_t rv;
	Object root = Object_NULL;
	Object app_controller = Object_NULL;
	Object fsp_ta = Object_NULL;
	vector<uint8_t> keybox;
	struct fsp_buf in_buf = {};

	if (!is_valid_provision_feature_id(feature_id)) {
		LOG_ERR("invalid feature_id %u for provision_key\n",
			feature_id);
		return -1;
	}

	if (in_file.empty()) {
		LOG_ERR("no keybox file provided, use -f <file>\n");
		return -1;
	}

	if (read_file(in_file, MAX_KEYBOX_SIZE, keybox)) {
		LOG_ERR("failed to read keybox %s: %s\n", in_file.c_str(),
			strerror(errno));
		return -1;
	}

	rv = MinkCom_getRootEnvObject(&root);
	if (Object_isERROR(rv)) {
		LOG_ERR("MinkCom_getRootEnvObject failed: %d\n", rv);
		goto out;
	}

	if (load_trusted_app(root, app_name, &app_controller, &fsp_ta))
		goto out;

	if (allocate_buffer(in_buf, root, keybox.size()))
		goto out;

	memcpy(in_buf.cpu_va, keybox.data(), keybox.size());

	rv = IFSPApp_decrypt_and_provision_key(fsp_ta, feature_id,
					       in_buf.memory_obj,
					       (uint32_t)keybox.size(),
					       is_encrypted);
	if (Object_isERROR(rv)) {
		LOG_ERR("IFSPApp_decrypt_and_provision_key failed: %d\n", rv);
		goto out;
	}

	LOG_INFO("Key provisioned successfully!\n");
	ret = 0;

out:
	deallocate_buffer(in_buf);
	explicit_bzero(keybox.data(), keybox.size());
	unload_trusted_app(&app_controller, &fsp_ta);
	Object_ASSIGN_NULL(root);
	return ret;
}

int main(int argc, char *argv[])
{
	int ret;
	int opt;
	uint32_t cmd_id = 0;
	uint32_t feature_id = 0;
	uint32_t is_encrypted = 1;
	const char *app_name = nullptr;
	string in_file;

	static struct option long_options[] = {
		{ "help", no_argument, 0, 'h' },
		{ "app_name", required_argument, 0, 'a' },
		{ "cmd_id", required_argument, 0, 'c' },
		{ "file", required_argument, 0, 'f' },
		{ "encrypted", required_argument, 0, 'e' },
		{ "feature_id", required_argument, 0, 'd' },
		{ 0, 0, 0, 0 },
	};

	while ((opt = getopt_long(argc, argv, "ha:c:f:e:d:", long_options,
				  nullptr)) != -1) {
		switch (opt) {
		case 'h':
			fsp_client_help_usage();
			return 0;
		case 'a':
			app_name = optarg;
			break;
		case 'c':
			if (parse_u32(optarg, &cmd_id)) {
				LOG_ERR("invalid cmd_id '%s'\n", optarg);
				return -1;
			}
			break;
		case 'f':
			in_file = optarg;
			break;
		case 'e':
			if (parse_u32(optarg, &is_encrypted) ||
			    is_encrypted > 1) {
				LOG_ERR("invalid encrypted value '%s', expected 0 or 1\n",
					optarg);
				return -1;
			}
			break;
		case 'd':
			if (parse_u32(optarg, &feature_id) || feature_id == 0) {
				LOG_ERR("invalid feature_id '%s'\n", optarg);
				return -1;
			}
			break;
		default:
			fsp_client_help_usage();
			return -1;
		}
	}

	if (optind < argc) {
		LOG_ERR("unexpected argument '%s'\n", argv[optind]);
		fsp_client_help_usage();
		return -1;
	}

	if (app_name == nullptr || !is_valid_app_name(app_name)) {
		LOG_ERR("a valid app name is required, use -a <app_name>\n");
		fsp_client_help_usage();
		return -1;
	}

	if (cmd_id != FSP_GET_PUBLIC_KEY && cmd_id != FSP_PROVISION_KEY) {
		LOG_ERR("a valid cmd_id is required, use -c <cmd_id>\n");
		fsp_client_help_usage();
		return -1;
	}

	if (feature_id == 0) {
		LOG_ERR("a feature_id is required, use -d <feature_id>\n");
		fsp_client_help_usage();
		return -1;
	}

	if (cmd_id == FSP_GET_PUBLIC_KEY)
		ret = get_public_key(app_name, feature_id);
	else
		ret = provision_key(app_name, feature_id, in_file,
				    is_encrypted);

	return ret ? -1 : 0;
}
