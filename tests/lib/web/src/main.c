/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Key and certificate of the local page (include/implab/webcert.h): made on empty flash, a valid
 * self-signed certificate that matches the key, the same after a restart, a new one on request.
 * With server.conf also the page itself (include/implab/web.h): fetched over TLS on loopback, gone when
 * the setting is off; its API: the login, the files, the settings, the nodes and the setup mode.
 */

#include <errno.h>
#include <string.h>

#include <ff.h>
#include <zephyr/fs/fs.h>
#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

#include <implab/config.h>
#include <implab/storage.h>
#include <implab/webcert.h>

/*
 * Empty flash, as on a new device. Only once, before the settings are first loaded: erasing it under a
 * mounted ZMS breaks ZMS's view of it (the suites may run in any order).
 */
#define MNT "/RAM:"

static FATFS fat;
static struct fs_mount_t mp = {
	.type = FS_FATFS,
	.fs_data = &fat,
	.mnt_point = MNT,
};

static void put(const char *rel, const char *text)
{
	char path[64];
	struct fs_file_t f;

	snprintf(path, sizeof(path), MNT "/IMPLAB/%s", rel);
	fs_file_t_init(&f);
	zassert_ok(fs_open(&f, path, FS_O_CREATE | FS_O_WRITE), "%s", path);
	zassert_equal(fs_write(&f, text, strlen(text)), (ssize_t)strlen(text));
	fs_close(&f);
}

/*
 * Once for every suite (they may run in any order): empty flash as on a new device, the settings, and a
 * FAT file system in RAM in place of the card with a few files of the list and two that are not.
 */
void *test_web_start(void)
{
	static bool started;
	const struct flash_area *fa;

	if (started) {
		return NULL;
	}
	/* Erased before the settings are first loaded: erasing it under a mounted ZMS breaks ZMS. */
	zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &fa));
	zassert_ok(flash_area_erase(fa, 0, fa->fa_size));
	flash_area_close(fa);
	zassert_ok(implab_config_init());

	zassert_ok(fs_mkfs(FS_FATFS, (uintptr_t)"RAM:", NULL, 0));
	zassert_ok(fs_mount(&mp));
	zassert_ok(implab_storage_open(MNT)); /* IMPLAB/DATA */
	zassert_ok(fs_mkdir(MNT "/IMPLAB/LOG"));
	zassert_ok(fs_mkdir(MNT "/IMPLAB/DATA/2026"));
	put("EVENTS.CSV", "time,flags,event,detail,crc\nline 1\nline 2 still being writ");
	put("NODES.CSV", "header\n");
	put("LOG/LOG0.LOG", "log line\n");
	put("DATA/2026/20261127.CSV", "seq,time\n1,2\n");
	put("DATA/2026/20261127.SUM", "time,node\n");
	put("DATA/2026/NOTES.TXT", "not of the list\n");
	put("SECRET.TXT", "not of the list\n");
	started = true;
	return NULL;
}

/* The certificate parses, signs itself, names the nexus and holds the public part of the key. */
static void check_pair(void)
{
	mbedtls_x509_crt crt;
	mbedtls_pk_context key;
	size_t cert_len, key_len;
	const uint8_t *cert = implab_webcert_cert(&cert_len);
	const uint8_t *der = implab_webcert_key(&key_len);
	uint32_t flags = 0;
	char name[64];

	zassert_not_null(cert);
	zassert_not_null(der);
	mbedtls_x509_crt_init(&crt);
	mbedtls_pk_init(&key);
	zassert_ok(mbedtls_x509_crt_parse_der(&crt, cert, cert_len));
	zassert_ok(mbedtls_x509_crt_verify(&crt, &crt, NULL, NULL, &flags, NULL, NULL), "flags 0x%x", flags);
	zassert_true(mbedtls_x509_dn_gets(name, sizeof(name), &crt.subject) > 0);
	zassert_not_null(strstr(name, "CN=implab"), "%s", name);
	zassert_equal(crt.MBEDTLS_PRIVATE(ca_istrue), 0, "not a CA");
	zassert_ok(mbedtls_pk_parse_key(&key, der, key_len, NULL, 0));
	zassert_ok(mbedtls_pk_check_pair(&crt.pk, &key), "the key belongs to the certificate");
	mbedtls_pk_free(&key);
	mbedtls_x509_crt_free(&crt);
}

ZTEST(implab_webcert, test_made_kept_renewed)
{
	uint8_t first[IMPLAB_WEBCERT_FINGERPRINT_LEN];
	uint8_t again[IMPLAB_WEBCERT_FINGERPRINT_LEN];
	uint8_t renewed[IMPLAB_WEBCERT_FINGERPRINT_LEN];
	char text[IMPLAB_WEBCERT_FINGERPRINT_TEXT];

	/* Made now on empty flash (or by the page suite before). */
	zassert_ok(implab_webcert_init());
	check_pair();
	zassert_ok(implab_webcert_fingerprint(first));

	/* As after a restart: the same from flash. */
	zassert_ok(implab_webcert_init());
	zassert_ok(implab_webcert_fingerprint(again));
	zassert_mem_equal(first, again, sizeof(first));

	/* A new one on request, kept after a restart too. */
	zassert_ok(implab_webcert_renew());
	check_pair();
	zassert_ok(implab_webcert_fingerprint(renewed));
	zassert_false(memcmp(first, renewed, sizeof(first)) == 0, "a new certificate");
	zassert_ok(implab_webcert_init());
	zassert_ok(implab_webcert_fingerprint(again));
	zassert_mem_equal(renewed, again, sizeof(renewed));

	/* The text form: "AB:CD:...", 32 pairs. */
	implab_webcert_fingerprint_text(text, sizeof(text));
	zassert_equal(strlen(text), IMPLAB_WEBCERT_FINGERPRINT_TEXT - 1);
	zassert_equal(text[2], ':');
	zassert_equal(text[sizeof(text) - 2] == ':', false);
	implab_webcert_fingerprint_text(text, 10);
	zassert_str_equal(text, "", "too small a buffer: nothing");
}

ZTEST_SUITE(implab_webcert, NULL, test_web_start, NULL, NULL, NULL);

#if defined(CONFIG_IMPLAB_WEB)
#include <zephyr/net/socket.h>
#include <zephyr/net/wifi.h>

#include <implab/web.h>

#include <implab/clock.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/nodes.h>
#include <implab/pin.h>
#include <implab/record.h>
#include <implab/setup.h>
#include <implab/websession.h>

/* Sent with every request, as the page does with a change of a setting; "" to see the refusal without it. */
static const char *write_header = "X-Implab: 1\r\n";

/*
 * One request over TLS from 127.0.0.1 (@p cookie: the token, or NULL); the whole answer, headers and body,
 * into @p buf. @return its length, or a negative errno if no connection was made.
 */
static int request(const char *method, const char *path, const char *body, const char *cookie, char *buf,
		   size_t size)
{
	static char text[512];
	struct net_sockaddr_in addr = {.sin_family = NET_AF_INET, .sin_port = net_htons(CONFIG_IMPLAB_WEB_PORT)};
	int verify = ZSOCK_TLS_PEER_VERIFY_NONE; /* the test does not check the certificate here: check_pair() does */
	int fd = zsock_socket(NET_AF_INET, NET_SOCK_STREAM, NET_IPPROTO_TLS_1_2);
	size_t len = 0;
	int ret;
	int n = snprintf(text, sizeof(text),
			 "%s %s HTTP/1.1\r\nHost: implab\r\nConnection: close\r\n%s%s%s%s"
			 "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: %u\r\n\r\n%s",
			 method, path, cookie != NULL ? "Cookie: implab=" : "", cookie != NULL ? cookie : "",
			 cookie != NULL ? "\r\n" : "", write_header, (unsigned int)strlen(body), body);

	zassert_true(fd >= 0, "socket %d", errno);
	zassert_equal(zsock_inet_pton(NET_AF_INET, "127.0.0.1", &addr.sin_addr), 1);
	zassert_ok(zsock_setsockopt(fd, ZSOCK_SOL_TLS, ZSOCK_TLS_PEER_VERIFY, &verify, sizeof(verify)));
	buf[0] = '\0';
	if (zsock_connect(fd, (struct net_sockaddr *)&addr, sizeof(addr)) != 0) {
		ret = -errno;
		zsock_close(fd);
		return ret;
	}
	zassert_equal(zsock_send(fd, text, n, 0), n);
	while (len + 1 < size && (ret = zsock_recv(fd, &buf[len], size - 1 - len, 0)) > 0) {
		len += (size_t)ret;
	}
	buf[len] = '\0';
	zsock_close(fd);
	return (int)len;
}

static int get_page(char *buf, size_t size)
{
	return request("GET", "/", "", NULL, buf, size);
}

static void page_on(void)
{
	zassert_ok(implab_web_init("1.2.3-test"));
	zassert_ok(implab_web_set(true));
	zassert_true(implab_web_running());
	k_msleep(200); /* the server thread starts listening */
}

static void page_off(void)
{
	zassert_ok(implab_web_set(false));
	zassert_false(implab_web_running());
	k_msleep(200);
}

ZTEST(implab_web, test_page_over_https)
{
	/* The beginning of the page with its title (after the comment at the top of page.html). */
	static char answer[4096];

	page_on();
	zassert_true(get_page(answer, sizeof(answer)) > 0);
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, "<title>Imp Lab</title>"), "the page (lib/web/page.html): %s", answer);

	/* Off: nobody listens any more. */
	page_off();
	zassert_true(get_page(answer, sizeof(answer)) < 0, "no page when off");
}

/* The API: open without a PIN; with one, the login, the files with the cookie only, logout. */
ZTEST(implab_web, test_api)
{
	static char answer[2048];
	char token[IMPLAB_WEB_TOKEN_TEXT];
	const char *set;

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	page_on();
	zassert_true(request("GET", "/local/v1/session", "", NULL, answer, sizeof(answer)) > 0);
	zassert_not_null(strstr(answer, "{\"access\":\"open\",\"firmware\":\"1.2.3-test\"}"), "%s", answer);
	int got = request("GET", "/local/v1/files", "", NULL, answer, sizeof(answer));

	zassert_not_null(strstr(answer, "\"path\":\"EVENTS.CSV\""), "open: no login needed (%d): %s", got, answer);

	zassert_ok(implab_pin_set("4829"));
	request("GET", "/local/v1/session", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"access\":\"login\"}"), "no firmware before the login: %s", answer);
	request("GET", "/local/v1/files", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	request("GET", "/local/v1/file?path=EVENTS.CSV", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);

	request("POST", "/local/v1/login", "pin=1111", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	zassert_is_null(strstr(answer, "Set-Cookie"), "no cookie for a wrong PIN");

	request("POST", "/local/v1/login", "pin=4829", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	set = strstr(answer, "Set-Cookie: implab=");
	zassert_not_null(set, "%s", answer);
	zassert_not_null(strstr(set, "; Secure; HttpOnly; SameSite=Strict"), "%s", answer);
	memcpy(token, set + strlen("Set-Cookie: implab="), IMPLAB_WEB_TOKEN_TEXT - 1);
	token[IMPLAB_WEB_TOKEN_TEXT - 1] = '\0';

	request("GET", "/local/v1/session", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"access\":\"ok\",\"firmware\":\"1.2.3-test\"}"), "%s", answer);

	/* With the cookie: the lists and a download, to the last complete line. */
	request("GET", "/local/v1/files", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"path\":\"LOG/LOG0.LOG\""), "%s", answer);
	zassert_not_null(strstr(answer, "\"path\":\"DATA/2026\",\"dir\":true"), "%s", answer);
	zassert_is_null(strstr(answer, "SECRET"), "%s", answer);
	request("GET", "/local/v1/files?dir=DATA%2F2026", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"path\":\"DATA/2026/20261127.SUM\""), "%s", answer);
	request("GET", "/local/v1/file?path=EVENTS.CSV", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, "Content-Disposition: attachment; filename=\"EVENTS.CSV\""), "%s", answer);
	zassert_not_null(strstr(answer, "line 1\n"), "%s", answer);
	zassert_is_null(strstr(answer, "still being"), "%s", answer);
	request("GET", "/local/v1/file?path=SECRET.TXT", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);
	request("GET", "/local/v1/file?path=..%2FSECRET.TXT", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);
	request("GET", "/local/v1/files?dir=LOG", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);

	/* Logout: the cookie no longer works. */
	request("POST", "/local/v1/logout", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "Max-Age=0"), "%s", answer);
	request("GET", "/local/v1/files", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);

	zassert_ok(implab_pin_remove());
	page_off();
}

/* The token from the answer to a login. */
static void login(const char *pin, char token[IMPLAB_WEB_TOKEN_TEXT])
{
	static char answer[1024];
	const char *set;

	request("POST", "/local/v1/login", pin, NULL, answer, sizeof(answer));
	set = strstr(answer, "Set-Cookie: implab=");
	zassert_not_null(set, "%s", answer);
	memcpy(token, set + strlen("Set-Cookie: implab="), IMPLAB_WEB_TOKEN_TEXT - 1);
	token[IMPLAB_WEB_TOKEN_TEXT - 1] = '\0';
}

/* A save of the settings: the whole form at once (lib/web/api.c, save_settings()). */
#define SAVE "/local/v1/settings"

/* @p answer is a 400 for the field @p name. */
#define zassert_bad_field(answer, name)                                                                     \
	do {                                                                                                \
		zassert_not_null(strstr(answer, "HTTP/1.1 400"), "%s", answer);                             \
		zassert_not_null(strstr(answer, "{\"error\":\"invalid\",\"field\":\"" name "\"}"), "%s", answer); \
	} while (0)

/*
 * The settings through the API: one save for the whole form, every field checked first (one not valid and nothing is
 * saved), saved with the functions of the screen (read back from lib/config), refused without the header, network
 * names as JSON text, the PIN set (the session ends) and removed only on a clear yes. No Wi-Fi on native_sim: no own
 * network here (no "ap" mode, no own network's password). No password is ever sent back.
 */
ZTEST(implab_web, test_settings)
{
	static char answer[2048];
	char token[IMPLAB_WEB_TOKEN_TEXT];
	char ssid[IMPLAB_WIFI_SSID_MAX + 1];
	char pw[IMPLAB_WIFI_PASSWORD_MAX + 1];
	uint8_t security;

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	zassert_ok(implab_config_forget_wifi_network());
	page_on();

	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"wifi\":\"off\",\"network\":null,\"ap\":false,\"ap_name\":\"implab"),
			 "%s", answer);
	zassert_not_null(strstr(answer, "\"ap_password\":false,\"pin\":false,\"screen\":false,\"time\":"), "%s", answer);

	/* Without the header nothing changes, even on an open page. */
	write_header = "";
	request("POST", SAVE, "mode=client&ssid=Home&password=", NULL, answer, sizeof(answer));
	write_header = "X-Implab: 1\r\n";
	zassert_not_null(strstr(answer, "HTTP/1.1 403"), "%s", answer);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_OFF);

	/* The mode: required, one of the three; the own network not in this build; a client needs a network. */
	request("POST", SAVE, "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "mode");
	request("POST", SAVE, "mode=fast", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "mode");
	request("POST", SAVE, "mode=ap", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "mode");
	request("POST", SAVE, "mode=off&ap_password=12345678", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "ap_password");
	request("POST", SAVE, "mode=client", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "ssid");
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_OFF);

	/* A network typed by hand and the mode at once: with a password WPA2, the name as JSON text. */
	request("POST", SAVE, "mode=client&ssid=Caf%C3%A9+%22x%22%01&password=secret%2612", NULL, answer,
		sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, "{\"saved\":true,\"login\":false}"), "%s", answer);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_CLIENT);
	zassert_true(implab_config_wifi_network(ssid, sizeof(ssid), &security));
	zassert_str_equal(ssid, "Caf\xc3\xa9 \"x\"\x01");
	zassert_equal(security, WIFI_SECURITY_TYPE_PSK);
	implab_config_wifi_password(pw, sizeof(pw));
	zassert_str_equal(pw, "secret&12");
	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"network\":\"Caf\xc3\xa9 \\\"x\\\"\\u0001\""), "%s", answer);
	zassert_is_null(strstr(answer, "secret"), "the network's password is never sent back: %s", answer);

	/* Not valid: nothing at all changes, also the fields that were valid. */
	request("POST", SAVE, "mode=off&ssid=Home&password=short", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "password");
	request("POST", SAVE, "mode=off&ssid=123456789012345678901234567890123&password=", NULL, answer,
		sizeof(answer));
	zassert_bad_field(answer, "ssid"); /* 33 bytes, not cut to 32 */
	request("POST", SAVE, "mode=off&ssid=&password=x1234567", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "ssid");
	request("POST", SAVE, "mode=off&forget=maybe", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "forget");
	request("POST", SAVE, "mode=off&ssid=Open&password=&forget=yes", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "forget");
	request("POST", SAVE, "mode=client&forget=yes", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "ssid"); /* a client without a network */
	request("POST", SAVE, "mode=off&ssid=Open&password=&pin=12ab", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "pin");
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_CLIENT);
	implab_config_wifi_network(ssid, sizeof(ssid), NULL);
	zassert_str_equal(ssid, "Caf\xc3\xa9 \"x\"\x01");
	zassert_false(implab_pin_is_set());

	/* Empty fields keep what is saved: the mode alone. */
	request("POST", SAVE, "mode=client&ssid=&password=&ap_password=&pin=", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_true(implab_config_wifi_network(ssid, sizeof(ssid), NULL));

	/* An open network, then forgotten with Wi-Fi off. */
	request("POST", SAVE, "mode=client&ssid=Open&password=", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_true(implab_config_wifi_network(ssid, sizeof(ssid), &security));
	zassert_equal(security, WIFI_SECURITY_TYPE_NONE);
	request("POST", SAVE, "mode=off&forget=yes", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_false(implab_config_wifi_network(ssid, sizeof(ssid), NULL));
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_OFF);

	/* The PIN: set from the open page (the answer says: log in), then the settings need the login. */
	request("POST", SAVE, "mode=off&pin=123456789", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "pin"); /* 9 digits, not cut to 8 */
	zassert_false(implab_pin_is_set());
	request("POST", SAVE, "mode=off&pin=4829", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true,\"login\":true}"), "%s", answer);
	zassert_true(implab_pin_is_set());
	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	request("POST", SAVE, "mode=off", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);

	/* A change of the PIN ends the session. */
	login("pin=4829", token);
	request("GET", "/local/v1/settings", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"pin\":true,"), "%s", answer);
	request("POST", SAVE, "mode=off&pin=5930", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true,\"login\":true}"), "%s", answer);
	request("GET", "/local/v1/settings", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "the session of the old PIN: %s", answer);

	/* Removed only on a clear yes, never together with a new PIN. */
	login("pin=5930", token);
	request("POST", SAVE, "mode=off&pin_remove=no", token, answer, sizeof(answer));
	zassert_bad_field(answer, "pin_remove");
	request("POST", SAVE, "mode=off&pin=1234&pin_remove=yes", token, answer, sizeof(answer));
	zassert_bad_field(answer, "pin_remove");
	zassert_true(implab_pin_is_set());
	request("POST", SAVE, "mode=off&pin_remove=yes", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true,\"login\":false}"), "%s", answer);
	zassert_false(implab_pin_is_set());

	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	page_off();
}

/*
 * The device, as the screen's Device group: the name in the same save as the rest (the rules of the screen), Info
 * without hw_id, the latest events and log lines as text, the security log in pages, newest first. With a PIN all of
 * it needs the login.
 */
ZTEST(implab_web, test_device)
{
	static char answer[2048];
	char token[IMPLAB_WEB_TOKEN_TEXT];
	char name[IMPLAB_NODE_NAME_MAX + 1];

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	page_on();

	/* The name: checked first like the rest, empty keeps it. */
	request("POST", SAVE, "mode=off&name=-Lab", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "name"); /* a spreadsheet would read it as a formula */
	request("POST", SAVE, "mode=off&name=123456789012345678901", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "name"); /* 21 characters, not cut to 20 */
	request("POST", SAVE, "mode=off&name=Lab+%3Cb%3E", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "name");
	request("POST", SAVE, "mode=off&name=Lab+1", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true,\"login\":false}"), "%s", answer);
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Lab 1");
	request("POST", SAVE, "mode=off&name=", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	implab_config_name(name, sizeof(name));
	zassert_str_equal(name, "Lab 1", "empty: the name stays");
	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, ",\"name\":\"Lab 1\"}"), "%s", answer);

	/* Info: the firmware, the uptime, the card (none in this test); never the board's id. */
	request("GET", "/local/v1/info", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, "{\"firmware\":"), "%s", answer);
	zassert_not_null(strstr(answer, ",\"uptime_s\":"), "%s", answer);
	zassert_not_null(strstr(answer, ",\"card\":\"none\",\"settings_newer\":false}"), "%s", answer);
	zassert_is_null(strstr(answer, "hw_id"), "%s", answer);

	/* The latest events and log lines, newest first, as text. */
	request("GET", "/local/v1/recent/events", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "Content-Type: text/plain"), "%s", answer);
	zassert_not_null(strstr(answer, "setting_changed S0000 setting=name"), "%s", answer);
	request("GET", "/local/v1/recent/log", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);

	/* The security log: a wrong PIN is in it; with a PIN it needs the login like the rest. */
	zassert_ok(implab_pin_set("2468"));
	request("POST", "/local/v1/login", "pin=1111", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	request("GET", "/local/v1/seclog", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	request("GET", "/local/v1/info", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	login("pin=2468", token);
	request("GET", "/local/v1/seclog", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, "\"newer\":false,\"entries\":[{\"seq\":"), "%s", answer);
	zassert_not_null(strstr(answer, "\"event\":\"pin_wrong\",\"code\":\"E6901\",\"detail\":\"attempt="), "%s",
			 answer);
	zassert_not_null(strstr(answer, " by=web ip="), "%s", answer);
	zassert_is_null(strstr(answer, "1111"), "never the PIN: %s", answer);
	request("GET", "/local/v1/seclog?before=1", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"entries\":[]}"), "nothing below the first: %s", answer);
	request("GET", "/local/v1/seclog?before=x1", "", token, answer, sizeof(answer));
	zassert_bad_field(answer, "before");

	zassert_ok(implab_pin_remove());
	page_off();
}

/*
 * The nodes, as on Home and the node's screen: the tiles in the screen order (the first two quantities), one node with
 * what it told, its state and every quantity (names and units as the screen shows them), its sensor error and its
 * threshold warning, the list of warnings; renaming, the order, the commands and warnings of Node settings and forgetting a node as on its
 * screen. The latest values come over BLE, which this test
 * has not: "value":null ("--" on the screen), and every node is silent, so forgetting is only on Imp Nexus; the values
 * and telling a node to forget are checked on the board. With a PIN all of it needs the login.
 */
ZTEST(implab_web, test_nodes)
{
	static char answer[4096];
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 2, .sensor_name = "i2c0-38", .name = "temperature"},
		{.sensor = 0, .quantity = 1, .decimals = 1, .sensor_name = "i2c0-38", .name = "relative_humidity"},
		{.sensor = 1, .quantity = 0, .decimals = 0, .sensor_name = "sys", .name = "uptime"},
	};
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x41, 0xe0};
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {1};
	struct implab_node_warnings w;
	char token[IMPLAB_WEB_TOKEN_TEXT];
	char text[200];
	uint16_t a;
	uint16_t b;

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	page_on();
	request("GET", "/local/v1/nodes", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, "[]"), "no nodes yet: %s", answer);

	zassert_ok(implab_nodes_add(uuid, key, list, ARRAY_SIZE(list), &a));
	uuid[0] = 0x42;
	zassert_ok(implab_nodes_add(uuid, key, list, 1, &b));
	zassert_ok(implab_nodes_set_name(a, "Cellar"));
	/* A threshold warning (no delay: at once) and a sensor error, as from the node's readings. */
	zassert_ok(implab_nodes_warnings_get(a, &w));
	w.rules[0] = (struct implab_warning_rule){.above_on = true, .above = 2500, .hysteresis = 50};
	zassert_ok(implab_nodes_warnings_set(a, &w));
	struct implab_imptalk_readings r = {
		.node_id = a,
		.counter = 1,
		.count = 2,
		.values = {{.sensor = 0, .quantity = 0, .value = 2600},
			   {.sensor = 1, .quantity = IMPLAB_IMPTALK_ERROR_QUANTITY, .value = IMPLAB_ERROR_SENSOR_READ}}};

	implab_nodes_warnings_readings(a, &r, k_uptime_get());
	zassert_ok(implab_nodes_error_update(a, &r, k_uptime_get()));
	zassert_ok(implab_nodes_warnings_get(b, &w));
	w.offline = true;
	zassert_ok(implab_nodes_warnings_set(b, &w));

	/* The tiles: in the screen order, the offline node too (marked: the page shows every node). */
	request("GET", "/local/v1/nodes", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	snprintf(text, sizeof(text), "{\"id\":%u,\"name\":\"Cellar\",\"offline\":false,\"active\":false,\"interval_s\":null,"
		 "\"last\":null,\"contact_s\":null,\"error\":{\"code\":\"E1201\",\"text\":\"", a);
	const char *tile_a = strstr(answer, text);

	zassert_not_null(tile_a, "%s", answer);
	zassert_not_null(strstr(answer, "\"warnings\":[{\"quantity\":0,\"short\":\"Temp\",\"kind\":\"above\"}],"
				"\"quantities\":[{\"quantity\":\"temperature\",\"name\":\"Temperature\",\"short\":\"Temp\","
				"\"unit\":\"\xc2\xb0" "C\",\"value\":null},{\"quantity\":\"relative_humidity\",\"name\":"
				"\"Humidity\",\"short\":\"Hum\",\"unit\":\"%RH\",\"value\":null}]}"),
			 "%s", answer);
	zassert_is_null(strstr(answer, "uptime"), "the tile has the first two quantities: %s", answer);
	snprintf(text, sizeof(text), "{\"id\":%u,\"name\":\"node-%u\",\"offline\":true,", b, b);
	const char *tile_b = strstr(answer, text);

	zassert_not_null(tile_b, "%s", answer);
	zassert_true(tile_a < tile_b, "in the screen order");

	/*
	 * The warnings, the screen's list: the error first (so red), then the page without a PIN (Imp Nexus's own, no
	 * node), then the threshold; the offline node has none. Whether a node has "no data" yet depends on the uptime.
	 */
	request("GET", "/local/v1/warnings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, "{\"time_set\":"), "%s", answer);
	snprintf(text, sizeof(text), ",\"error\":true,\"warnings\":[{\"node_id\":%u,\"node\":\"Cellar\",\"type\":\"error\","
		 "\"text\":\"E1201 ", a);
	const char *w_error = strstr(answer, text);

	zassert_not_null(w_error, "%s", answer);
	const char *w_open = strstr(answer, "{\"node_id\":0,\"node\":null,\"type\":\"web_open\","
				  "\"text\":\"Web page without PIN: open to the network\",\"since\":null}");

	zassert_not_null(w_open, "%s", answer);
	snprintf(text, sizeof(text), "{\"node_id\":%u,\"node\":\"Cellar\",\"type\":\"threshold\","
		 "\"text\":\"Temperature > max 25.00 \xc2\xb0" "C\",\"since\":{", a);
	const char *w_above = strstr(answer, text);

	zassert_not_null(w_above, "%s", answer);
	zassert_true(w_error < w_open && w_open < w_above, "in the screen's order: %s", answer);
	snprintf(text, sizeof(text), "\"node_id\":%u,", b);
	zassert_is_null(strstr(answer, text), "the offline node has no warnings: %s", answer);

	/* One node: what it told (nothing yet), the link, the state, then every quantity with its rule. */
	snprintf(text, sizeof(text), "/local/v1/node?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	snprintf(text, sizeof(text), "{\"id\":%u,\"name\":\"Cellar\",\"uuid\":\"41e00000-0000-0000-0000-000000000000\","
		 "\"place\":1,\"of\":2,\"info\":null", a);
	zassert_not_null(strstr(answer, text), "%s", answer);
	zassert_not_null(strstr(answer, ",\"active\":false,\"last\":null,\"rssi\":null,\"received\":0,\"counter\":null,\"contact_s\":null,"
				"\"report\":null,\"status\":null,\"command_waiting\":null,\"command_result\":null"),
			 "%s", answer);
	snprintf(text, sizeof(text), ",\"interval_s\":null,\"silent_s\":%u,\"no_data_n\":2,\"offline\":false,"
		 "\"error\":{\"code\":\"E1201\",\"text\":\"", CONFIG_IMPLAB_NODES_ACTIVE_S);
	zassert_not_null(strstr(answer, text), "%s", answer);
	zassert_not_null(strstr(answer, ",\"past_error\":null,\"past_warning\":null,\"quantities\":["), "%s", answer);
	zassert_not_null(strstr(answer, "{\"quantity\":\"temperature\",\"name\":\"Temperature\",\"short\":\"Temp\","
				"\"unit\":\"\xc2\xb0" "C\",\"value\":null,\"sensor\":\"i2c0-38\",\"model\":\"\","
				"\"decimals\":2,\"above\":\"25.00\",\"below\":null,\"hysteresis\":\"0.50\",\"delay_s\":0,"
				"\"chart\":true,\"warning\":{\"kind\":\"above\",\"since\":{\"time\":"),
			 "%s", answer);
	zassert_not_null(strstr(answer, ",{\"quantity\":\"uptime\",\"name\":\"Uptime\",\"short\":\"Up\",\"unit\":\"\","
				"\"value\":null,\"sensor\":\"sys\",\"model\":\"\",\"decimals\":0,\"above\":null,"
				"\"below\":null,\"hysteresis\":\"0\",\"delay_s\":0,\"chart\":false,\"warning\":null}]}"),
			 "%s", answer);
	zassert_is_null(strstr(answer, "\"key\""), "never the node's key: %s", answer);
	request("GET", "/local/v1/node?id=0", "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "id");
	request("GET", "/local/v1/node?id=1x", "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "id");
	request("GET", "/local/v1/node?id=999", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);

	/* Rename, as on the node's screen: the rules of the screen, a change with the header. */
	struct implab_node node;

	snprintf(text, sizeof(text), "id=%u&name=-Shed", b);
	request("POST", "/local/v1/node/name", text, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "name");
	request("POST", "/local/v1/node/name", "id=x&name=Shed", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "id");
	request("POST", "/local/v1/node/name", "id=999&name=Shed", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);
	snprintf(text, sizeof(text), "id=%u&name=Shed+2", b);
	write_header = "";
	request("POST", "/local/v1/node/name", text, NULL, answer, sizeof(answer));
	write_header = "X-Implab: 1\r\n";
	zassert_not_null(strstr(answer, "{\"error\":\"header\"}"), "%s", answer);
	request("POST", "/local/v1/node/name", text, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true}"), "%s", answer);
	zassert_ok(implab_nodes_get(b, &node));
	zassert_str_equal(node.name, "Shed 2");

	/* Node settings: a command waits for the node's next message (here none comes), the last one replaces it. */
	uint8_t code;

	snprintf(text, sizeof(text), "id=%u&command=reboot", a);
	request("POST", "/local/v1/node/command", text, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "command");
	snprintf(text, sizeof(text), "id=%u&command=set_interval&interval=1", a);
	request("POST", "/local/v1/node/command", text, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "interval");
	snprintf(text, sizeof(text), "id=%u&command=set_interval&interval=3601", a);
	request("POST", "/local/v1/node/command", text, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "interval");
	snprintf(text, sizeof(text), "id=%u&command=set_interval&interval=10s", a);
	request("POST", "/local/v1/node/command", text, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "interval");
	snprintf(text, sizeof(text), "id=%u&command=ping&interval=5", a);
	request("POST", "/local/v1/node/command", text, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "interval");
	zassert_false(implab_nodes_command_waiting(a, NULL), "not valid: nothing sent");
	snprintf(text, sizeof(text), "id=%u&command=set_interval&interval=10", a);
	request("POST", "/local/v1/node/command", text, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true}"), "%s", answer);
	zassert_true(implab_nodes_command_waiting(a, &code) && code == IMPLAB_IMPTALK_CMD_SET_INTERVAL);
	snprintf(text, sizeof(text), "/local/v1/node?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, ",\"command_waiting\":\"set_interval\","), "%s", answer);
	snprintf(text, sizeof(text), "id=%u&command=ping", a);
	request("POST", "/local/v1/node/command", text, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true}"), "%s", answer);
	zassert_true(implab_nodes_command_waiting(a, &code) && code == IMPLAB_IMPTALK_CMD_PING, "the last one waits");

	/* Warnings: all of the node at once, as typed (the decimals of each quantity, no rounding), checked first. */
	static const struct {
		const char *form;
		const char *field;
	} bad_warnings[] = {
		{"no_data_n=0", "no_data_n"},
		{"no_data_n=11", "no_data_n"},
		{"no_data_n=2&offline=maybe", "offline"},
		{"no_data_n=2&q0_above=25.555", "q0_above"},
		{"no_data_n=2&q0_above=25&q0_below=26", "q0_below"},
		{"no_data_n=2&q0_above=25&q0_below=25", "q0_below"},
		{"no_data_n=2&q1_hysteresis=-1", "q1_hysteresis"},
		{"no_data_n=2&q2_delay_s=3601", "q2_delay_s"},
		{"no_data_n=2&q2_delay_s=1.5", "q2_delay_s"},
	};
	char form[160];
	char want[64];

	for (size_t i = 0; i < ARRAY_SIZE(bad_warnings); i++) {
		snprintf(form, sizeof(form), "id=%u&%s", a, bad_warnings[i].form);
		request("POST", "/local/v1/node/warnings", form, NULL, answer, sizeof(answer));
		snprintf(want, sizeof(want), "{\"error\":\"invalid\",\"field\":\"%s\"}", bad_warnings[i].field);
		zassert_not_null(strstr(answer, want), "%s: %s", bad_warnings[i].form, answer);
	}
	zassert_ok(implab_nodes_warnings_get(a, &w));
	zassert_true(w.no_data_n == 2 && w.rules[0].above == 2500, "not valid: nothing saved");
	snprintf(form, sizeof(form), "id=%u&no_data_n=3&q0_above=25.5&q0_below=18&q0_hysteresis=0.5&q0_delay_s=60"
		 "&q1_above=&q1_below=&q1_hysteresis=&q1_delay_s=", a);
	request("POST", "/local/v1/node/warnings", form, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true}"), "%s", answer);
	zassert_ok(implab_nodes_warnings_get(a, &w));
	zassert_equal(w.no_data_n, 3);
	zassert_false(w.offline);
	zassert_true(w.rules[0].above_on && w.rules[0].above == 2550 && w.rules[0].below_on && w.rules[0].below == 1800 &&
		     w.rules[0].hysteresis == 50 && w.rules[0].delay_s == 60);
	zassert_false(w.rules[1].above_on || w.rules[1].below_on, "empty: off");
	zassert_false(w.rules[2].above_on || w.rules[2].below_on, "not given: off");
	snprintf(text, sizeof(text), "/local/v1/node?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"decimals\":2,\"above\":\"25.50\",\"below\":\"18.00\",\"hysteresis\":"
				"\"0.50\",\"delay_s\":60,"),
			 "%s", answer);
	zassert_not_null(strstr(answer, ",\"no_data_n\":3,\"offline\":false,"), "%s", answer);

	/* The order, as in Settings -> Nodes: one place earlier or later, not past the first or the last. */
	uint16_t ids[CONFIG_IMPLAB_NODES_MAX];

	snprintf(form, sizeof(form), "id=%u&dir=2", a);
	request("POST", "/local/v1/node/move", form, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "dir");
	snprintf(form, sizeof(form), "id=%u&dir=-1", a);
	request("POST", "/local/v1/node/move", form, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 409"), "already the first: %s", answer);
	zassert_not_null(strstr(answer, "{\"error\":\"edge\"}"), "%s", answer);
	snprintf(form, sizeof(form), "id=%u&dir=1", a);
	request("POST", "/local/v1/node/move", form, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true}"), "%s", answer);
	zassert_equal(implab_nodes_list(ids, ARRAY_SIZE(ids)), 2);
	zassert_true(ids[0] == b && ids[1] == a, "a after b now");
	snprintf(text, sizeof(text), "/local/v1/node?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, ",\"place\":2,\"of\":2,"), "%s", answer);
	request("POST", "/local/v1/node/move", form, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"edge\"}"), "already the last: %s", answer);
	snprintf(form, sizeof(form), "id=%u&dir=-1", a);
	request("POST", "/local/v1/node/move", form, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true}"), "back: %s", answer);

	/* Forget: a silent node (no BLE here) only on Imp Nexus; a node that sends is told first (on the board). */
	snprintf(text, sizeof(text), "id=%u&here=maybe", b);
	request("POST", "/local/v1/node/forget", text, NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "here");
	zassert_ok(implab_nodes_get(b, &node), "not valid: nothing done");
	snprintf(text, sizeof(text), "id=%u", b);
	request("POST", "/local/v1/node/forget", text, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"forget\":\"removed\"}"), "%s", answer);
	zassert_equal(implab_nodes_get(b, &node), -ENOENT);
	snprintf(text, sizeof(text), "/local/v1/node?id=%u", b);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);
	snprintf(text, sizeof(text), "id=%u", b);
	request("POST", "/local/v1/node/forget", text, NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "already forgotten: %s", answer);

	/* With a PIN: the login first. */
	zassert_ok(implab_pin_set("2468"));
	request("GET", "/local/v1/nodes", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	snprintf(text, sizeof(text), "/local/v1/node?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	request("GET", "/local/v1/warnings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	login("pin=2468", token);
	request("GET", "/local/v1/warnings", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"error\":true"), "%s", answer);
	zassert_is_null(strstr(answer, "web_open"), "with a PIN the page is not open: %s", answer);
	request("GET", "/local/v1/nodes", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"name\":\"Cellar\""), "%s", answer);

	zassert_ok(implab_pin_remove());
	page_off();
}

/* EVENTS.CSV of the RAM card written anew: the header and @p n events of 2026-11-25 (+01:00), oldest first. */
static void events_file(const struct implab_event_rec *ev, size_t n)
{
	static char text[2048];
	size_t len = 0;

	(void)fs_unlink(MNT "/IMPLAB/EVENTS.CSV");
	len += snprintf(text, sizeof(text), "time,flags,event,detail,crc\n");
	for (size_t i = 0; i < n; i++) {
		int got = implab_event_format(&ev[i], &text[len], sizeof(text) - len);

		zassert_true(got > 0);
		len += (size_t)got;
	}
	put("EVENTS.CSV", text);
}

static struct implab_event_rec event_at(int h, int m, enum implab_event_code code, uint16_t result, const char *fmt,
					unsigned int node)
{
	struct implab_event_rec ev = {.time = {2026, 11, 25, h, m, 0, true, 60}, .code = code, .result = result};

	snprintf(ev.detail, sizeof(ev.detail), fmt, node);
	return ev;
}

/*
 * A node's history from the card, as its History screen: 4 periods a page, newest first; older=yes goes on, and a
 * period whose end came on the page before keeps it; the filters; what is refused. With a PIN the login first.
 */
ZTEST(implab_web, test_node_history)
{
	static char answer[4096];
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 2, .sensor_name = "i2c0-38", .name = "temperature"},
	};
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x44, 0xe0};
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {1};
	char text[200];
	uint16_t a;

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	zassert_ok(implab_nodes_add(uuid, key, list, ARRAY_SIZE(list), &a));
	const struct implab_event_rec day[] = {
		event_at(9, 0, IMPLAB_EVENT_BOOT, IMPLAB_SUCCESS, "reset=power", 0),
		event_at(10, 5, IMPLAB_EVENT_WARNING, IMPLAB_ERROR_ABOVE_MAX,
			 "node=%u q=temperature limit=max value=25.31", a),
		event_at(10, 6, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_SENSOR_READ, "node=%u sensor=i2c0-38", a),
		event_at(10, 7, IMPLAB_EVENT_NODE_ERROR_CLEARED, IMPLAB_ERROR_SENSOR_READ, "node=%u", a),
		event_at(10, 9, IMPLAB_EVENT_NODE_ERROR, IMPLAB_ERROR_SENSOR_READ, "node=%u sensor=i2c0-38", a + 1),
		event_at(10, 10, IMPLAB_EVENT_NODE_SILENT, IMPLAB_SUCCESS, "node=%u quiet_s=21", a),
		event_at(10, 11, IMPLAB_EVENT_NODE_BACK, IMPLAB_SUCCESS, "node=%u", a),
		event_at(10, 15, IMPLAB_EVENT_NODE_OFFLINE, IMPLAB_SUCCESS, "node=%u", a),
		event_at(10, 16, IMPLAB_EVENT_NODE_ONLINE, IMPLAB_SUCCESS, "node=%u by=user", a),
		event_at(10, 20, IMPLAB_EVENT_WARNING, IMPLAB_ERROR_BELOW_MIN, "node=%u q=relative_humidity limit=min value=28.1", a),
		event_at(10, 30, IMPLAB_EVENT_WARNING_CLEARED, IMPLAB_SUCCESS, "node=%u q=temperature limit=max", a),
	};

	events_file(day, ARRAY_SIZE(day));
	page_on();

	/* The newest page: 4 periods of this node only (not the error of the other node). */
	snprintf(text, sizeof(text), "/local/v1/node/history?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	snprintf(text, sizeof(text), "{\"node_id\":%u,\"kind\":\"all\",\"newest\":true,\"older\":true,\"periods\":[", a);
	zassert_not_null(strstr(answer, text), "%s", answer);
	const char *hum = strstr(answer, "{\"type\":\"warning\",\"code\":\"E1402\",\"what\":\"Humidity < min, value 28.1\","
				   "\"when\":\"11-25 10:20:00 - still on\",\"still_on\":true}");
	const char *off = strstr(answer, "{\"type\":\"offline\",\"code\":\"S0000\",\"what\":\"Offline\","
				   "\"when\":\"11-25 10:15:00 - 10:16:00 (1 min 0 s)\",\"still_on\":false}");
	const char *silent = strstr(answer, "{\"type\":\"no_data\",\"code\":\"S0000\",\"what\":\"No data\","
				      "\"when\":\"11-25 10:10:00 - 10:11:00 (1 min 0 s)\",\"still_on\":false}");
	const char *err = strstr(answer, "{\"type\":\"error\",\"code\":\"E1201\",\"what\":\"E1201 read error (i2c0-38)\","
				   "\"when\":\"11-25 10:06:00 - 10:07:00 (1 min 0 s)\",\"still_on\":false}]}");

	zassert_true(hum != NULL && off != NULL && silent != NULL && err != NULL, "%s", answer);
	zassert_true(hum < off && off < silent && silent < err, "newest first: %s", answer);
	zassert_is_null(strstr(answer, "10:09"), "not the other node: %s", answer);

	/* Older: the last period, with its end read on the page before; then nothing older. */
	snprintf(text, sizeof(text), "/local/v1/node/history?id=%u&older=yes", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	snprintf(text, sizeof(text), "{\"node_id\":%u,\"kind\":\"all\",\"newest\":false,\"older\":false,\"periods\":["
		 "{\"type\":\"warning\",\"code\":\"E1401\",", a);
	zassert_not_null(strstr(answer, text), "%s", answer);
	zassert_not_null(strstr(answer, "\"what\":\"Temperature > max, value 25.31\",\"when\":\"11-25 10:05:00 - 10:30:00 "
				"(25 min 0 s)\",\"still_on\":false}]}"),
			 "%s", answer);

	/* Errors only: one page, nothing older. */
	snprintf(text, sizeof(text), "/local/v1/node/history?id=%u&kind=errors", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	snprintf(text, sizeof(text), "{\"node_id\":%u,\"kind\":\"errors\",\"newest\":true,\"older\":false,\"periods\":["
		 "{\"type\":\"error\",", a);
	zassert_not_null(strstr(answer, text), "%s", answer);
	zassert_is_null(strstr(answer, "\"warning\""), "%s", answer);

	/* What is refused. */
	request("GET", "/local/v1/node/history", "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "id");
	snprintf(text, sizeof(text), "/local/v1/node/history?id=%u&kind=some", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "kind");
	snprintf(text, sizeof(text), "/local/v1/node/history?id=%u&older=maybe", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "older");
	request("GET", "/local/v1/node/history?id=999", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);

	/* No events file yet: an empty history. */
	zassert_ok(fs_unlink(MNT "/IMPLAB/EVENTS.CSV"));
	snprintf(text, sizeof(text), "/local/v1/node/history?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"older\":false,\"periods\":[]}"), "%s", answer);

	/* With a PIN: the login first. */
	zassert_ok(implab_pin_set("2468"));
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);

	zassert_ok(implab_pin_remove());
	zassert_ok(implab_nodes_remove(a));
	put("EVENTS.CSV", "time,flags,event,detail,crc\nline 1\nline 2 still being writ"); /* as test_web_start() */
	page_off();
}

/*
 * Add node through the page: the join window and accepting a node, a change like a setting (the header, the login).
 * This test has no BLE (the functions do nothing: the window stays closed, no node asks); joining a real node is
 * checked on the board. Here: the answer, what is refused, and that a node_uuid is read strictly.
 */
ZTEST(implab_web, test_join)
{
	static char answer[2048];
	static const char closed[] = "{\"state\":\"closed\",\"left_s\":0,\"node_id\":null,\"error\":null,\"requests\":[]}";
	char token[IMPLAB_WEB_TOKEN_TEXT];

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	page_on();
	request("GET", "/local/v1/join", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_not_null(strstr(answer, closed), "%s", answer);
	request("POST", "/local/v1/join/open", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, closed), "the answer is the window, as after GET: %s", answer);
	request("POST", "/local/v1/join/close", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	write_header = "";
	request("POST", "/local/v1/join/open", "", NULL, answer, sizeof(answer));
	write_header = "X-Implab: 1\r\n";
	zassert_not_null(strstr(answer, "{\"error\":\"header\"}"), "a change: only with the header: %s", answer);

	/* The node_uuid: exactly 36 characters, the hyphens in their places. */
	request("POST", "/local/v1/join/accept", "uuid=41e0e09e-1c2d-4e5f-8a9b-0c1d2e3f4a5", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "uuid");
	request("POST", "/local/v1/join/accept", "uuid=41e0e09e1-c2d-4e5f-8a9b-0c1d2e3f4a5b", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "uuid");
	request("POST", "/local/v1/join/accept", "uuid=41e0e09e-1c2d-4e5f-8a9b-0c1d2e3f4a5g", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "uuid");
	request("POST", "/local/v1/join/accept", "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "uuid");
	request("POST", "/local/v1/join/accept", "uuid=41E0E09E-1C2D-4E5F-8A9B-0C1D2E3F4A5B", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "valid, but no node asks: %s", answer);

	/* With a PIN: the login first. */
	zassert_ok(implab_pin_set("2468"));
	request("GET", "/local/v1/join", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	request("POST", "/local/v1/join/open", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	login("pin=2468", token);
	request("GET", "/local/v1/join", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, closed), "%s", answer);

	zassert_ok(implab_pin_remove());
	page_off();
}

/* Seconds since 1970 UTC of a time without an offset (counted as UTC). */
static int64_t utc_of(int y, int mo, int d, int h, int mi)
{
	struct implab_datetime dt = {.year = y, .month = mo, .day = d, .hour = h, .minute = mi};

	return implab_datetime_seconds(&dt);
}

/*
 * The time and the time zone in the same save: checked first like the rest, the zone saved before a time typed
 * (which is local time in it), the browser's clock as seconds UTC; both set the clock as the user (source user, event
 * time_set). The zone through the functions of the screen (lib/config).
 */
ZTEST(implab_web, test_time)
{
	static char answer[2048];
	static char recent[1024];
	int offset_min;
	enum implab_dst dst;

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	zassert_ok(implab_config_set_zone(0, IMPLAB_DST_NONE));
	page_on();

	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"utc_offset_min\":0,\"dst\":\"none\",\"name\":"), "%s", answer);
	if (implab_clock_source() == IMPLAB_CLOCK_UNSET) {
		zassert_not_null(strstr(answer, "\"time\":null,"), "not set yet: %s", answer);
	}

	/* Not valid: nothing changes, the zone neither. */
	request("POST", SAVE, "mode=off&utc=12ab", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "utc");
	request("POST", SAVE, "mode=off&utc=1", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "utc"); /* 1970: before the clock's years */
	request("POST", SAVE, "mode=off&time=2026-02-29T10:00:00", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "time");
	request("POST", SAVE, "mode=off&time=2026-12-08T10:00", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "time"); /* the seconds are part of it */
	request("POST", SAVE, "mode=off&utc=1767225600&time=2026-12-08T10:00:00", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "time"); /* the browser's clock or a time typed, not both */
	request("POST", SAVE, "mode=off&utc_offset_min=7&dst=eu", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "utc_offset_min");
	request("POST", SAVE, "mode=off&utc_offset_min=900", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "utc_offset_min");
	request("POST", SAVE, "mode=off&utc_offset_min=60&dst=eu1", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "dst");
	request("POST", SAVE, "mode=off&utc_offset_min=60&dst=eu&pin=12", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "pin");
	implab_clock_zone(&offset_min, &dst);
	zassert_equal(offset_min, 0, "nothing saved");
	zassert_equal(dst, IMPLAB_DST_NONE, "nothing saved");

	/* A time typed with a new zone: the local time in that zone (summer: UTC+2). */
	request("POST", SAVE, "mode=off&utc_offset_min=60&dst=eu&time=2026-07-01T12%3A00%3A00", NULL, answer,
		sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true,\"login\":false}"), "%s", answer);
	implab_clock_zone(&offset_min, &dst);
	zassert_equal(offset_min, 60);
	zassert_equal(dst, IMPLAB_DST_EU);
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_USER);
	zassert_true(implab_clock_utc() - utc_of(2026, 7, 1, 10, 0) < 3, "%lld", (long long)implab_clock_utc());
	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"time\":\"2026-07-01T12:00:0"), "%s", answer);
	zassert_not_null(strstr(answer, "+02:00\",\"utc_offset_min\":60,\"dst\":\"eu\",\"name\":"), "%s", answer);
	implab_events_recent(recent, sizeof(recent));
	zassert_not_null(strstr(recent, "time_set"), "%s", recent);

	/* The browser's clock: seconds UTC, the zone as it is (empty fields), winter: UTC+1. */
	request("POST", SAVE, "mode=off&utc=1767225600&utc_offset_min=&dst=", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_true(implab_clock_utc() - 1767225600 < 3, "%lld", (long long)implab_clock_utc());
	zassert_equal(implab_clock_source(), IMPLAB_CLOCK_USER);
	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"time\":\"2026-01-01T01:00:0"), "%s", answer);
	zassert_not_null(strstr(answer, "+01:00\",\"utc_offset_min\":60,\"dst\":\"eu\",\"name\":"), "%s", answer);

	zassert_ok(implab_config_set_zone(0, IMPLAB_DST_NONE));
	page_off();
}

/* A reading of the data file: node @p node, at 12:mm of 2026-11-27 (+01:00), as Imp Nexus writes it. */
static size_t reading_line(char *buf, size_t size, uint16_t node, const char *quantity, int mm, int32_t value)
{
	struct implab_record r = {.seq = 1, .time = {2026, 11, 27, 12, mm, 0, true, 60}, .node = node, .value = value,
				  .decimals = 2};
	int n;

	snprintf(r.node_name, sizeof(r.node_name), "Shed");
	snprintf(r.sensor, sizeof(r.sensor), "i2c0-38");
	snprintf(r.quantity, sizeof(r.quantity), "%s", quantity);
	n = implab_record_format(&r, buf, size);
	zassert_true(n > 0);
	return (size_t)n;
}

/*
 * A node's chart from the card, as its Chart screen: 1 h from the data file of the day (1 min points), with the max
 * threshold and min, avg and max of the whole time; 24 h from the summaries (none here: no data); what is refused.
 * The clock is set here (Imp Nexus needs the time to know which files to read); with a PIN the login first.
 */
ZTEST(implab_web, test_node_chart)
{
	static char answer[4096];
	static char data[1024];
	static const struct implab_node_quantity list[] = {
		{.sensor = 0, .quantity = 0, .decimals = 2, .sensor_name = "i2c0-38", .name = "temperature"},
		{.sensor = 1, .quantity = 0, .decimals = 0, .sensor_name = "sys", .name = "uptime"},
	};
	uint8_t uuid[IMPLAB_IMPTALK_UUID_LEN] = {0x45, 0xe0};
	uint8_t key[IMPLAB_IMPTALK_KEY_LEN] = {1};
	struct implab_node_warnings w;
	char text[320];
	size_t len;
	uint16_t a;

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	zassert_ok(implab_nodes_add(uuid, key, list, ARRAY_SIZE(list), &a));
	zassert_ok(implab_nodes_warnings_get(a, &w));
	w.rules[0] = (struct implab_warning_rule){.above_on = true, .above = 2450, .hysteresis = 50};
	zassert_ok(implab_nodes_warnings_set(a, &w));
	page_on();

	/* Without the time it cannot know which files to read (only before test_time sets the clock). */
	snprintf(text, sizeof(text), "/local/v1/node/chart?id=%u&q=0", a);
	if (implab_clock_source() == IMPLAB_CLOCK_UNSET) {
		request("GET", text, "", NULL, answer, sizeof(answer));
		zassert_not_null(strstr(answer, "HTTP/1.1 409"), "%s", answer);
		zassert_not_null(strstr(answer, "{\"error\":\"time_not_set\"}"), "%s", answer);
	}

	/* 12:30:30 local: the chart of 1 h is 11:31 to 12:31. Two values in the minute 12:00, one at 12:10. */
	zassert_ok(implab_config_set_zone(60, IMPLAB_DST_NONE));
	zassert_ok(implab_clock_set_utc(utc_of(2026, 11, 27, 11, 30) + 30, IMPLAB_CLOCK_USER));
	len = snprintf(data, sizeof(data), "header\n");
	len += reading_line(&data[len], sizeof(data) - len, a, "temperature", 0, 2400);
	len += reading_line(&data[len], sizeof(data) - len, a, "temperature", 0, 2410);
	len += reading_line(&data[len], sizeof(data) - len, a + 1, "temperature", 5, 9900); /* another node */
	len += reading_line(&data[len], sizeof(data) - len, a, "relative_humidity", 5, 5000); /* another quantity */
	len += reading_line(&data[len], sizeof(data) - len, a, "temperature", 10, 2500);
	(void)fs_unlink(MNT "/IMPLAB/DATA/2026/20261127.CSV");
	put("DATA/2026/20261127.CSV", data);

	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	snprintf(text, sizeof(text), "{\"node_id\":%u,\"quantity\":\"temperature\",\"name\":\"Temperature\",\"unit\":"
		 "\" \xc2\xb0" "C\",\"decimals\":2,\"range\":\"1h\",\"start\":\"2026-11-27T11:31:00\",\"step_s\":60,"
		 "\"points\":60,\"above\":2450,\"below\":null,\"min\":2400,\"avg\":2437,\"max\":2500,\"values\":[", a);
	zassert_not_null(strstr(answer, text), "%s", answer);
	/* The points come in parts of 20: point 29 (12:00) both values, point 39 (12:10), the last one null. */
	zassert_not_null(strstr(answer, "null,null"), "%s", answer);
	zassert_not_null(strstr(answer, ",[2405,2400,2410],"), "%s", answer);
	zassert_not_null(strstr(answer, ",[2500,2500,2500]"), "%s", answer);
	zassert_not_null(strstr(answer, ",null]}"), "%s", answer);
	zassert_is_null(strstr(answer, "9900"), "not another node: %s", answer);
	zassert_is_null(strstr(answer, "5000"), "not another quantity: %s", answer);

	/* 24 h: from the summaries; today's has none here, so no data (the values of the day are in its summaries). */
	snprintf(text, sizeof(text), "/local/v1/node/chart?id=%u&q=0&range=24h", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "\"range\":\"24h\",\"start\":\"2026-11-26T12:45:00\",\"step_s\":900,\"points\":96,"
				"\"above\":2450,\"below\":null,\"min\":null,\"avg\":null,\"max\":null,\"values\":["),
			 "%s", answer);

	/* What is refused: the uptime has no chart (a counter), a quantity not of the node, a range not known. */
	snprintf(text, sizeof(text), "/local/v1/node/chart?id=%u&q=1", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "q");
	snprintf(text, sizeof(text), "/local/v1/node/chart?id=%u&q=2", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "q");
	snprintf(text, sizeof(text), "/local/v1/node/chart?id=%u", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "q");
	snprintf(text, sizeof(text), "/local/v1/node/chart?id=%u&q=0&range=2h", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_bad_field(answer, "range");
	request("GET", "/local/v1/node/chart?id=999&q=0", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);

	/* With a PIN: the login first. */
	zassert_ok(implab_pin_set("2468"));
	snprintf(text, sizeof(text), "/local/v1/node/chart?id=%u&q=0", a);
	request("GET", text, "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);

	zassert_ok(implab_pin_remove());
	zassert_ok(implab_nodes_remove(a));
	zassert_ok(implab_config_set_zone(0, IMPLAB_DST_NONE));
	zassert_ok(fs_unlink(MNT "/IMPLAB/DATA/2026/20261127.CSV"));
	put("DATA/2026/20261127.CSV", "seq,time\n1,2\n"); /* as test_web_start() */
	page_off();
}

/* The setup mode: the settings without a login, no files, Finish (include/implab/setup.h). */
ZTEST(implab_web, test_setup_mode)
{
	static char answer[2048];
	char token[IMPLAB_WEB_TOKEN_TEXT];
	int64_t now = k_uptime_get();

	zassert_ok(implab_pin_set("4829"));
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	page_on();

	/* BOOT held for 5 s. */
	implab_setup_tick(true, now);
	implab_setup_tick(true, now + IMPLAB_SETUP_HOLD_MS);
	zassert_true(implab_setup_active());

	request("GET", "/local/v1/session", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"access\":\"setup\",\"setup_s\":"), "%s", answer);
	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "no login: %s", answer);
	zassert_not_null(strstr(answer, "\"pin\":true,"), "%s", answer);
	/* A new PIN in the setup mode: no session to end, so no login. */
	request("POST", SAVE, "mode=client&ssid=Home&password=&pin=1357", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"saved\":true,\"login\":false}"), "%s", answer);
	zassert_equal(implab_config_wifi_mode(), IMPLAB_WIFI_MODE_CLIENT);

	/* Only the settings: not the card's files. */
	request("GET", "/local/v1/files", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 403"), "%s", answer);
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("GET", "/local/v1/file?path=EVENTS.CSV", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 403"), "%s", answer);
	/* Nor Info and the logs. */
	request("GET", "/local/v1/info", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("GET", "/local/v1/seclog", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("GET", "/local/v1/recent/events", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	/* Nor the nodes. */
	request("GET", "/local/v1/nodes", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("GET", "/local/v1/node?id=1", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	/* Nor a node's history or chart, nor the warnings. */
	request("GET", "/local/v1/node/history?id=1", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("GET", "/local/v1/node/chart?id=1&q=0", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("GET", "/local/v1/warnings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 403"), "%s", answer);
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	/* Nor renaming or forgetting a node, nor adding one: the open network without a login is for the settings only. */
	request("POST", "/local/v1/node/name", "id=1&name=Shed", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("POST", "/local/v1/node/forget", "id=1", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("POST", "/local/v1/node/command", "id=1&command=ping", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("POST", "/local/v1/node/warnings", "id=1&no_data_n=2", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("POST", "/local/v1/node/move", "id=1&dir=1", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("GET", "/local/v1/join", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);
	request("POST", "/local/v1/join/open", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 403"), "%s", answer);
	zassert_not_null(strstr(answer, "{\"error\":\"setup\"}"), "%s", answer);

	/* Finish: with the header, like every change. */
	write_header = "";
	request("POST", "/local/v1/setup/end", "", NULL, answer, sizeof(answer));
	write_header = "X-Implab: 1\r\n";
	zassert_not_null(strstr(answer, "HTTP/1.1 403"), "%s", answer);
	zassert_true(implab_setup_active());
	request("POST", "/local/v1/setup/end", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
	zassert_false(implab_setup_active());

	/* Over: the login again, and Finish is gone. */
	request("GET", "/local/v1/session", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "{\"access\":\"login\"}"), "%s", answer);
	request("GET", "/local/v1/settings", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	request("POST", "/local/v1/setup/end", "", NULL, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 401"), "%s", answer);
	login("pin=1357", token);
	request("POST", "/local/v1/setup/end", "", token, answer, sizeof(answer));
	zassert_not_null(strstr(answer, "HTTP/1.1 404"), "%s", answer);
	zassert_not_null(strstr(answer, "{\"error\":\"not_setup\"}"), "%s", answer);

	zassert_ok(implab_pin_remove());
	zassert_ok(implab_config_set_wifi_mode(IMPLAB_WIFI_MODE_OFF));
	page_off();
}

/* A TLS connection to the page (the test does not check the certificate); -errno if none. */
static int connect_page(void)
{
	struct net_sockaddr_in addr = {.sin_family = NET_AF_INET, .sin_port = net_htons(CONFIG_IMPLAB_WEB_PORT)};
	int verify = ZSOCK_TLS_PEER_VERIFY_NONE;
	int fd = zsock_socket(NET_AF_INET, NET_SOCK_STREAM, NET_IPPROTO_TLS_1_2);
	int ret;

	if (fd < 0) {
		return -errno;
	}
	zsock_inet_pton(NET_AF_INET, "127.0.0.1", &addr.sin_addr);
	if (zsock_setsockopt(fd, ZSOCK_SOL_TLS, ZSOCK_TLS_PEER_VERIFY, &verify, sizeof(verify)) != 0 ||
	    zsock_connect(fd, (struct net_sockaddr *)&addr, sizeof(addr)) != 0) {
		ret = -errno;
		zsock_close(fd);
		return ret;
	}
	return fd;
}

/*
 * A client that stops reading in the middle of a download (a browser in the background, a phone gone) must not
 * block the page for everyone: the server has one thread, and its send waits for the client. Another client gets
 * its answer within a bounded time (doc/security.en.md, "Mechanisms on the device", the local page).
 */
ZTEST(implab_web, test_stalled_client)
{
	static char big[32 * 1024 + 1];
	static const char get[] = "GET /local/v1/file?path=LOG/LOG1.LOG HTTP/1.1\r\nHost: implab\r\n\r\n";
	static const char ask[] = "GET /local/v1/session HTTP/1.1\r\nHost: implab\r\nConnection: close\r\n\r\n";
	struct zsock_timeval wait = {.tv_sec = 5};
	char answer[256];
	bool served = false;

	if (implab_pin_is_set()) {
		zassert_ok(implab_pin_remove());
	}
	for (size_t i = 0; i + 1 < sizeof(big); i++) {
		big[i] = (i % 64 == 63) ? '\n' : 'x';
	}
	put("LOG/LOG1.LOG", big);
	page_on();

	/* A: the download starts, then A reads nothing more and keeps the connection open. */
	int a = connect_page();
	bool began = a >= 0 && zsock_send(a, get, sizeof(get) - 1, 0) == sizeof(get) - 1 &&
		     zsock_setsockopt(a, ZSOCK_SOL_SOCKET, ZSOCK_SO_RCVTIMEO, &wait, sizeof(wait)) == 0 &&
		     zsock_recv(a, answer, sizeof(answer), 0) > 0;

	/* B: tries again and again; it must be served while A still holds its connection. */
	int64_t end = k_uptime_get() + 45 * MSEC_PER_SEC;

	while (began && !served && k_uptime_get() < end) {
		int b = connect_page();

		if (b < 0) {
			k_msleep(500);
			continue;
		}
		int n = -1;

		if (zsock_setsockopt(b, ZSOCK_SOL_SOCKET, ZSOCK_SO_RCVTIMEO, &wait, sizeof(wait)) == 0 &&
		    zsock_send(b, ask, sizeof(ask) - 1, 0) == sizeof(ask) - 1) {
			n = zsock_recv(b, answer, sizeof(answer) - 1, 0);
		}
		served = n > 0;
		if (served) {
			answer[n] = '\0';
		}
		zsock_close(b);
	}
	/* Tidied up before the check: the card is shared with the other suites (the file list of test_lists). */
	if (a >= 0) {
		zsock_close(a);
	}
	k_msleep(500);
	page_off();
	zassert_ok(fs_unlink(MNT "/IMPLAB/LOG/LOG1.LOG"));
	zassert_true(began, "the download of A began (A: %d)", a);
	zassert_true(served, "a client that stops reading blocked the page for 45 s (no send timeout)");
	zassert_not_null(strstr(answer, "HTTP/1.1 200"), "%s", answer);
}

ZTEST_SUITE(implab_web, NULL, test_web_start, NULL, NULL, NULL);
#endif
