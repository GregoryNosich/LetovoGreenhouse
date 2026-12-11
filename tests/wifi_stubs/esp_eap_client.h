#pragma once
#include "WiFi.h"
using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0, ESP_ERR_INVALID_STATE = 1, ESP_ERR_INVALID_ARG = 2;
inline const char *esp_err_to_name(int) { return "test error"; }
inline esp_err_t esp_wifi_sta_enterprise_disable() {
  ++eap.resets;
  if (eap.resetError) return eap.resetError;
  eap.enabled = false;
  return ESP_OK;
}
inline void esp_eap_client_clear_identity() { eap.identity.clear(); }
inline void esp_eap_client_clear_username() { eap.username.clear(); }
inline void esp_eap_client_clear_password() { eap.password.clear(); }
inline void esp_eap_client_clear_ca_cert() { eap.ca.clear(); }
inline esp_err_t esp_eap_client_use_default_cert_bundle(bool use) {
  eap.useDefaultBundle = use;
  return ESP_OK;
}
inline esp_err_t esp_eap_client_set_domain_name(const char *server) {
  if (server && eap.rejectedServer == server) return ESP_ERR_INVALID_ARG;
  eap.server = server ? server : "";
  return ESP_OK;
}
inline esp_err_t esp_eap_client_set_disable_time_check(bool skip) {
  eap.skipTime = skip;
  return ESP_OK;
}
