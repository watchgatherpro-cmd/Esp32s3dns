#pragma once

#include "config.h"
#include "logger.h"

// ====== قراءة سطر من Serial ======
inline String readSerialLine() {
  while (!Serial.available()) delay(10);
  String s = Serial.readStringUntil('\n');
  s.trim();
  return s;
}

// ====== وصف حالة WiFi ======
inline String wifiStatusToString(wl_status_t st) {
  switch (st) {
    case WL_IDLE_STATUS:     return "IDLE";
    case WL_NO_SSID_AVAIL:   return "NO_SSID_AVAIL (SSID not found or 5GHz only)";
    case WL_SCAN_COMPLETED:  return "SCAN_COMPLETED";
    case WL_CONNECTED:       return "CONNECTED";
    case WL_CONNECT_FAILED:  return "CONNECT_FAILED (wrong password or MAC blocked)";
    case WL_CONNECTION_LOST: return "CONNECTION_LOST";
    case WL_DISCONNECTED:    return "DISCONNECTED (general failure)";
    default:                 return "UNKNOWN";
  }
}

// ====== فحص الشبكات ======
inline int scanNetworksPrint() {
  logInfo("Starting WiFi scan (2.4GHz)...");
  int n = WiFi.scanNetworks(false, false);
  if (n < 0) { logError("WiFi scan failed. Code: " + String(n)); return 0; }
  if (n == 0) { logWarn("No networks found in range."); return 0; }

  Serial.println();
  Serial.println("======================================================");
  Serial.println("Available Networks (2.4GHz):");
  Serial.println("------------------------------------------------------");
  Serial.println("#   SSID                       RSSI  CH  ENC");
  Serial.println("------------------------------------------------------");

  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) ssid = "(hidden)";
    int rssi = WiFi.RSSI(i);
    int ch = WiFi.channel(i);
    wifi_auth_mode_t enc = WiFi.encryptionType(i);
    String encStr = (enc == WIFI_AUTH_OPEN) ? "OPEN" : "WPA/WPA2";

    Serial.printf("%-3d %-28s %4d  %2d  %s\n",
                  i + 1, ssid.c_str(), rssi, ch, encStr.c_str());
  }

  Serial.println("======================================================");
  Serial.println();
  return n;
}

// ====== اختبار الاتصال بالإنترنت ======
inline void testInternetConnectivity() {
  Serial.println("==========================================");
  delay(400);
  Serial.println("Internet Connectivity Test:");
  delay(400);

  Serial.print("   RSSI: ");
  Serial.println(WiFi.RSSI());
  delay(400);

  IPAddress testIP;
  if (WiFi.hostByName("google.com", testIP)) {
    Serial.print("   DNS resolve google.com: OK -> ");
    Serial.println(testIP);
  } else {
    Serial.println("   DNS resolve google.com: FAIL");
  }
  delay(400);

  WiFiClient c1;
  c1.setTimeout(2000);
  if (c1.connect(IPAddress(8, 8, 8, 8), 53)) {
    Serial.println("   TCP connect 8.8.8.8:53: OK");
    c1.stop();
  } else {
    Serial.println("   TCP connect 8.8.8.8:53: FAIL");
  }
  delay(400);

  WiFiClient c2;
  c2.setTimeout(2000);
  if (c2.connect(IPAddress(1, 1, 1, 1), 53)) {
    Serial.println("   TCP connect 1.1.1.1:53: OK");
    c2.stop();
  } else {
    Serial.println("   TCP connect 1.1.1.1:53: FAIL");
  }
  delay(400);

  Serial.println("==========================================");
  delay(400);
  Serial.println();
}

// ====== إدخال بيانات الشبكة ======
inline void requestWiFiCredentials() {
  Serial.println("Enter WiFi credentials:");
  Serial.println("SSID:");
  String ssid = readSerialLine();
  if (ssid.length() == 0) {
    logError("SSID is empty!");
    return;
  }
  Serial.println("Password:");
  String pass = readSerialLine();

  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  currentSSID = ssid;
  currentPass = pass;
  logSuccess("WiFi credentials saved!");
}

// ====== الاتصال بالشبكة ======
inline bool connectWiFi() {
  Serial.println("\nConnecting to WiFi...");
  WiFi.disconnect(true);
  delay(200);
  WiFi.mode(WIFI_STA);
  WiFi.begin(currentSSID.c_str(), currentPass.c_str());

  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500);
    Serial.print(".");
    tries++;
  }

  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) {
    wifiConnected = true;
    logSuccess("Connected successfully!");

    PRIMARY_DNS = WiFi.gatewayIP();

    Serial.print("IP: ");
    Serial.println(WiFi.localIP());
    Serial.print("Gateway: ");
    Serial.println(WiFi.gatewayIP());
    Serial.print("PRIMARY_DNS (auto): ");
    Serial.println(PRIMARY_DNS);
    Serial.print("RSSI: ");
    Serial.println(WiFi.RSSI());
    Serial.print("MAC: ");
    Serial.println(WiFi.macAddress());
    Serial.println("------------------------------------------");
    Serial.println("Set DNS on your phone/router to:");
    Serial.println(WiFi.localIP());
    Serial.println("------------------------------------------\n");

    if (!udp.begin(DNS_PORT)) logError("Failed to start UDP on port 53!");
    else logInfo("UDP DNS ready on port 53");

    if (!upstreamUdp.begin(0)) logError("Failed to start upstreamUdp!");
    else logInfo("upstreamUdp ready on random port");

    testInternetConnectivity();
    return true;
  } else {
    wifiConnected = false;
    logError("Connection failed! Reason: " + wifiStatusToString(st));
    scanNetworksPrint();
    Serial.println("Type 'reset' then Enter to clear credentials, or 'scan' to retry.");
    return false;
  }
}
