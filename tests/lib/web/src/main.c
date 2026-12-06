/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Key and certificate of the local page (include/implab/webcert.h): made on empty flash, a valid
 * self-signed certificate that matches the key, the same after a restart, a new one on request.
 * With server.conf also the page itself (include/implab/web.h): fetched over TLS on loopback, gone when
 * the setting is off.
 */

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

#include <implab/web.h>

#include <implab/pin.h>
#include <implab/websession.h>

/*
 * One request over TLS from 127.0.0.1 (@p cookie: the token, or NULL); the whole answer, headers and body,
 * into @p buf. @return its length, or a negative errno if no connection was made.
 */
static int request(const char *method, const char *path, const char *body, const char *cookie, char *buf,
		   size_t size)
{
	static char text[256];
	struct net_sockaddr_in addr = {.sin_family = NET_AF_INET, .sin_port = net_htons(CONFIG_IMPLAB_WEB_PORT)};
	int verify = ZSOCK_TLS_PEER_VERIFY_NONE; /* the test does not check the certificate here: check_pair() does */
	int fd = zsock_socket(NET_AF_INET, NET_SOCK_STREAM, NET_IPPROTO_TLS_1_2);
	size_t len = 0;
	int ret;
	int n = snprintf(text, sizeof(text),
			 "%s %s HTTP/1.1\r\nHost: implab\r\nConnection: close\r\n%s%s%s"
			 "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: %u\r\n\r\n%s",
			 method, path, cookie != NULL ? "Cookie: implab=" : "", cookie != NULL ? cookie : "",
			 cookie != NULL ? "\r\n" : "", (unsigned int)strlen(body), body);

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
	static char answer[1024];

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
