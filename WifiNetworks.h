#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

struct WifiNetwork {
  const char *ssid;
  const char *password;
  const char *username = "";
  const char *identity = "";
  const char *server = "";
  const char *ca = "";

  bool enterprise() const { return username[0] != '\0'; }
  bool configured() const {
    return ssid[0] && (!enterprise() || ca[0] || !server[0]);
  }
};

enum class WifiSecurity { Open, Personal, Enterprise };

template <size_t Count>
class WifiSelection {
 public:
  struct Candidate {
    bool available = false, tried = false;
    int32_t rssi = -128, channel = 0;
    uint8_t bssid[6] = {};
  };

  explicit WifiSelection(const WifiNetwork (&networks)[Count]) : networks(networks) {
    static_assert(Count > 0, "Add at least one Wi-Fi network");
  }

  void reset() {
    for (auto &candidate : candidates) candidate = {};
  }

  void observe(const char *ssid, WifiSecurity security, int32_t rssi,
               int32_t channel, const uint8_t *bssid) {
    for (size_t i = 0; i < Count; ++i) {
      const auto &network = networks[i];
      const auto expected = network.enterprise() ? WifiSecurity::Enterprise
          : network.password[0] ? WifiSecurity::Personal : WifiSecurity::Open;
      if (!network.configured() || expected != security || strcmp(network.ssid, ssid)) continue;
      auto &candidate = candidates[i];
      if (candidate.available && candidate.rssi >= rssi) continue;
      candidate.available = true;
      candidate.rssi = rssi;
      candidate.channel = channel;
      memcpy(candidate.bssid, bssid, sizeof(candidate.bssid));
    }
  }

  int next() {
    int best = -1;
    for (size_t i = 0; i < Count; ++i) {
      const auto &candidate = candidates[i];
      if (candidate.available && !candidate.tried &&
          (best < 0 || candidate.rssi > candidates[best].rssi)) best = int(i);
    }
    if (best >= 0) candidates[best].tried = true;
    return best;
  }

  const Candidate &get(size_t index) const { return candidates[index]; }

 private:
  const WifiNetwork (&networks)[Count];
  Candidate candidates[Count];
};
