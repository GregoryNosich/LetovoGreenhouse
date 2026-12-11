#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

enum wl_status_t { WL_IDLE_STATUS, WL_NO_SSID_AVAIL, WL_CONNECTED, WL_CONNECT_FAILED, WL_DISCONNECTED };
enum wifi_auth_mode_t {
  WIFI_AUTH_OPEN, WIFI_AUTH_WPA2_PSK, WIFI_AUTH_WPA_WPA2_PSK,
  WIFI_AUTH_WPA3_PSK, WIFI_AUTH_WPA2_WPA3_PSK, WIFI_AUTH_WPA2_ENTERPRISE
};
enum wpa2_auth_method_t { WPA2_AUTH_PEAP };
constexpr int WIFI_SCAN_RUNNING = -1, WIFI_SCAN_FAILED = -2;
inline uint32_t fakeNow = 0;
inline uint32_t millis() { return fakeNow; }
inline struct FakeSerial {
  void println(const char *) {}
  void printf(const char *, ...) {}
} Serial;

struct FakeEap {
  bool enabled = false, skipTime = true;
  bool useDefaultBundle = true;
  std::string server, ca, identity, username, password;
  std::string rejectedServer;
  int resets = 0, resetError = 0;
};
inline FakeEap eap;

struct FakeAP {
  std::string ssid;
  wifi_auth_mode_t security;
  int32_t rssi;
  int32_t channel = 6;
  std::array<uint8_t, 6> bssid = {};
};

struct FakeAttempt {
  std::string ssid, password;
  bool enterprise;
  FakeEap settings;
  int32_t channel;
  std::array<uint8_t, 6> bssid;
};

struct FakeWiFi {
  FakeWiFi &STA = *this;
  wl_status_t link = WL_DISCONNECTED;
  std::vector<FakeAP> aps;
  std::vector<FakeAttempt> attempts;
  bool scanReady = false, scanFails = false, connectFails = false;
  int scans = 0;

  void reset() {
    link = WL_DISCONNECTED;
    aps.clear(); attempts.clear();
    scanReady = scanFails = connectFails = false;
    scans = 0; fakeNow = 0; eap = {};
  }
  wl_status_t status() { return link; }
  bool disconnect() { link = WL_DISCONNECTED; return true; }
  int scanNetworks(bool) { ++scans; return scanFails ? WIFI_SCAN_FAILED : WIFI_SCAN_RUNNING; }
  int scanComplete() { return scanReady ? int(aps.size()) : WIFI_SCAN_RUNNING; }
  void scanDelete() { aps.clear(); scanReady = false; }
  std::string SSID(int i) { return aps.at(i).ssid; }
  wifi_auth_mode_t encryptionType(int i) { return aps.at(i).security; }
  int32_t RSSI(int i) { return aps.at(i).rssi; }
  int32_t channel(int i) { return aps.at(i).channel; }
  uint8_t *BSSID(int i) { return aps.at(i).bssid.data(); }

  bool record(const char *ssid, const char *password, bool enterprise,
              int32_t channel, const uint8_t *bssid) {
    FakeAttempt attempt{ssid, password, enterprise, eap, channel, {}};
    for (int i = 0; i < 6; ++i) attempt.bssid[i] = bssid[i];
    attempts.push_back(attempt);
    return !connectFails;
  }
  bool connect(const char *ssid, const char *password, int32_t channel, const uint8_t *bssid) {
    return record(ssid, password, false, channel, bssid);
  }
  bool connect(const char *ssid, wpa2_auth_method_t, const char *identity,
               const char *username, const char *password, const char *ca,
               const char *, const char *, int, int32_t channel, const uint8_t *bssid) {
    eap.enabled = true;
    eap.identity = identity; eap.username = username;
    eap.password = password; eap.ca = ca ? ca : "";
    return record(ssid, password, true, channel, bssid);
  }
};
inline FakeWiFi WiFi;
