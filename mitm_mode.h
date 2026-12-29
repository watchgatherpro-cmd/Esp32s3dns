#pragma once

#include "config.h"
#include "logger.h"
#include "wifi_manager.h"

// ====== طباعة حالة AP ======
inline void printAPStatus() {
  if (mitmActive) {
    Serial.print("   AP SSID: "); Serial.println(mitmAPName);
    Serial.print("   AP IP:   "); Serial.println(WiFi.softAPIP());
  }
}

// ====== حدث اتصال/انفصال العملاء عن AP ======
inline void handleWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  if (event == ARDUINO_EVENT_WIFI_AP_STACONNECTED) {
    Serial.printf("[MITM][%lu] Client CONNECTED: MAC=%02X:%02X:%02X:%02X:%02X:%02X\n",
      millis(),
      info.wifi_ap_staconnected.mac[0], info.wifi_ap_staconnected.mac[1],
      info.wifi_ap_staconnected.mac[2], info.wifi_ap_staconnected.mac[3],
      info.wifi_ap_staconnected.mac[4], info.wifi_ap_staconnected.mac[5]);
  } else if (event == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) {
    Serial.printf("[MITM][%lu] Client DISCONNECTED: MAC=%02X:%02X:%02X:%02X:%02X:%02X\n",
      millis(),
      info.wifi_ap_stadisconnected.mac[0], info.wifi_ap_stadisconnected.mac[1],
      info.wifi_ap_stadisconnected.mac[2], info.wifi_ap_stadisconnected.mac[3],
      info.wifi_ap_stadisconnected.mac[4], info.wifi_ap_stadisconnected.mac[5]);
  }
}

// ====== بدء وضع MITM ======
inline void startMITMMode() {
  mitmActive = true;

  // 1) فحص الشبكات
  int n = scanNetworksPrint();
  if (n <= 0) {
    logError("No networks to choose.");
    mitmActive = false;
    return;
  }

  // 2) اختيار الشبكة
  Serial.println("Select network number to connect (STA):");
  String sel = readSerialLine();
  int idx = sel.toInt() - 1;
  if (idx < 0 || idx >= n) {
    logError("Invalid number.");
    mitmActive = false;
    return;
  }

  String targetSSID = WiFi.SSID(idx);
  Serial.println("Enter password for \"" + targetSSID + "\":");
  String targetPass = readSerialLine();

  // 3) اسم شبكة AP التي سيفتحها ESP32
  Serial.println("Enter name for your new AP (e.g. ezzi54-MITM):");
  mitmAPName = readSerialLine();
  if (mitmAPName.length() == 0) mitmAPName = "ezzi54-MITM";

  Serial.println("Enter password for your AP (min 8 chars, or empty for open):");
  mitmAPPass = readSerialLine();
  if (mitmAPPass.length() > 0 && mitmAPPass.length() < 8) {
    logWarn("Password too short, using default 12345678");
    mitmAPPass = "12345678";
  }

  // 4) الاتصال بالشبكة المختارة (STA)
  currentSSID = targetSSID;
  currentPass = targetPass;
  Serial.println("Connecting STA to " + targetSSID + "...");
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(targetSSID.c_str(), targetPass.c_str());

  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500);
    Serial.print(".");
    tries++;
  }

  if (WiFi.status() != WL_CONNECTED) {
    logError("STA connection failed! Reason: " + wifiStatusToString(WiFi.status()));
    mitmActive = false;
    return;
  }

  wifiConnected = true;
  logSuccess("STA connected! IP: " + WiFi.localIP().toString());
  PRIMARY_DNS = WiFi.gatewayIP();

  // 5) فتح شبكة AP
  if (mitmAPPass.length() > 0) {
    WiFi.softAP(mitmAPName.c_str(), mitmAPPass.c_str());
  } else {
    WiFi.softAP(mitmAPName.c_str());
  }

  IPAddress apIP = WiFi.softAPIP();
  logSuccess("AP started: " + mitmAPName + " | AP IP: " + apIP.toString());
  Serial.println("Connect any device to this AP. Every client will get an IP from ESP32.");
  Serial.println("Type 'back' to return to main menu.");

  // 6) بدء خادم DNS والاستماع على كل الواجهات
  udp.begin(DNS_PORT);
  upstreamUdp.begin(0);

  // 7) تسجيل حدث اتصال العملاء
  WiFi.onEvent(handleWiFiEvent);
}

// ====== إيقاف وضع MITM والعودة ======
inline void stopMITMMode() {
  if (!mitmActive) return;
  mitmActive = false;
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  logWarn("MITM mode stopped. Back to main menu.");
}
