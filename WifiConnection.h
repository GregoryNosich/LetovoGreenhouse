#pragma once
#include <WiFi.h>
#include <esp_eap_client.h>
#include "WifiNetworks.h"

template <size_t Count>
class WifiConnection {
 public:
  explicit WifiConnection(const WifiNetwork (&networks)[Count])
      : networks(networks), selection(networks) {}

  void run(bool timeTrusted) {
    const uint32_t now = millis();
    if (WiFi.status() == WL_CONNECTED) {
      wasConnected = true;
      connecting = false;
      return;
    }
    if (wasConnected) {
      wasConnected = false;
      selection.reset();
      nextScan = now;
    }
    if (connecting) {
      const uint32_t timeout = networks[selected].enterprise() ? 20000 : 10000;
      if (uint32_t(now - attemptStarted) < timeout) return;
      Serial.printf("Wi-Fi failed: %s\n", networks[selected].ssid);
      WiFi.disconnect();
      connecting = false;
      return;
    }
    if (scanning) {
      const int count = WiFi.scanComplete();
      if (count == WIFI_SCAN_RUNNING) return;
      scanning = false;
      for (int i = 0; i < count; ++i) {
        WifiSecurity security;
        switch (WiFi.encryptionType(i)) {
          case WIFI_AUTH_OPEN: security = WifiSecurity::Open; break;
          case WIFI_AUTH_WPA2_PSK:
          case WIFI_AUTH_WPA_WPA2_PSK:
          case WIFI_AUTH_WPA3_PSK:
          case WIFI_AUTH_WPA2_WPA3_PSK: security = WifiSecurity::Personal; break;
          case WIFI_AUTH_WPA2_ENTERPRISE: security = WifiSecurity::Enterprise; break;
          default: continue;
        }
        selection.observe(WiFi.SSID(i).c_str(), security, WiFi.RSSI(i),
                          WiFi.channel(i), WiFi.BSSID(i));
      }
      WiFi.scanDelete();
      nextScan = now + 5000;
    }
    const int best = selection.next();
    if (best >= 0) {
      selected = best;
      connecting = connect(timeTrusted);
      attemptStarted = millis();
      return;
    }
    if (int32_t(now - nextScan) >= 0) {
      selection.reset();
      Serial.println("Scanning configured Wi-Fi networks...");
      for (const auto &network : networks) {
        if (network.ssid[0] && !network.configured()) {
          Serial.printf("Wi-Fi skipped: %s (add CA or clear server)\n", network.ssid);
        }
      }
      scanning = WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING;
      if (!scanning) Serial.println("Wi-Fi scan failed");
      nextScan = now + 5000;
    }
  }

 private:
  bool connect(bool timeTrusted) {
    if (enterpriseEnabled) {
      const esp_err_t result = esp_wifi_sta_enterprise_disable();
      if (result != ESP_OK) {
        Serial.printf("Wi-Fi Enterprise reset error: %s\n", esp_err_to_name(result));
        return false;
      }
      enterpriseEnabled = false;
      esp_eap_client_clear_identity();
      esp_eap_client_clear_username();
      esp_eap_client_clear_password();
      esp_eap_client_clear_ca_cert();
      esp_eap_client_set_domain_name(nullptr);
    }
    const auto &network = networks[selected];
    const auto &candidate = selection.get(selected);
    Serial.printf("Connecting Wi-Fi: %s | signal=%ld dBm | %s\n", network.ssid,
                  static_cast<long>(candidate.rssi), network.enterprise() ? "PEAP" : "password");
    if (!network.enterprise()) {
      return WiFi.STA.connect(network.ssid, network.password, candidate.channel,
                              candidate.bssid);
    }

    const bool verifyCertificate = network.ca[0] != '\0';
    if (!verifyCertificate) {
      esp_eap_client_clear_ca_cert();
      Serial.println("Wi-Fi server certificate verification disabled");
    }
    esp_err_t result = esp_eap_client_use_default_cert_bundle(false);
    if (result == ESP_OK) {
      result = esp_eap_client_set_domain_name(network.server[0] ? network.server : nullptr);
    }
    if (result == ESP_OK) {
      // NTP needs Wi-Fi first.
      result = esp_eap_client_set_disable_time_check(!verifyCertificate || !timeTrusted);
    }
    if (result != ESP_OK) {
      Serial.printf("Wi-Fi Enterprise setup error: %s\n", esp_err_to_name(result));
      return false;
    }
    const char *identity = network.identity[0] ? network.identity : network.username;
    enterpriseEnabled = true;
    return WiFi.STA.connect(network.ssid, WPA2_AUTH_PEAP, identity, network.username,
                            network.password, verifyCertificate ? network.ca : nullptr,
                            nullptr, nullptr, -1,
                            candidate.channel, candidate.bssid);
  }

  const WifiNetwork (&networks)[Count];
  WifiSelection<Count> selection;
  bool scanning = false, connecting = false, wasConnected = false;
  bool enterpriseEnabled = false;
  int selected = -1;
  uint32_t nextScan = 0, attemptStarted = 0;
};
