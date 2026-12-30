/* TLS transport that resumes sessions across deep sleep for esp32-weather-epd.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * The read/write/poll return conventions follow what ESP-IDF's HTTP client
 * expects from its own transport (tcp_transport/transport_ssl.c,
 * Copyright Espressif Systems (Shanghai) CO LTD, Apache-2.0).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

// The resumption check below compares the TLS 1.2 master secrets of two
// mbedtls_ssl_session objects, which mbedTLS exposes only through
// MBEDTLS_PRIVATE(). Must precede every mbedTLS include.
#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include "tls_session_transport.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#include <sdkconfig.h>
#include <sys/select.h>

#include "logger.h"
#include "tls_session_cache.h"

#if CONFIG_ESP_HTTP_CLIENT_ENABLE_CUSTOM_TRANSPORT && CONFIG_ESP_TLS_CLIENT_SESSION_TICKETS

#include <esp_tls.h>
#include <esp_tls_errors.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/ssl.h>

namespace {

struct TlsSessionTransport {
  esp_tls_t *tls = nullptr;
  int socket = -1;
  esp_err_t (*crtBundleAttach)(void *conf) = nullptr;
};

// Handshakes completed by this transport since boot, and how many of them
// resumed a cached session.
std::atomic<uint32_t> handshakeCount{0};
std::atomic<uint32_t> resumedHandshakeCount{0};

TlsSessionTransport *contextOf(esp_transport_handle_t transport) {
  return static_cast<TlsSessionTransport *>(esp_transport_get_context_data(transport));
}

void closeConnection(TlsSessionTransport &context) {
  if (context.tls != nullptr) {
    esp_tls_conn_destroy(context.tls);
    context.tls = nullptr;
  }
  context.socket = -1;
}

/* Rebuild the session cached under `key`, or return nullptr. The caller
 * releases it with esp_tls_free_client_session(). `generation` receives the
 * generation of the cache entry that was read, 0 if there was none: this
 * connection may drop that entry, but not one stored after it by the other
 * fetch worker.
 */
esp_tls_client_session_t *loadCachedSession(uint32_t key, uint32_t &generation) {
  // On the heap: this runs on a fetch worker right before the handshake, whose
  // elliptic-curve code needs the stack.
  std::vector<uint8_t> blob(TLS_SESSION_CACHE_MAX_BYTES);
  const size_t length = tlsSessionCacheLoad(key, blob.data(), blob.size(), &generation);
  if (length == 0) {
    return nullptr;
  }
  auto *session = static_cast<esp_tls_client_session_t *>(calloc(1, sizeof(esp_tls_client_session_t)));
  if (session != nullptr) {
    mbedtls_ssl_session_init(&session->saved_session);
    if (mbedtls_ssl_session_load(&session->saved_session, blob.data(), length) != 0) {
      // Stored by a build with a different mbedTLS configuration, or corrupt.
      esp_tls_free_client_session(session);
      session = nullptr;
      tlsSessionCacheForget(key, generation);
    }
  }
  mbedtls_platform_zeroize(blob.data(), blob.size());
  return session;
}

/* Cache the session the handshake of `tls` ended with. Returns true if it
 * continues `offered`, i.e. the server resumed the offered session.
 * `generation` is the cache entry this connection read (see
 * loadCachedSession()), which goes if the new session cannot replace it.
 */
bool cacheNegotiatedSession(uint32_t key, esp_tls_t *tls, const esp_tls_client_session_t *offered,
                            uint32_t generation) {
  esp_tls_client_session_t *negotiated = esp_tls_get_client_session(tls);
  if (negotiated == nullptr) {
    tlsSessionCacheForget(key, generation);
    return false;
  }

  bool resumed = false;
#if !CONFIG_MBEDTLS_SSL_PROTO_TLS1_3
  // A resumed TLS 1.2 session keeps its master secret; a full handshake
  // derives a new one.
  if (offered != nullptr) {
    resumed = memcmp(negotiated->saved_session.MBEDTLS_PRIVATE(master), offered->saved_session.MBEDTLS_PRIVATE(master),
                     sizeof(negotiated->saved_session.MBEDTLS_PRIVATE(master))) == 0;
  }
#else
  (void) offered;
#endif

  std::vector<uint8_t> blob(TLS_SESSION_CACHE_MAX_BYTES);
  size_t length = 0;
  const int result = mbedtls_ssl_session_save(&negotiated->saved_session, blob.data(), blob.size(), &length);
  esp_tls_free_client_session(negotiated);
  if (result == 0) {
    tlsSessionCacheStore(key, blob.data(), length);
  } else {
    // Typically a session ticket too large for a cache slot.
    LOG_DEBUG("TLS session not cached (mbedTLS error -0x%04x)", static_cast<unsigned>(-result));
    tlsSessionCacheForget(key, generation);
  }
  mbedtls_platform_zeroize(blob.data(), blob.size());
  return resumed;
}

timeval *toTimeval(int timeoutMs, timeval &storage) {
  if (timeoutMs < 0) {
    return nullptr;  // wait without limit
  }
  storage.tv_sec = timeoutMs / 1000;
  storage.tv_usec = (timeoutMs % 1000) * 1000;
  return &storage;
}

int transportPollRead(esp_transport_handle_t transport, int timeoutMs) {
  TlsSessionTransport *context = contextOf(transport);
  if (context == nullptr || context->tls == nullptr || context->socket < 0) {
    return -1;
  }
  // Decrypted bytes may already be buffered while the socket has nothing new.
  const ssize_t buffered = esp_tls_get_bytes_avail(context->tls);
  if (buffered > 0) {
    return static_cast<int>(buffered);
  }
  fd_set readSet;
  fd_set errorSet;
  FD_ZERO(&readSet);
  FD_ZERO(&errorSet);
  FD_SET(context->socket, &readSet);
  FD_SET(context->socket, &errorSet);
  timeval timeout;
  const int ready = select(context->socket + 1, &readSet, nullptr, &errorSet, toTimeval(timeoutMs, timeout));
  // Pending data is read before an error reported together with it.
  if (ready > 0 && FD_ISSET(context->socket, &errorSet) && !FD_ISSET(context->socket, &readSet)) {
    return -1;
  }
  return ready;
}

int transportPollWrite(esp_transport_handle_t transport, int timeoutMs) {
  TlsSessionTransport *context = contextOf(transport);
  if (context == nullptr || context->tls == nullptr || context->socket < 0) {
    return -1;
  }
  fd_set writeSet;
  fd_set errorSet;
  FD_ZERO(&writeSet);
  FD_ZERO(&errorSet);
  FD_SET(context->socket, &writeSet);
  FD_SET(context->socket, &errorSet);
  timeval timeout;
  const int ready = select(context->socket + 1, nullptr, &writeSet, &errorSet, toTimeval(timeoutMs, timeout));
  if (ready > 0 && FD_ISSET(context->socket, &errorSet)) {
    return -1;
  }
  return ready;
}

int transportConnect(esp_transport_handle_t transport, const char *host, int port, int timeoutMs) {
  TlsSessionTransport *context = contextOf(transport);
  if (context == nullptr || host == nullptr) {
    return -1;
  }
  closeConnection(*context);

  const uint32_t key = tlsSessionCacheKey(host, port, context->crtBundleAttach != nullptr);
  uint32_t generation = 0;
  esp_tls_client_session_t *offered = loadCachedSession(key, generation);
  const bool sessionOffered = offered != nullptr;

  esp_tls_cfg_t config = {};
  config.timeout_ms = timeoutMs;
  config.crt_bundle_attach = context->crtBundleAttach;
  config.client_session = offered;

  const unsigned long start = millis();
  context->tls = esp_tls_init();
  bool connected = context->tls != nullptr &&
                   esp_tls_conn_new_sync(host, static_cast<int>(strlen(host)), port, &config, context->tls) == 1;
  if (connected && esp_tls_get_conn_sockfd(context->tls, &context->socket) != ESP_OK) {
    connected = false;
  }

  bool resumed = false;
  if (connected) {
    resumed = cacheNegotiatedSession(key, context->tls, offered, generation);
  } else {
    if (sessionOffered) {
      // Let the caller's retry start from a full handshake, unless the other
      // worker has stored a session for this server in the meantime.
      tlsSessionCacheForget(key, generation);
    }
    closeConnection(*context);
  }
  // The handshake copied the offered session; this copy is no longer needed.
  esp_tls_free_client_session(offered);
  offered = nullptr;

  if (!connected) {
    LOG_DEBUG("TLS %s: connection failed after %lu ms", host, millis() - start);
    return -1;
  }
  ++handshakeCount;
  if (resumed) {
    ++resumedHandshakeCount;
  }
  LOG_DEBUG("TLS %s: connected in %lu ms (%s)", host, millis() - start,
            resumed ? "session resumed" : (sessionOffered ? "session offered, full handshake" : "full handshake"));
  return 0;
}

int transportRead(esp_transport_handle_t transport, char *buffer, int length, int timeoutMs) {
  TlsSessionTransport *context = contextOf(transport);
  const int ready = transportPollRead(transport, timeoutMs);
  if (ready < 0) {
    return ERR_TCP_TRANSPORT_CONNECTION_FAILED;
  }
  if (ready == 0) {
    return ERR_TCP_TRANSPORT_CONNECTION_TIMEOUT;
  }
  const ssize_t result = esp_tls_conn_read(context->tls, buffer, static_cast<size_t>(length));
  if (result == ESP_TLS_ERR_SSL_WANT_READ || result == ESP_TLS_ERR_SSL_TIMEOUT) {
    return ERR_TCP_TRANSPORT_CONNECTION_TIMEOUT;
  }
  if (result == 0) {
    // Readable, yet nothing to read: the server closed the connection.
    return ERR_TCP_TRANSPORT_CONNECTION_CLOSED_BY_FIN;
  }
  return static_cast<int>(result);
}

int transportWrite(esp_transport_handle_t transport, const char *buffer, int length, int timeoutMs) {
  TlsSessionTransport *context = contextOf(transport);
  const int ready = transportPollWrite(transport, timeoutMs);
  if (ready <= 0) {
    return ready;
  }
  return static_cast<int>(esp_tls_conn_write(context->tls, buffer, static_cast<size_t>(length)));
}

int transportClose(esp_transport_handle_t transport) {
  TlsSessionTransport *context = contextOf(transport);
  if (context != nullptr) {
    closeConnection(*context);
  }
  return 0;
}

int transportDestroy(esp_transport_handle_t transport) {
  TlsSessionTransport *context = contextOf(transport);
  if (context != nullptr) {
    closeConnection(*context);
    delete context;
    esp_transport_set_context_data(transport, nullptr);
  }
  return 0;
}

/* True when `config` asks for nothing beyond what transportConnect() sets up:
 * certificate-bundle verification or none, default TLS version and addressing.
 */
bool supportsConfig(const esp_http_client_config_t &config) {
  return config.transport == nullptr && config.cert_pem == nullptr && config.client_cert_pem == nullptr &&
         config.client_key_pem == nullptr && !config.use_global_ca_store && !config.skip_cert_common_name_check &&
         config.common_name == nullptr && config.tls_version == ESP_HTTP_CLIENT_TLS_VER_ANY && !config.is_async &&
         !config.keep_alive_enable && config.if_name == nullptr && config.alpn_protos == nullptr &&
#if CONFIG_ESP_TLS_USE_DS_PERIPHERAL
         config.ds_data == nullptr &&
#endif
         // With this set, the HTTP client would treat any transport as its own TLS transport.
         !config.save_client_session && config.addr_type == HTTP_ADDR_TYPE_UNSPEC;
}

}  // namespace

esp_transport_handle_t tlsSessionTransportCreate(const String &url, const esp_http_client_config_t &config) {
  if (!url.startsWith("https://") || !supportsConfig(config)) {
    return nullptr;
  }
  auto *context = new (std::nothrow) TlsSessionTransport();
  if (context == nullptr) {
    return nullptr;
  }
  context->crtBundleAttach = config.crt_bundle_attach;

  esp_transport_handle_t transport = esp_transport_init();
  if (transport == nullptr) {
    delete context;
    return nullptr;
  }
  esp_transport_set_context_data(transport, context);
  esp_transport_set_func(transport, transportConnect, transportRead, transportWrite, transportClose, transportPollRead,
                         transportPollWrite, transportDestroy);
  return transport;
}

void tlsSessionTransportCounts(uint32_t &handshakes, uint32_t &resumed) {
  handshakes = handshakeCount.load();
  resumed = resumedHandshakeCount.load();
}

#else  // no custom-transport or session-ticket support in this build

esp_transport_handle_t tlsSessionTransportCreate(const String &, const esp_http_client_config_t &) { return nullptr; }

void tlsSessionTransportCounts(uint32_t &handshakes, uint32_t &resumed) {
  handshakes = 0;
  resumed = 0;
}

#endif
