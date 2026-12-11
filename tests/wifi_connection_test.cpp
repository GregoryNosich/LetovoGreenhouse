#include <cassert>
#include <iostream>
#include "../WifiConnection.h"

void strongestAndFailover() {
  WiFi.reset();
  constexpr WifiNetwork networks[] = {
    {"home", "home-pass"},
    {"school-one", "alice-pass", "alice", "", "radius.one", "CA-one"},
    {"school-two", "bob-pass", "bob", "anonymous", "radius.two", "CA-two"},
    {"incomplete", "pass", "login", "", "radius.incomplete"},
  };
  WifiConnection connection(networks);
  connection.run(false);
  connection.run(false);
  assert(WiFi.scans == 1 && WiFi.attempts.empty());
  WiFi.aps = {
    {"unknown", WIFI_AUTH_OPEN, -1},
    {"incomplete", WIFI_AUTH_WPA2_ENTERPRISE, -5},
    {"home", WIFI_AUTH_OPEN, -10},
    {"home", WIFI_AUTH_WPA2_PSK, -70, 1, {1}},
    {"home", WIFI_AUTH_WPA2_PSK, -50, 11, {2}},
    {"school-one", WIFI_AUTH_WPA2_ENTERPRISE, -30, 6, {3}},
    {"school-two", WIFI_AUTH_WPA2_ENTERPRISE, -40, 6, {4}},
  };
  WiFi.scanReady = true;
  WiFi.link = WL_CONNECT_FAILED; // Previous status must not cancel a new attempt.
  connection.run(false);
  assert(WiFi.attempts.size() == 1 && WiFi.aps.empty());
  const auto &first = WiFi.attempts.front();
  assert(first.ssid == "school-one" && first.settings.identity == "alice");
  assert(first.settings.server == "radius.one" && first.settings.ca == "CA-one");
  assert(first.settings.skipTime && first.bssid[0] == 3);
  fakeNow = 19999;
  connection.run(true);
  assert(WiFi.attempts.size() == 1);
  fakeNow = 20000;
  connection.run(true);
  connection.run(true);
  assert(WiFi.attempts.size() == 2);
  const auto &second = WiFi.attempts.back();
  assert(second.ssid == "school-two" && second.settings.identity == "anonymous");
  assert(second.settings.username == "bob" && second.password == "bob-pass");
  assert(second.settings.ca == "CA-two" && second.settings.server == "radius.two");
  assert(!second.settings.skipTime && eap.resets == 1);
  fakeNow = 40000;
  connection.run(true);
  connection.run(true);
  assert(WiFi.attempts.size() == 3);
  const auto &home = WiFi.attempts.back();
  assert(home.ssid == "home" && home.bssid[0] == 2 && home.channel == 11);
  assert(!home.settings.enabled && home.settings.username.empty());
  assert(home.settings.ca.empty() && home.settings.server.empty() && eap.resets == 2);
  WiFi.link = WL_CONNECTED;
  connection.run(true);
  fakeNow = 100000;
  connection.run(true);
  assert(WiFi.scans == 1 && WiFi.attempts.size() == 3);
  WiFi.link = WL_DISCONNECTED;
  connection.run(true);
  assert(WiFi.scans == 2);
  WiFi.aps = {{"home", WIFI_AUTH_WPA2_PSK, -20},
              {"school-one", WIFI_AUTH_WPA2_ENTERPRISE, -80}};
  WiFi.scanReady = true;
  connection.run(true);
  assert(WiFi.attempts.size() == 4 && WiFi.attempts.back().ssid == "home");
  fakeNow += 10000;
  connection.run(true);
  connection.run(true);
  assert(WiFi.attempts.size() == 5 && WiFi.attempts.back().ssid == "school-one");
  fakeNow += 20000;
  connection.run(true);
  connection.run(true);
  assert(WiFi.scans == 3); // Exhausted candidates trigger a fresh scan.
}

void emptyAndFailedScans() {
  WiFi.reset();
  constexpr WifiNetwork networks[] = {{"home", "pass"}};
  WifiConnection connection(networks);
  WiFi.scanFails = true;
  connection.run(false);
  fakeNow = 4999;
  connection.run(false);
  assert(WiFi.scans == 1);
  fakeNow = 5000;
  WiFi.scanFails = false;
  connection.run(false);
  WiFi.scanReady = true;
  connection.run(false);
  fakeNow = 9999;
  connection.run(false);
  assert(WiFi.scans == 2 && WiFi.attempts.empty());
  fakeNow = 10000;
  connection.run(false);
  assert(WiFi.scans == 3);
}

void selectionAndTrustFailures() {
  constexpr WifiNetwork networks[] = {{"home", "pass"}, {"guest", ""}};
  const uint8_t bssid[6] = {5};
  WifiSelection selection(networks);
  selection.observe("home", WifiSecurity::Open, -1, 1, bssid);
  selection.observe("guest", WifiSecurity::Open, -50, 1, bssid);
  selection.observe("home", WifiSecurity::Personal, -50, 1, bssid);
  assert(selection.next() == 0 && selection.next() == 1 && selection.next() == -1);
  selection.reset();
  assert(selection.next() == -1);

  WiFi.reset();
  constexpr WifiNetwork mixed[] = {
    {"school", "pass", "login", "", "radius.school", "CA"}, {"home", "pass"},
  };
  WifiConnection connection(mixed);
  connection.run(false);
  WiFi.aps = {{"school", WIFI_AUTH_WPA2_ENTERPRISE, -20},
              {"home", WIFI_AUTH_WPA2_PSK, -40}};
  WiFi.scanReady = true;
  eap.rejectedServer = "radius.school";
  connection.run(false);
  connection.run(false);
  assert(WiFi.attempts.size() == 1 && WiFi.attempts.back().ssid == "home");

  WiFi.reset();
  WifiConnection protectedConnection(mixed);
  protectedConnection.run(false);
  WiFi.aps = {{"school", WIFI_AUTH_WPA2_ENTERPRISE, -20},
              {"home", WIFI_AUTH_WPA2_PSK, -40}};
  WiFi.scanReady = true;
  protectedConnection.run(false);
  eap.resetError = ESP_ERR_INVALID_STATE;
  fakeNow = 20000;
  protectedConnection.run(false);
  protectedConnection.run(false);
  assert(WiFi.attempts.size() == 1 && eap.enabled); // Never reuse EAP for a personal network.
}

void optionalServerValidation() {
  WiFi.reset();
  constexpr WifiNetwork networks[] = {
    {"verified", "pass-one", "alice", "", "radius.one", "CA-one"},
    {"simple", "pass-two", "bob"},
    {"ca-only", "pass-three", "carol", "", "", "CA-three"},
  };
  WifiConnection connection(networks);
  connection.run(true);
  WiFi.aps = {{"verified", WIFI_AUTH_WPA2_ENTERPRISE, -20},
              {"simple", WIFI_AUTH_WPA2_ENTERPRISE, -30},
              {"ca-only", WIFI_AUTH_WPA2_ENTERPRISE, -40}};
  WiFi.scanReady = true;
  connection.run(true);
  assert(WiFi.attempts.size() == 1);
  assert(WiFi.attempts.back().settings.ca == "CA-one");
  assert(WiFi.attempts.back().settings.server == "radius.one");
  assert(!WiFi.attempts.back().settings.useDefaultBundle);
  assert(!WiFi.attempts.back().settings.skipTime);
  fakeNow = 20000;
  connection.run(true);
  connection.run(true);
  assert(WiFi.attempts.size() == 2);
  const auto &simple = WiFi.attempts.back();
  assert(simple.ssid == "simple" && simple.password == "pass-two");
  assert(simple.settings.username == "bob" && simple.settings.identity == "bob");
  assert(simple.settings.ca.empty() && simple.settings.server.empty());
  assert(!simple.settings.useDefaultBundle && simple.settings.skipTime);
  fakeNow = 40000;
  connection.run(true);
  connection.run(true);
  assert(WiFi.attempts.size() == 3);
  const auto &caOnly = WiFi.attempts.back();
  assert(caOnly.settings.ca == "CA-three" && caOnly.settings.server.empty());
  assert(!caOnly.settings.useDefaultBundle && !caOnly.settings.skipTime);

  WiFi.reset();
  constexpr WifiNetwork plain[] = {{"simple", "pass", "login"}};
  WifiConnection firstConnection(plain);
  eap.ca = "stale CA";
  eap.server = "stale server";
  firstConnection.run(false);
  WiFi.aps = {{"simple", WIFI_AUTH_WPA2_ENTERPRISE, -40}};
  WiFi.scanReady = true;
  firstConnection.run(false);
  assert(WiFi.attempts.size() == 1);
  assert(eap.ca.empty() && eap.server.empty() && !eap.useDefaultBundle);
}

int main() {
  strongestAndFailover();
  emptyAndFailedScans();
  selectionAndTrustFailures();
  optionalServerValidation();
  std::cout << "Wi-Fi selection, failover and optional server verification passed\n";
}
