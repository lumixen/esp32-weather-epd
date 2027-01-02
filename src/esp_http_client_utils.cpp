/* ESP-IDF HTTP client utilities for esp32-weather-epd.
 * Copyright (C) 2026  Max Bodaniuk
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

#include "esp_http_client_utils.h"

#include <WiFi.h>
#include <sdkconfig.h>
#include "_locale.h"
#include "display_utils.h"
#include "logger.h"
#include "tls_session_transport.h"

namespace {

constexpr int kHttpStatusOk = 200;
constexpr int kMaxAttempts = 3;
constexpr uint32_t kRetryDelayMs = 100;

/* Give an HTTPS request the transport that resumes the server's TLS session
 * from the previous wake. Returns the transport, which the caller destroys
 * after cleaning up the client, or nullptr when the client's own transport is
 * used.
 */
esp_transport_handle_t attachSessionTransport(const String &url, esp_http_client_config_t &config) {
#if CONFIG_ESP_HTTP_CLIENT_ENABLE_CUSTOM_TRANSPORT
  esp_transport_handle_t transport = tlsSessionTransportCreate(url, config);
  if (transport != nullptr) {
    config.transport = transport;
  }
  return transport;
#else
  (void) url;
  (void) config;
  return nullptr;
#endif
}

}  // namespace

static const char *localizedEspHttpPhrase(esp_err_t error) {
  switch (error) {
    case ESP_ERR_HTTP_CONNECT:
      return TXT_HTTPC_ERROR_CONNECTION_REFUSED;
    case ESP_ERR_HTTP_WRITE_DATA:
      return TXT_HTTPC_ERROR_SEND_PAYLOAD_FAILED;
    case ESP_ERR_HTTP_FETCH_HEADER:
      return TXT_HTTPC_ERROR_NO_HTTP_SERVER;
    case ESP_ERR_HTTP_INVALID_TRANSPORT:
      return TXT_HTTPC_ERROR_ENCODING;
    case ESP_ERR_HTTP_CONNECTING:
    case ESP_ERR_HTTP_EAGAIN:
    case ESP_ERR_HTTP_READ_TIMEOUT:
      return TXT_HTTPC_ERROR_READ_TIMEOUT;
    case ESP_ERR_HTTP_CONNECTION_CLOSED:
      return TXT_HTTPC_ERROR_CONNECTION_LOST;
    case ESP_ERR_HTTP_INCOMPLETE_DATA:
      return TXT_DESERIALIZATION_ERROR_INCOMPLETE_INPUT;
    case ESP_ERR_HTTP_NOT_MODIFIED:
      return TXT_HTTP_RESPONSE_304;
    case ESP_ERR_HTTP_RANGE_NOT_SATISFIABLE:
      return TXT_HTTP_RESPONSE_416;
    case ESP_ERR_NO_MEM:
      return TXT_HTTPC_ERROR_TOO_LESS_RAM;
    case ESP_ERR_INVALID_ARG:
      return TXT_DESERIALIZATION_ERROR_INVALID_INPUT;
    case ESP_ERR_HTTP_MAX_REDIRECT:
    case ESP_ERR_HTTP_REDIRECT_DOWNGRADE:
    case ESP_FAIL:
    default:
      return TXT_HTTPC_ERROR_CONNECTION_LOST;
  }
}

ProviderResult espHttpErrorResult(esp_err_t error) {
  const char *phrase = localizedEspHttpPhrase(error);
  LOG_WARNING("ESP-IDF HTTP error: %s (%s)", phrase, esp_err_to_name(error));
  return ProviderResult::error(phrase);
}

esp_err_t espHttpReadError(int result) {
  switch (result) {
    case -ESP_ERR_HTTP_MAX_REDIRECT:
    case -ESP_ERR_HTTP_CONNECT:
    case -ESP_ERR_HTTP_WRITE_DATA:
    case -ESP_ERR_HTTP_FETCH_HEADER:
    case -ESP_ERR_HTTP_INVALID_TRANSPORT:
    case -ESP_ERR_HTTP_CONNECTING:
    case -ESP_ERR_HTTP_EAGAIN:
    case -ESP_ERR_HTTP_CONNECTION_CLOSED:
    case -ESP_ERR_HTTP_NOT_MODIFIED:
    case -ESP_ERR_HTTP_RANGE_NOT_SATISFIABLE:
    case -ESP_ERR_HTTP_READ_TIMEOUT:
    case -ESP_ERR_HTTP_INCOMPLETE_DATA:
    case -ESP_ERR_HTTP_REDIRECT_DOWNGRADE:
      return static_cast<esp_err_t>(-result);
    case -1:
    default:
      return ESP_FAIL;
  }
}

ProviderResult espHttpGetWithRetry(const String &url, const String &sanitizedUrl, esp_http_client_config_t config,
                                   EspHttpResponseHandler handleResponse, EspHttpRequestConfigurator configureRequest) {
  LOG_INFO("%s: %s", TXT_ATTEMPTING_HTTP_REQ, sanitizedUrl.c_str());

  ProviderResult result;
  int status = 0;
  for (int attempt = 0; !result.isOk() && attempt < kMaxAttempts; ++attempt) {
    const wl_status_t connectionStatus = WiFi.status();
    if (connectionStatus != WL_CONNECTED) {
      // Keep the -512 offset private to the HTTP phrase table, matching the
      // Arduino HTTP retry helper's WiFi error behavior.
      return ProviderResult::error(getHttpResponsePhrase(-512 - static_cast<int>(connectionStatus)));
    }

    // esp_http_client_config_t contains pointers, so copy the caller's
    // options for each attempt but point the URL at the still-live String
    // owned by the caller.
    esp_http_client_config_t attemptConfig = config;
    attemptConfig.url = url.c_str();
    attemptConfig.method = HTTP_METHOD_GET;
    esp_transport_handle_t sessionTransport = attachSessionTransport(url, attemptConfig);

    esp_http_client_handle_t client = esp_http_client_init(&attemptConfig);
    bool opened = false;
    if (client == nullptr) {
      status = 0;
      result = espHttpErrorResult(ESP_FAIL);
    } else {
      if (configureRequest)
        configureRequest(client);

      const esp_err_t openError = esp_http_client_open(client, 0);
      if (openError != ESP_OK) {
        status = 0;
        result = espHttpErrorResult(openError);
      } else {
        opened = true;
        const int64_t headerResult = esp_http_client_fetch_headers(client);
        status = esp_http_client_get_status_code(client);
        // Some ESP-IDF versions report -1 for a valid chunked or
        // close-delimited response without Content-Length. Only treat a
        // negative header result as a failure when no usable HTTP status was
        // parsed; otherwise the status remains authoritative.
        if (status <= 0 && headerResult < 0) {
          const esp_err_t headerError =
              headerResult == -1 ? ESP_FAIL : espHttpReadError(static_cast<int>(headerResult));
          result = espHttpErrorResult(headerError);
        } else if (status != kHttpStatusOk) {
          result = ProviderResult::error(status > 0 ? getHttpResponsePhrase(status)
                                                    : localizedEspHttpPhrase(ESP_ERR_HTTP_FETCH_HEADER));
        } else if (!handleResponse) {
          result = espHttpErrorResult(ESP_ERR_INVALID_ARG);
        } else {
          result = handleResponse(client);
        }
      }

      if (opened) {
        esp_http_client_close(client);
      }
      esp_http_client_cleanup(client);
    }
    if (sessionTransport != nullptr) {
      // The client does not own a transport passed in through its config.
      esp_transport_destroy(sessionTransport);
    }

    LOG_INFO("%d %s", status, result.isOk() ? getHttpResponsePhrase(status) : result.detail().c_str());
    if (!result.isOk() && attempt + 1 < kMaxAttempts) {
      delay(kRetryDelayMs);
    }
  }

  return result;
}  // espHttpGetWithRetry

EspHttpClientSession::EspHttpClientSession(esp_http_client_config_t config) : config_(config) {}

EspHttpClientSession::~EspHttpClientSession() {
  handleChunk_ = nullptr;
  if (client_ != nullptr) {
    esp_http_client_cleanup(client_);
    client_ = nullptr;
  }
  if (sessionTransport_ != nullptr) {
    // The client does not own a transport passed in through its config.
    esp_transport_destroy(sessionTransport_);
    sessionTransport_ = nullptr;
  }
}

esp_err_t EspHttpClientSession::initialize(const String &url) {
  esp_http_client_config_t sessionConfig = config_;
  sessionConfig.url = url.c_str();
  sessionConfig.method = HTTP_METHOD_GET;
  sessionConfig.event_handler = &EspHttpClientSession::handleEvent;
  sessionConfig.user_data = this;
  sessionTransport_ = attachSessionTransport(url, sessionConfig);
  client_ = esp_http_client_init(&sessionConfig);
  if (client_ == nullptr && sessionTransport_ != nullptr) {
    esp_transport_destroy(sessionTransport_);
    sessionTransport_ = nullptr;
  }
  return client_ == nullptr ? ESP_FAIL : ESP_OK;
}

esp_err_t EspHttpClientSession::handleEvent(esp_http_client_event_t *event) {
  if (event == nullptr || event->event_id != HTTP_EVENT_ON_DATA || event->data == nullptr || event->data_len <= 0 ||
      event->client == nullptr || esp_http_client_get_status_code(event->client) != kHttpStatusOk) {
    return ESP_OK;
  }

  auto *session = static_cast<EspHttpClientSession *>(event->user_data);
  if (session != nullptr && session->handleChunk_) {
    session->handleChunk_(reinterpret_cast<const uint8_t *>(event->data), static_cast<size_t>(event->data_len));
  }
  return ESP_OK;
}

ProviderResult EspHttpClientSession::getWithRetry(const String &url, const String &sanitizedUrl,
                                                  EspHttpResponseResetHandler resetResponse,
                                                  EspHttpResponseChunkHandler handleChunk,
                                                  EspHttpResponseFinishHandler finishResponse,
                                                  EspHttpRequestConfigurator configureRequest) {
  LOG_INFO("%s: %s", TXT_ATTEMPTING_HTTP_REQ, sanitizedUrl.c_str());

  ProviderResult result;
  int status = 0;
  for (int attempt = 0; !result.isOk() && attempt < kMaxAttempts; ++attempt) {
    const wl_status_t connectionStatus = WiFi.status();
    if (connectionStatus != WL_CONNECTED) {
      handleChunk_ = nullptr;
      return ProviderResult::error(getHttpResponsePhrase(-512 - static_cast<int>(connectionStatus)));
    }

    if (resetResponse)
      resetResponse();
    handleChunk_ = handleChunk;

    esp_err_t setupError = ESP_OK;
    if (client_ == nullptr) {
      setupError = initialize(url);
    } else {
      setupError = esp_http_client_set_url(client_, url.c_str());
      if (setupError == ESP_OK)
        setupError = esp_http_client_set_method(client_, HTTP_METHOD_GET);
    }

    if (setupError != ESP_OK) {
      status = 0;
      result = espHttpErrorResult(setupError);
    } else {
      if (configureRequest)
        configureRequest(client_);

      const esp_err_t performError = esp_http_client_perform(client_);
      status = esp_http_client_get_status_code(client_);
      if (performError != ESP_OK) {
        result = status > 0 && status != kHttpStatusOk ? ProviderResult::error(getHttpResponsePhrase(status))
                                                       : espHttpErrorResult(performError);
        if (resetResponse)
          resetResponse();
        // A failed perform may leave unread bytes or the client state machine
        // mid-response. Drop that socket before retrying; successful requests
        // keep the connection open for the next URL in this session.
        esp_http_client_close(client_);
        esp_http_client_clear_response_buffer(client_);
      } else if (status != kHttpStatusOk) {
        result = ProviderResult::error(status > 0 ? getHttpResponsePhrase(status)
                                                  : localizedEspHttpPhrase(ESP_ERR_HTTP_FETCH_HEADER));
      } else if (!finishResponse) {
        if (resetResponse)
          resetResponse();
        result = espHttpErrorResult(ESP_ERR_INVALID_ARG);
      } else {
        result = finishResponse();
      }
    }

    handleChunk_ = nullptr;
    LOG_INFO("%d %s", status, result.isOk() ? getHttpResponsePhrase(status) : result.detail().c_str());
    if (!result.isOk() && attempt + 1 < kMaxAttempts)
      delay(kRetryDelayMs);
  }

  return result;
}  // EspHttpClientSession::getWithRetry
