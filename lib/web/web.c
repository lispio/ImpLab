/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The local page (see include/implab/web.h). The Zephyr HTTP server runs in its own thread; this file
 * gives it the service (HTTPS, one connection), the page and the TLS credentials, and starts and stops it.
 * The credentials point to the key and certificate kept by lib/web/webcert.c (not copied), so they are
 * removed before a new certificate is made.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/hostname.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/tls_credentials.h>
#include <zephyr/sys/util.h>

#include <implab/config.h>
#include <implab/errors.h>
#include <implab/events.h>
#include <implab/pin.h>
#include <implab/web.h>
#include <implab/webcert.h>

#if defined(CONFIG_IMPLAB_WEB_PROBE)
#include <zephyr/net/net_pkt.h>
#include <zephyr/sys/sys_heap.h>
/* Zephyr's malloc heap statistics (lib/libc/common/include/sys_malloc.h, not a public header). */
int malloc_runtime_stats_get(struct sys_memory_stats *stats);
#endif

LOG_MODULE_REGISTER(implab_web, LOG_LEVEL_INF);

#define SEC_TAG 0x494c0001 /* "IL" 1: the local page */

static const sec_tag_t sec_tags[] = {SEC_TAG};
static uint16_t port = CONFIG_IMPLAB_WEB_PORT;

/*
 * The listening socket with a send timeout. The server has one thread and its send waits for the client: a
 * client that stops reading (a browser in the background, a phone gone; TCP probes a zero window for ever)
 * blocked the page for everyone (tests/lib/web, test_stalled_client). With the timeout a send without any progress
 * for CONFIG_IMPLAB_WEB_SEND_TIMEOUT_S fails, the server closes that connection and serves the next. A slow client
 * that still reads keeps its connection. Zephyr copies the TLS options of the listening socket, this timeout among
 * them, to every connection it accepts (tls_clone()).
 */
static int create_socket(const struct http_service_desc *svc, int af, int proto)
{
	struct zsock_timeval timeout = {.tv_sec = CONFIG_IMPLAB_WEB_SEND_TIMEOUT_S};
	int fd = zsock_socket(af, NET_SOCK_STREAM, proto);

	ARG_UNUSED(svc);
	if (fd >= 0 && zsock_setsockopt(fd, ZSOCK_SOL_SOCKET, ZSOCK_SO_SNDTIMEO, &timeout, sizeof(timeout)) != 0) {
		int err = errno;

		zsock_close(fd);
		errno = err;
		return -1;
	}
	return fd;
}

static const struct http_service_config service_config = {.socket_create = create_socket};

/* One connection at a time (backlog 1): fewer resources, and no second visitor meanwhile. */
HTTPS_SERVICE_DEFINE(implab_web_service, NULL, &port, 1, 1, NULL, NULL, &service_config, sec_tags,
		     sizeof(sec_tags));

static const char *firmware = "";
static bool credentials;
static bool running;
static K_MUTEX_DEFINE(lock);

/* The page (lib/web/page.html): the same for everyone, it only calls the API (api.c). */
static const uint8_t page[] = {
#include "implab_web_page.html.inc"
};

static struct http_resource_detail_static page_detail = {
	.common = {
		.type = HTTP_RESOURCE_TYPE_STATIC,
		.bitmask_of_supported_http_methods = BIT(HTTP_GET),
		.content_type = "text/html",
	},
	.static_data = page,
	.static_data_len = sizeof(page),
};

HTTP_RESOURCE_DEFINE(implab_web_page, implab_web_service, "/", &page_detail);

/* The certificate (made the first time) as the server's TLS credentials. */
static int add_credentials(void)
{
	size_t cert_len, key_len;
	const uint8_t *cert;
	const uint8_t *key;
	int err;

	if (credentials) {
		return 0;
	}
	err = implab_webcert_init();
	cert = implab_webcert_cert(&cert_len);
	key = implab_webcert_key(&key_len);
	if (err != 0 || cert == NULL || key == NULL) {
		return err != 0 ? err : -ENOENT;
	}
	err = tls_credential_add(SEC_TAG, TLS_CREDENTIAL_PUBLIC_CERTIFICATE, cert, cert_len);
	if (err == 0) {
		err = tls_credential_add(SEC_TAG, TLS_CREDENTIAL_PRIVATE_KEY, key, key_len);
		if (err != 0) {
			tls_credential_delete(SEC_TAG, TLS_CREDENTIAL_PUBLIC_CERTIFICATE);
		}
	}
	credentials = err == 0;
	return err;
}

static void remove_credentials(void)
{
	if (credentials) {
		tls_credential_delete(SEC_TAG, TLS_CREDENTIAL_PRIVATE_KEY);
		tls_credential_delete(SEC_TAG, TLS_CREDENTIAL_PUBLIC_CERTIFICATE);
		credentials = false;
	}
}

/* With the lock held. */
static int apply_locked(void)
{
	/* Without a screen there is no switch: the page is the only way in (CONFIG_IMPLAB_WEB_ALWAYS_ON). */
	bool want = IS_ENABLED(CONFIG_IMPLAB_WEB_ALWAYS_ON) || implab_config_web();
	int err = 0;

	if (want && !running) {
		err = add_credentials();
		if (err == 0) {
			err = http_server_start();
		}
		running = err == 0;
		if (running) {
			char fp[IMPLAB_WEBCERT_FINGERPRINT_TEXT];

			LOG_INF("local page on, port %u", port);
			/* Not a secret (any browser that opens the page shows it): without a screen this is where to read it. */
			implab_webcert_fingerprint_text(fp, sizeof(fp));
			LOG_INF("certificate SHA-256 %s (compare it with the one the browser shows)", fp);
		} else {
			LOG_ERR("local page not started (%d)", err);
		}
	} else if (!want && running) {
		err = http_server_stop();
		running = false;
		LOG_INF("local page off");
	}
	return err;
}

#if defined(CONFIG_IMPLAB_WEB_PROBE)
#if defined(CONFIG_NET_BUF_POOL_USAGE) && defined(CONFIG_MEM_SLAB_TRACE_MAX_UTILIZATION)
#if defined(CONFIG_SYS_HEAP_RUNTIME_STATS) && K_HEAP_MEM_POOL_SIZE > 0
#define PROBE_KHEAP 1
extern struct k_heap _system_heap; /* the kernel heap (kernel/mempool.c): the Wi-Fi driver's buffers */
#endif
/* Measurement (step W3c): the network packets and buffers, their most used when it grew, and what is free now. */
static void probe_net(void)
{
	static uint32_t logged;
	struct k_mem_slab *rx, *tx;
	struct net_buf_pool *rx_data, *tx_data;
	uint32_t prx, ptx, brx, btx;

	net_pkt_get_info(&rx, &tx, &rx_data, &tx_data);
	prx = k_mem_slab_max_used_get(rx);
	ptx = k_mem_slab_max_used_get(tx);
	brx = net_buf_get_max_used(rx_data);
	btx = net_buf_get_max_used(tx_data);
	if (prx + ptx + brx + btx != logged) {
		LOG_INF("probe: net packets most used RX %u of %d, TX %u of %d; buffers RX %u of %d, TX %u of %d",
			prx, CONFIG_NET_PKT_RX_COUNT, ptx, CONFIG_NET_PKT_TX_COUNT, brx, CONFIG_NET_BUF_RX_COUNT,
			btx, CONFIG_NET_BUF_TX_COUNT);
		logged = prx + ptx + brx + btx;
	}

	/*
	 * What is free now, every 30 s (the 2026-12-02 board test: after a client left the own network no device
	 * got an address any more): a pool that stays empty shows.
	 */
	uint32_t kfree = 0;
#if defined(PROBE_KHEAP)
	struct sys_memory_stats kheap;

	if (sys_heap_runtime_stats_get(&_system_heap.heap, &kheap) == 0) {
		kfree = (uint32_t)kheap.free_bytes;
	}
#endif
	LOG_INF("probe: free now: net packets RX %u TX %u, buffers RX %u TX %u, kernel heap %u B",
		k_mem_slab_num_free_get(rx), k_mem_slab_num_free_get(tx), (unsigned int)atomic_get(&rx_data->avail_count),
		(unsigned int)atomic_get(&tx_data->avail_count), (unsigned int)kfree);
}
#else
static void probe_net(void)
{
}
#endif

/* Measurement (step W1d): the libc heap (mbedTLS's alone), logged when its most used grew; the network (W3c). */
static void probe(struct k_work *work)
{
	static size_t logged;
	struct sys_memory_stats heap;

	if (malloc_runtime_stats_get(&heap) == 0 && heap.max_allocated_bytes != logged) {
		LOG_INF("probe: libc heap (mbedTLS) %zu B in use, most used %zu B, free %zu B", heap.allocated_bytes,
			heap.max_allocated_bytes, heap.free_bytes);
		logged = heap.max_allocated_bytes;
	}
	probe_net();
	k_work_schedule(k_work_delayable_from_work(work), K_SECONDS(30));
}

static K_WORK_DELAYABLE_DEFINE(probe_work, probe);
#endif

int implab_web_init(const char *fw)
{
	firmware = fw != NULL ? fw : "";
#if defined(CONFIG_NET_HOSTNAME_DYNAMIC)
	char name[IMPLAB_CONFIG_DEVICE_NAME_MAX];

	/* implab-1a2b.local (mDNS), the same name as in the certificate. */
	implab_config_device_name(name, sizeof(name));
	if (net_hostname_set(name, strlen(name)) != 0) {
		LOG_WRN("network name not set");
	}
#endif
#if defined(CONFIG_IMPLAB_WEB_PROBE)
	k_work_schedule(&probe_work, K_SECONDS(30));
#endif
	return implab_web_apply();
}

const char *implab_web_firmware(void)
{
	return firmware;
}

int implab_web_set(bool on)
{
	if (on == implab_config_web()) {
		return implab_web_apply();
	}
	int err = implab_config_set_web(on);

	if (on) {
		/* Without a PIN the page is open to everyone in the network: E6904 (also a warning on Home). */
		implab_event_code(IMPLAB_EVENT_WEB_ENABLED, implab_pin_is_set() ? IMPLAB_SUCCESS : IMPLAB_ERROR_WEB_OPEN,
				  "auth=%s", implab_pin_is_set() ? "pin" : "none");
	} else {
		implab_event(IMPLAB_EVENT_WEB_DISABLED, NULL);
	}
	int applied = implab_web_apply();

	return err != 0 ? err : applied;
}

int implab_web_apply(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	int err = apply_locked();

	k_mutex_unlock(&lock);
	return err;
}

int implab_web_renew(void)
{
	int err = 0;

	k_mutex_lock(&lock, K_FOREVER);
	if (running) {
		http_server_stop();
		running = false;
	}
	remove_credentials();
	err = implab_webcert_renew();
	if (err == 0) {
		err = apply_locked();
	}
	k_mutex_unlock(&lock);
	return err;
}

bool implab_web_running(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool on = running;

	k_mutex_unlock(&lock);
	return on;
}
