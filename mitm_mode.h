#pragma once

#include "config.h"
#include "logger.h"
#include "wifi_manager.h"
#include "esp_netif.h"
#include "lwip/lwip_napt.h"

inline void printAPStatus() {
  if (mitmActive) {
    Serial.print("   AP SSID: "); Serial.println(mitmAPName);
    Serial.print("   AP IP:   "); Serial.println(WiFi.softAPIP());
    Serial.print("   AP Clients: "); Serial.println(WiFi.softAPgetStationNum());
    Serial.print("   Max Clients: "); Serial.println(MAX_AP_CLIENTS);
  }
}

// ====== تفعيل NAT بشكل صحيح ======
inline bool enableNAT() {
  esp_netif_t *ap_netif  = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  esp_netif_t *sta_netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");

  if (!ap_netif || !sta_netif) {
    logError("[NAT] Cannot get netif handles.");
    return false;
  }

  // 1) اجعل STA هي الواجهة الافتراضية للخروج
  esp_netif_set_default_netif(sta_netif);
  logInfo("[NAT] STA set as default netif.");

  // 2) فعّل NAPT على واجهة AP
  esp_err_t err = esp_netif_napt_enable(ap_netif);
  if (err == ESP_OK) {
    logSuccess("[NAT] NAPT enabled on AP interface.");
    return true;
  } else {
    logError("[NAT] esp_netif_napt_enable failed: " + String(err));
    return false;
  }
}

// ====== أحداث AP ======
inline void handleWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  if (event == ARDUINO_EVENT_WIFI_AP_STACONNECTED) {
    int clients = WiFi.softAPgetStationNum();
    Serial.printf("[MITM][%lu] Client CONNECTED: MAC=%02X:%02X:%02X:%02X:%02X:%02X (clients=%d/%d)\n",
      millis(),
      info.wifi_ap_staconnected.mac[0], info.wifi_ap_staconnected.mac[1],
      info.wifi_ap_staconnected.mac[2], info.wifi_ap_staconnected.mac[3],
      info.wifi_ap_staconnected.mac[4], info.wifi_ap_staconnected.mac[5],
      clients, MAX_AP_CLIENTS);
  } else if (event == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) {
    int clients = WiFi.softAPgetStationNum();
    Serial.printf("[MITM][%lu] Client DISCONNECTED: MAC=%02X:%02X:%02X:%02X:%02X:%02X (clients=%d/%d)\n",
      millis(),
      info.wifi_ap_stadisconnected.mac[0], info.wifi_ap_stadisconnected.mac[1],
      info.wifi_ap_stadisconnected.mac[2], info.wifi_ap_stadisconnected.mac[3],
      info.wifi_ap_stadisconnected.mac[4], info.wifi_ap_stadisconnected.mac[5],
      clients, MAX_AP_CLIENTS);
  }
}

// ====== بدء MITM ======
inline void startMITMMode() {
  mitmActive = true;

  int n = scanNetworksPrint();
  if (n <= 0) { logError("No networks to choose."); mitmActive = false; return; }

  Serial.println("Select network number to connect (STA):");
  String sel = readSerialLine();
  int idx = sel.toInt() - 1;
  if (idx < 0 || idx >= n) { logError("Invalid number."); mitmActive = false; return; }

  String targetSSID = WiFi.SSID(idx);
  Serial.println("Enter password for \"" + targetSSID + "\":");
  String targetPass = readSerialLine();

  Serial.println("Enter name for your new AP (e.g. ezzi54-MITM):");
  mitmAPName = readSerialLine();
  if (mitmAPName.length() == 0) mitmAPName = "ezzi54-MITM";

  Serial.println("Enter password for your AP (min 8 chars, or empty for open):");
  mitmAPPass = readSerialLine();
  if (mitmAPPass.length() > 0 && mitmAPPass.length() < 8) {
    logWarn("Password too short, using default 12345678");
    mitmAPPass = "12345678";
  }

  currentSSID = targetSSID;
  currentPass = targetPass;
  Serial.println("Connecting STA to " + targetSSID + "...");
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(targetSSID.c_str(), targetPass.c_str());

  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500); Serial.print("."); tries++;
  }

  if (WiFi.status() != WL_CONNECTED) {
    logError("STA connection failed! Reason: " + wifiStatusToString(WiFi.status()));
    mitmActive = false;
    return;
  }

  wifiConnected = true;
  logSuccess("STA connected! IP: " + WiFi.localIP().toString());
  PRIMARY_DNS = WiFi.gatewayIP();

  // فتح AP مع حد أقصى 5 عملاء
  if (mitmAPPass.length() > 0) {
    WiFi.softAP(mitmAPName.c_str(), mitmAPPass.c_str(), 1, 0, MAX_AP_CLIENTS);
  } else {
    WiFi.softAP(mitmAPName.c_str(), NULL, 1, 0, MAX_AP_CLIENTS);
  }

  IPAddress apIP = WiFi.softAPIP();
  logSuccess("AP started: " + mitmAPName + " | AP IP: " + apIP.toString());
  Serial.println("Connect any device to this AP. Max clients: " + String(MAX_AP_CLIENTS));
  Serial.println("Type 'back' to return to main menu.");

  // تفعيل NAT الصحيح
  enableNAT();

  udp.begin(DNS_PORT);
  upstreamUdp.begin(0);

  WiFi.onEvent(handleWiFiEvent);
}

inline void stopMITMMode() {
  if (!mitmActive) return;
  mitmActive = false;
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  logWarn("MITM mode stopped. Back to main menu.");
}
