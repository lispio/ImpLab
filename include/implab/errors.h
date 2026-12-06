/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Result and error codes of Imp Lab: one code for one result everywhere (screen, log, events, card,
 * ImpTalk, the server), written as a letter + 4 digits (doc/architecture.en.md, "Error and command codes"):
 *
 *   E 1 101                                           S 0 000
 *     │  └── the error within the area (101)            │  └── the kind of success (000 = done)
 *     └───── the area (1 = sensor)                      └───── area 0 = success
 *
 *   areas: 0 success (letter S), errors (letter E): 1 sensor, 2 node, 3 link node <-> nexus (ImpTalk),
 *          4 nexus, 5 link nexus <-> server (ImpSync), 6 nexus <-> local network and user, 7-8 reserved,
 *          9 extensions from outside the project
 *
 * The first of the 3 digits is the kind (of cause, or of success), x00 = general. Messages carry only the
 * number (uint16): 0 = S0000 = done / no error; the letter follows from it (IMPLAB_CODE_FMT). A code this
 * firmware does not know gets the text of its kind or area (implab_error_text()). In a success S0Kxx the kind K
 * is the area it is about, as for errors: S02xx node, S03xx link node <-> nexus, ...; S08xx own successes of a
 * node type, S09xx security. They are given when they are needed (e.g. the steps of an update).
 *
 * The golden rule: kind 9 always and only means security, in every area, on the nexus and the nodes, for errors
 * and suspicious behaviour (Ex9xx: a wrong PIN, a lockout, a bad signature, a replayed message, a command not
 * allowed) and for successes (S09xx, e.g. a PIN changed), also in the own codes of a node type and in extensions.
 * Recognised from the number alone (implab_error_is_security()), also when the code is unknown. Kinds 1-8 never
 * mean security.
 *
 * The code is what matters and is always shown in full, first. The text is only a short hint: at most
 * IMPLAB_ERROR_TEXT_MAX characters, ASCII, no data of a device; where room is short it may be
 * cut. The weight, the causes and what to do are in the specification under the same code (doc/codes.en.md,
 * checked against this file by scripts/check-codes.py).
 */

#ifndef IMPLAB_ERRORS_H_
#define IMPLAB_ERRORS_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Longest text of a code (characters); a new text must fit (tests/lib/nodes checks it). */
#define IMPLAB_ERROR_TEXT_MAX 48

/**
 * Write a code with its letter: printf("node 1: " IMPLAB_CODE_FMT, IMPLAB_CODE_ARG(code)) gives "S0000" or
 * "E3402". Always this, never "E%d" by hand, so success and errors cannot be mixed up.
 */
#define IMPLAB_CODE_FMT       "%c%04u"
#define IMPLAB_CODE_ARG(code) ((int32_t)(code) >= 0 && (int32_t)(code) < 1000 ? 'S' : 'E'), (unsigned int)(code)

enum implab_error {
	/* 0: success (S). */
	IMPLAB_SUCCESS = 0,        /**< S0000: done */
	IMPLAB_ERROR_NONE = 0,     /**< the same: no error (a sensor, a joining) */
	/* 02: node, 03: link node <-> nexus (the kind is the area, as for errors). */
	IMPLAB_SUCCESS_NODE_STARTED = 201,  /**< S0201: a node started (an ordinary start; the reason with it) */
	IMPLAB_SUCCESS_LINK_REPORT = 301,   /**< S0301: a node's report of its link (RSSI and messages both ways) */
	/* 08: own successes of a node type (S0801-S0899, texts in the node type's table, doc/codes.en.md). */
	/* 09: successes about security. */
	IMPLAB_SUCCESS_PIN_SET = 901,       /**< S0901: a PIN set or changed */
	IMPLAB_SUCCESS_PIN_REMOVED = 902,   /**< S0902 */
	IMPLAB_SUCCESS_LOGIN = 903,         /**< S0903: a login to the local page */
	IMPLAB_SUCCESS_CERTIFICATE = 904,   /**< S0904: a new key and certificate of the local page */
	IMPLAB_SUCCESS_NODE_JOINED = 905,   /**< S0905: a node joined (a new key) */
	IMPLAB_SUCCESS_NODE_REMOVED = 906,  /**< S0906: a node forgotten (its key removed) */

	/* 1: sensor. 11 not available, 12 reading, 13 calibration and settings, 14 thresholds set by the user. */
	IMPLAB_ERROR_NO_SENSOR = 1101,    /**< the sensor did not start (missing, wrong wiring) */
	IMPLAB_ERROR_SENSOR_READ = 1201,  /**< the sensor stopped answering or sent damaged data */
	IMPLAB_ERROR_OUT_OF_RANGE = 1202, /**< a value outside what the sensor can measure */
	IMPLAB_ERROR_ABOVE_MAX = 1401,    /**< a reading above the maximum the user set (a warning) */
	IMPLAB_ERROR_BELOW_MIN = 1402,    /**< a reading below the minimum the user set (a warning) */

	/*
	 * 2: node. 21 power, 22 memory and settings, 23 firmware, 24 configuration, 25 hardware and system (as the
	 * nexus's 45), 28 own errors of a node type
	 * (E2801-E2899), 29 security (E2901-E2949 common, E2950-E2999 own of a node type): texts of the own codes are
	 * in the node type's table, not in messages (doc/codes.en.md).
	 */
	IMPLAB_ERROR_BATTERY_LOW = 2101, /**< battery nodes, later */
	IMPLAB_ERROR_NODE_SAVE = 2201,   /**< the node could not save a setting to its flash */
	IMPLAB_ERROR_NODE_MEMORY_LOW = 2202,     /**< the node's free RAM fell well below its normal (a leak?) */
	IMPLAB_ERROR_NODE_RESET_WATCHDOG = 2501, /**< the node restarted by its watchdog: its firmware hung */
	IMPLAB_ERROR_NODE_RESET_FAULT = 2502,    /**< the node restarted after a fault (lockup, a crash) */
	IMPLAB_ERROR_NODE_RESET_BROWNOUT = 2503, /**< the node restarted on too low supply voltage */
	IMPLAB_ERROR_NODE_TOO_HOT = 2504,        /**< the node's chip above its safe temperature */

	/* 3: link node <-> nexus. 31 radio and range, 32 joining, 34 commands, 39 security. */
	IMPLAB_ERROR_NODE_NOT_REACHED = 3101, /**< no connection to the node, or it was lost */
	IMPLAB_ERROR_NODE_SILENT = 3102,      /**< no messages from the node for longer than its silent time */
	IMPLAB_ERROR_READINGS_UNACKED = 3103, /**< the node's readings got no answer while its events did */
	IMPLAB_ERROR_NODE_UNSUPPORTED = 3201, /**< no ImpTalk service of this version on the node */
	IMPLAB_ERROR_JOIN_INVALID = 3202,     /**< the node's join data is not valid */
	IMPLAB_ERROR_JOIN_NOT_TAKEN = 3203,   /**< the node did not take the nexus answer */
	IMPLAB_ERROR_CMD_UNSUPPORTED = 3401,  /**< a command the node does not know */
	IMPLAB_ERROR_CMD_INVALID = 3402,      /**< a value the node does not take (e.g. an interval out of range) */
	IMPLAB_ERROR_CMD_REPLACED = 3403,     /**< a newer command took its place before the node answered */
	IMPLAB_ERROR_NODE_BAD_SIGNATURE = 3901, /**< a message with our tag and a wrong signature: changed or forged */
	IMPLAB_ERROR_NODE_REPLAYED = 3902,      /**< a signed message older than the last one: played again */

	/* 4: nexus. 41 SD card, 42 memory and settings, 43 time, 44 limits, 45 hardware and system. */
	IMPLAB_ERROR_NEXUS = 4000,       /**< a nexus error without its own code */
	IMPLAB_ERROR_CARD_FAILED = 4101,  /**< the card is there but cannot be written (e.g. worn out, read-only) */
	IMPLAB_ERROR_CARD_UNREADABLE = 4102, /**< no FAT32 file system (e.g. exFAT, GPT), or it did not start properly */
	IMPLAB_ERROR_CARD_NEWER = 4103,   /**< a card of a newer format: nothing written to it */
	IMPLAB_ERROR_DATA_80 = 4104,      /**< 80 % of the data limit */
	IMPLAB_ERROR_DATA_90 = 4105,      /**< 90 % of the data limit */
	IMPLAB_ERROR_DATA_DELETED = 4106, /**< the oldest data deleted at the data limit */
	IMPLAB_ERROR_VALUES_LOST = 4107,  /**< the RAM queue was full while there was no card */
	IMPLAB_ERROR_NEXUS_SAVE = 4201,  /**< the nexus could not save to its flash */
	IMPLAB_ERROR_SETTINGS_NEWER = 4202, /**< settings of a newer firmware (older one back on the nexus) */
	IMPLAB_ERROR_NODES_FULL = 4401,   /**< no room for another node (CONFIG_IMPLAB_NODES_MAX) */
	IMPLAB_ERROR_RESET_WATCHDOG = 4501, /**< a restart by the watchdog: the firmware hung */
	IMPLAB_ERROR_RESET_FAULT = 4502,  /**< a restart after a fault (lockup, a crash) */
	IMPLAB_ERROR_RESET_BROWNOUT = 4503, /**< a restart on too low supply voltage */

	/* 6: nexus <-> local network and user. 61 Wi-Fi, 69 security. */
	IMPLAB_ERROR_WIFI_PASSWORD = 6101,  /**< the Wi-Fi network refused the password */
	IMPLAB_ERROR_WIFI_NOT_FOUND = 6102, /**< the Wi-Fi network is not in range */
	IMPLAB_ERROR_WIFI_NO_ADDRESS = 6103, /**< connected, but no IP address (DHCP) */
	IMPLAB_ERROR_WIFI_FAILED = 6104,    /**< the connection failed for another reason */
	IMPLAB_ERROR_WIFI_LOST = 6105,      /**< the connection was lost */
	IMPLAB_ERROR_PIN_WRONG = 6901,  /**< a wrong PIN (warning) */
	IMPLAB_ERROR_PIN_LOCKED = 6902, /**< PIN attempts locked after several wrong ones (error) */
	IMPLAB_ERROR_WEB_BUSY = 6903,   /**< another device refused: the local page is in use */
	IMPLAB_ERROR_WEB_OPEN = 6904,   /**< the local page switched on without a PIN: open to the network */

	/*
	 * 5: link nexus <-> server. 51 network, 52 TLS, 53 pairing, 54 protocol, 55 server commands, 59 security.
	 * 6: nexus <-> local network and user. 61 Wi-Fi, 62 own network, 63 local page, 69 security (PIN).
	 * Codes when they are needed. Kind 9 of every area: security.
	 */
};

/** The area of @p code (0 success, 1 sensor ... 9 extensions). */
static inline int implab_error_area(int32_t code)
{
	return (int)(code / 1000);
}

/** The kind of cause of @p code within its area, as two digits (12 = sensor reading). */
static inline int implab_error_kind(int32_t code)
{
	return (int)(code / 100);
}

/**
 * @return true for a code about security: kind 9 in any area, errors and suspicious behaviour (Ex9xx) and
 *         successes (S09xx, e.g. a PIN changed). The golden rule: kind 9 always and only means security.
 */
static inline bool implab_error_is_security(int32_t code)
{
	return code > 0 && implab_error_kind(code) % 10 == 9;
}

/**
 * Short English text of @p code, ASCII, without any data (for the screen and the log). A code this firmware
 * does not know gets the text of its kind ("security alert" for kind 9), else of its area, else "error".
 */
static inline const char *implab_error_text(int32_t code)
{
	switch (code) {
	case IMPLAB_SUCCESS:
		return "done";
	case IMPLAB_SUCCESS_PIN_SET:
		return "PIN set";
	case IMPLAB_SUCCESS_PIN_REMOVED:
		return "PIN removed";
	case IMPLAB_SUCCESS_LOGIN:
		return "logged in";
	case IMPLAB_SUCCESS_CERTIFICATE:
		return "new certificate";
	case IMPLAB_SUCCESS_NODE_JOINED:
		return "node joined";
	case IMPLAB_SUCCESS_NODE_REMOVED:
		return "node removed";
	case IMPLAB_SUCCESS_NODE_STARTED:
		return "node started";
	case IMPLAB_SUCCESS_LINK_REPORT:
		return "node link report";
	case IMPLAB_ERROR_NODE_MEMORY_LOW:
		return "node memory low";
	case IMPLAB_ERROR_NODE_RESET_WATCHDOG:
		return "node restart by the watchdog";
	case IMPLAB_ERROR_NODE_RESET_FAULT:
		return "node restart after a fault";
	case IMPLAB_ERROR_NODE_RESET_BROWNOUT:
		return "node restart on low voltage";
	case IMPLAB_ERROR_NODE_TOO_HOT:
		return "node too hot";
	case IMPLAB_ERROR_READINGS_UNACKED:
		return "node readings not acknowledged";
	case IMPLAB_ERROR_ABOVE_MAX:
		return "above the maximum set";
	case IMPLAB_ERROR_BELOW_MIN:
		return "below the minimum set";
	case IMPLAB_ERROR_NODE_SILENT:
		return "node silent";
	case IMPLAB_ERROR_CARD_FAILED:
		return "card cannot be written";
	case IMPLAB_ERROR_CARD_UNREADABLE:
		return "card not readable";
	case IMPLAB_ERROR_CARD_NEWER:
		return "card of a newer format, not written";
	case IMPLAB_ERROR_DATA_80:
		return "data at 80 % of the limit";
	case IMPLAB_ERROR_DATA_90:
		return "data at 90 % of the limit";
	case IMPLAB_ERROR_DATA_DELETED:
		return "oldest data deleted at the limit";
	case IMPLAB_ERROR_VALUES_LOST:
		return "values lost without a card";
	case IMPLAB_ERROR_SETTINGS_NEWER:
		return "settings of a newer firmware";
	case IMPLAB_ERROR_RESET_WATCHDOG:
		return "restart by the watchdog";
	case IMPLAB_ERROR_RESET_FAULT:
		return "restart after a fault";
	case IMPLAB_ERROR_RESET_BROWNOUT:
		return "restart on low voltage";
	case IMPLAB_ERROR_WIFI_PASSWORD:
		return "wrong Wi-Fi password";
	case IMPLAB_ERROR_WIFI_NOT_FOUND:
		return "Wi-Fi network not found";
	case IMPLAB_ERROR_WIFI_NO_ADDRESS:
		return "no IP address";
	case IMPLAB_ERROR_WIFI_FAILED:
		return "Wi-Fi connection failed";
	case IMPLAB_ERROR_WIFI_LOST:
		return "Wi-Fi connection lost";
	case IMPLAB_ERROR_WEB_BUSY:
		return "another device refused, page in use";
	case IMPLAB_ERROR_WEB_OPEN:
		return "local page open without a PIN";
	case IMPLAB_ERROR_NO_SENSOR:
		return "no sensor";
	case IMPLAB_ERROR_SENSOR_READ:
		return "read error";
	case IMPLAB_ERROR_OUT_OF_RANGE:
		return "out of range";
	case IMPLAB_ERROR_BATTERY_LOW:
		return "battery low";
	case IMPLAB_ERROR_NODE_SAVE:
		return "node could not save the setting";
	case IMPLAB_ERROR_NODE_NOT_REACHED:
		return "node not reached, move it closer and try again";
	case IMPLAB_ERROR_NODE_UNSUPPORTED:
		return "node firmware not supported, update the node";
	case IMPLAB_ERROR_JOIN_INVALID:
		return "node sent invalid join data, update the node";
	case IMPLAB_ERROR_JOIN_NOT_TAKEN:
		return "node did not take the nexus answer, try again";
	case IMPLAB_ERROR_CMD_UNSUPPORTED:
		return "command not supported by the node";
	case IMPLAB_ERROR_CMD_INVALID:
		return "invalid value for the node";
	case IMPLAB_ERROR_CMD_REPLACED:
		return "replaced by a newer command";
	case IMPLAB_ERROR_NODE_BAD_SIGNATURE:
		return "bad signature from a node";
	case IMPLAB_ERROR_NODE_REPLAYED:
		return "replayed message from a node";
	case IMPLAB_ERROR_NEXUS:
		return "nexus error, try again";
	case IMPLAB_ERROR_NEXUS_SAVE:
		return "nexus could not save, try again";
	case IMPLAB_ERROR_NODES_FULL:
		return "no room for more nodes, forget one first";
	case IMPLAB_ERROR_PIN_WRONG:
		return "wrong PIN";
	case IMPLAB_ERROR_PIN_LOCKED:
		return "PIN locked after wrong attempts, wait";
	default:
		break;
	}
	if (implab_error_is_security(code)) {
		/* S09xx: a success about security; Ex9xx: an error or suspicious behaviour. */
		return code < 1000 ? "security done" : "security alert";
	}
	switch (implab_error_kind(code)) {
	case 2:
		return "node result"; /* S02xx */
	case 3:
		return "link result"; /* S03xx */
	case 8:
		return "node-specific result"; /* S08xx */
	case 11:
		return "sensor not available";
	case 12:
		return "sensor reading error";
	case 13:
		return "sensor settings error";
	case 14:
		return "user threshold";
	case 21:
		return "node power error";
	case 22:
		return "node memory error";
	case 23:
		return "node firmware error";
	case 24:
		return "node configuration error";
	case 25:
		return "node system error";
	case 28:
		return "node-specific error";
	case 31:
		return "node not reached";
	case 32:
		return "joining error";
	case 34:
		return "node command error";
	case 41:
		return "SD card error";
	case 42:
		return "nexus memory error";
	case 43:
		return "nexus time error";
	case 44:
		return "nexus limit reached";
	case 45:
		return "nexus system error";
	case 61:
		return "Wi-Fi error";
	default:
		break;
	}
	if (code < 0) {
		return "error"; /* not a code */
	}
	switch (implab_error_area(code)) {
	case 0:
		return "done";
	case 1:
		return "sensor error";
	case 2:
		return "node error";
	case 3:
		return "node link error";
	case 4:
		return "nexus error";
	case 5:
		return "server link error";
	case 6:
		return "local network error";
	case 9:
		return "extension error";
	default:
		return "error";
	}
}

#ifdef __cplusplus
}
#endif

#endif /* IMPLAB_ERRORS_H_ */
