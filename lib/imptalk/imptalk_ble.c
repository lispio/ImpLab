/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The ImpTalk entry of a BLE advertisement (include/implab/imptalk_ble.h): the service UUID, then the messages,
 * each after one byte of its length. The same for the node and the nexus.
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <implab/imptalk_ble.h>

static const uint8_t service[IMPLAB_IMPTALK_BLE_UUID_LEN] = {IMPLAB_IMPTALK_BLE_SERVICE_VAL};

int implab_imptalk_ble_add(uint8_t *data, size_t size, size_t *used, const uint8_t *msg, size_t len)
{
	if (data == NULL || used == NULL || msg == NULL || len == 0 || len > UINT8_MAX) {
		return -EINVAL;
	}
	size_t at = *used == 0 ? IMPLAB_IMPTALK_BLE_UUID_LEN : *used;

	if (at + 1 + len > size) {
		return -ENOSPC;
	}
	if (*used == 0) {
		memcpy(data, service, sizeof(service));
	}
	data[at] = (uint8_t)len;
	memcpy(&data[at + 1], msg, len);
	*used = at + 1 + len;
	return 0;
}

int implab_imptalk_ble_next(const uint8_t *data, size_t size, size_t *pos, const uint8_t **msg, size_t *len)
{
	if (*pos == 0) {
		if (size < sizeof(service) || memcmp(data, service, sizeof(service)) != 0) {
			return -ENOENT;
		}
		*pos = sizeof(service);
	}
	if (*pos >= size) {
		return 0;
	}
	size_t n = data[*pos];

	if (n == 0 || *pos + 1 + n > size) {
		return -EINVAL;
	}
	*msg = &data[*pos + 1];
	*len = n;
	*pos += 1 + n;
	return 1;
}
