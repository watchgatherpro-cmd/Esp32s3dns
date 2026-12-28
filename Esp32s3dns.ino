/*
 * ezzi54 DNS Monitor & Traffic Control v2.8 (ESP32-S3)
 * - All messages in English
 * - Internet connectivity test with delays between lines
 * - PRIMARY_DNS = Gateway IP automatically
 * - Fallback to 8.8.8.8 / 1.1.1.1
 * - Auto WiFi scan on boot & failure
 * - DNS Cache (5 min TTL, 80 entries)
 * - Interactive menu: 1=monitor, 2=single, 3=catch-all, 4=off
 */

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <map>

#define DNS_PORT 53
#define SERIAL_BAUD 115200
#define CACHE_TTL_MS 300000UL
#define CACHE_MAX_SIZE 80
#define UPSTREAM_TIMEOUT_MS 2000

IPAddress PRIMARY_DNS;
IPAddress FALLBACK_DNS(8, 8, 8, 8);
IPAddress FALLBACK_DNS2(1, 1, 1, 1);

WiFiUDP udp;
WiFiUDP upstreamUdp;
Preferences prefs;

String currentSSID = "";
String currentPass = "";
bool wifiConnected = false;
unsigned long bootTime = 0;

int mode = 0;
String targetDomain = "";
IPAddress targetIP;
String catchAllDomain = "";
IPAddress catchAllIP;
bool catchAllResolved = false;

// ====== Logging ======
void logInfo(const String &msg) { Serial.printf("[INFO][%lu] %s\n", millis(), msg.c_str()); }
void logError(const String &msg) { Serial.printf("[ERROR][%lu] %s\n", millis(), msg.c_str()); }
void logWarn(const String &msg) { Serial.printf("[WARN][%lu] %s\n", millis(), msg.c_str()); }
void logSuccess(const String &msg) { Serial.printf("[OK][%lu] %s\n", millis(), msg.c_str()); }
void logDNS(const String &msg) { Serial.printf("[DNS][%lu] %s\n", millis(), msg.c_str()); }

String wifiStatusToString(wl_status_t st) {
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

// ====== WiFi Scan ======
bool scanNetworks(bool printTable = true) {
  logInfo("Starting WiFi scan (2.4GHz)...");
  int n = WiFi.scanNetworks(false, false);
  if (n < 0) { logError("WiFi scan failed. Code: " + String(n)); return false; }
  if (n == 0) { logWarn("No networks found in range."); return false; }

  if (printTable) {
    Serial.println();
    Serial.println("======================================================");
    Serial.println("Available Networks (2.4GHz):");
    Serial.println("------------------------------------------------------");
    Serial.println("#   SSID                       RSSI  CH  ENC");
    Serial.println("------------------------------------------------------");
  }

  bool found = false;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) ssid = "(hidden)";
    int rssi = WiFi.RSSI(i);
    int ch = WiFi.channel(i);
    wifi_auth_mode_t enc = WiFi.encryptionType(i);
    String encStr = (enc == WIFI_AUTH_OPEN) ? "OPEN" : "WPA/WPA2";

    if (printTable) {
      Serial.printf("%-3d %-28s %4d  %2d  %s\n",
                    i + 1, ssid.c_str(), rssi, ch, encStr.c_str());
    }

    if (ssid.equalsIgnoreCase(currentSSID)) found = true;
  }

  if (printTable) {
    Serial.println("======================================================");
    Serial.println();
  }

  if (currentSSID.length() > 0) {
    if (found) logSuccess("Network \"" + currentSSID + "\" is in range.");
    else {
      logWarn("Network \"" + currentSSID + "\" NOT found in range!");
      Serial.println("   Possible reasons:");
      Serial.println("      - Broadcasts on 5GHz only (ESP32 supports 2.4GHz only)");
      Serial.println("      - Hidden SSID");
      Serial.println("      - Device too far from router");
    }
  }
  return found;
}

// ====== Internet Connectivity Test (with delays) ======
void testInternetConnectivity() {
  Serial.println("==========================================");
  delay(400);
  Serial.println("Internet Connectivity Test:");
  delay(400);

  Serial.print("   RSSI: ");
  Serial.println(WiFi.RSSI());
  delay(400);

  IPAddress testIP;
  bool dnsOK = WiFi.hostByName("google.com", testIP);
  if (dnsOK) {
    Serial.print("   DNS resolve google.com: OK -> ");
    Serial.println(testIP);
  } else {
    Serial.println("   DNS resolve google.com: FAIL");
  }
  delay(400);

  WiFiClient client1;
  client1.setTimeout(2000);
  bool tcp1 = client1.connect(IPAddress(8,8,8,8), 53);
  if (tcp1) {
    Serial.println("   TCP connect 8.8.8.8:53: OK");
    client1.stop();
  } else {
    Serial.println("   TCP connect 8.8.8.8:53: FAIL");
  }
  delay(400);

  WiFiClient client2;
  client2.setTimeout(2000);
  bool tcp2 = client2.connect(IPAddress(1,1,1,1), 53);
  if (tcp2) {
    Serial.println("   TCP connect 1.1.1.1:53: OK");
    client2.stop();
  } else {
    Serial.println("   TCP connect 1.1.1.1:53: FAIL");
  }
  delay(400);

  Serial.println("==========================================");
  delay(400);
  Serial.println();
}

// ====== DNS Cache ======
struct CacheEntry {
  String domain;
  IPAddress ip;
  unsigned long timestamp;
};
std::map<String, CacheEntry> dnsCache;

bool cacheLookup(const String &domain, IPAddress &outIP) {
  auto it = dnsCache.find(domain);
  if (it == dnsCache.end()) return false;
  if (millis() - it->second.timestamp > CACHE_TTL_MS) {
    dnsCache.erase(it);
    return false;
  }
  outIP = it->second.ip;
  return true;
}

void cacheStore(const String &domain, IPAddress ip) {
  if (dnsCache.size() >= CACHE_MAX_SIZE) {
    auto oldest = dnsCache.begin();
    for (auto it = dnsCache.begin(); it != dnsCache.end(); ++it) {
      if (it->second.timestamp < oldest->second.timestamp) oldest = it;
    }
    dnsCache.erase(oldest);
  }
  CacheEntry e;
  e.domain = domain;
  e.ip = ip;
  e.timestamp = millis();
  dnsCache[domain] = e;
}

// ====== Output ======
void printBanner() {
  Serial.println();
  Serial.println("  ███████╗███████╗███████╗██╗███████╗███████╗");
  Serial.println("  ██╔════╝╚══███╔╝╚══███╔╝██║██╔════╝██╔════╝");
  Serial.println("  █████╗    ███╔╝   ███╔╝ ██║███████╗███████╗");
  Serial.println("  ██╔══╝   ███╔╝   ███╔╝  ██║╚════██║╚════██║");
  Serial.println("  ███████╗███████╗███████╗██║███████║███████║");
  Serial.println("  ╚══════╝╚══════╝╚══════╝╚═╝╚══════╝╚══════╝");
  Serial.println("        DNS MONITOR & TRAFFIC CONTROL v2.8");
  Serial.println();
}

void printMenu() {
  Serial.println("+------------------------------------------+");
  Serial.println("|        Select Operating Mode:            |");
  Serial.println("|  1 = Monitor traffic only                |");
  Serial.println("|  2 = Redirect one domain to another      |");
  Serial.println("|  3 = Redirect all domains to one target  |");
  Serial.println("|  4 = Cancel redirect (back to monitor)   |");
  Serial.println("+------------------------------------------+");
  Serial.println("Type the number and press Enter (or 'scan' / 'test'):");
}

void printStatus() {
  Serial.println("System Status:");
  Serial.print("   WiFi: ");
  Serial.println(wifiConnected ? "CONNECTED" : "NOT CONNECTED");
  if (wifiConnected) {
    Serial.print("   IP: "); Serial.println(WiFi.localIP());
    Serial.print("   Gateway: "); Serial.println(WiFi.gatewayIP());
    Serial.print("   SSID: "); Serial.println(currentSSID);
    Serial.print("   RSSI: "); Serial.println(WiFi.RSSI());
    Serial.print("   PRIMARY_DNS: "); Serial.println(PRIMARY_DNS);
  }
  Serial.print("   DNS Cache size: "); Serial.println(dnsCache.size());
  Serial.print("   Uptime: "); Serial.print((millis() - bootTime) / 1000); Serial.println(" s");
  Serial.print("   Current mode: ");
  switch (mode) {
    case 1: Serial.println("1 (Monitor)"); break;
    case 2: Serial.print("2 (Redirect "); Serial.print(targetDomain);
            Serial.print(" -> "); Serial.println(targetIP); break;
    case 3: Serial.print("3 (Catch-All -> "); Serial.print(catchAllDomain);
            Serial.print(" / "); Serial.println(catchAllIP); break;
    default: Serial.println("Not set");
  }
  Serial.println();
}

// ====== WiFi ======
void requestWiFiCredentials() {
  Serial.println("Enter WiFi credentials:");
  Serial.println("SSID:");
  while (!Serial.available()) { delay(10); }
  String ssid = Serial.readStringUntil('\n'); ssid.trim();
  if (ssid.length() == 0) { logError("SSID is empty!"); return; }
  Serial.println("Password:");
  while (!Serial.available()) { delay(10); }
  String pass = Serial.readStringUntil('\n'); pass.trim();
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  currentSSID = ssid; currentPass = pass;
  logSuccess("WiFi credentials saved!");
}

void connectWiFi() {
  Serial.println("\nConnecting to WiFi...");
  WiFi.disconnect(true);
  delay(200);
  WiFi.mode(WIFI_STA);
  WiFi.begin(currentSSID.c_str(), currentPass.c_str());

  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500); Serial.print("."); tries++;
  }

  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) {
    wifiConnected = true;
    logSuccess("Connected successfully!");

    PRIMARY_DNS = WiFi.gatewayIP();

    Serial.print("IP: "); Serial.println(WiFi.localIP());
    Serial.print("Gateway: "); Serial.println(WiFi.gatewayIP());
    Serial.print("PRIMARY_DNS (auto): "); Serial.println(PRIMARY_DNS);
    Serial.print("RSSI: "); Serial.println(WiFi.RSSI());
    Serial.print("MAC: "); Serial.println(WiFi.macAddress());
    Serial.println("------------------------------------------");
    Serial.println("Set DNS on your phone/router to:");
    Serial.println(WiFi.localIP());
    Serial.println("------------------------------------------\n");

    if (!udp.begin(DNS_PORT)) logError("Failed to start UDP on port 53!");
    else logInfo("UDP DNS ready on port 53");
    if (!upstreamUdp.begin(0)) logError("Failed to start upstreamUdp!");
    else logInfo("upstreamUdp ready on random port");

    testInternetConnectivity();
  } else {
    wifiConnected = false;
    logError("Connection failed! Reason: " + wifiStatusToString(st));
    Serial.println("Scanning networks to diagnose...");
    scanNetworks(true);
    Serial.println("Type 'reset' then Enter to clear credentials, or 'scan' to retry.");
  }
}

// ====== DNS ======
String parseDomainName(uint8_t* buf, int len) {
  if (len < 13) return "";
  int pos = 12; String domain = "";
  while (pos < len) {
    uint8_t labelLen = buf[pos];
    if (labelLen == 0) break;
    if (labelLen > 63) return "";
    pos++;
    if (pos + labelLen > len) return "";
    for (int i = 0; i < labelLen; i++) domain += (char)buf[pos + i];
    domain += ".";
    pos += labelLen;
  }
  if (domain.endsWith(".")) domain.remove(domain.length() - 1);
  return domain;
}

uint16_t getQueryType(uint8_t* buf, int len) {
  int pos = 12;
  while (pos < len) {
    uint8_t l = buf[pos];
    if (l == 0) { pos++; break; }
    if (l & 0xC0) { pos += 2; break; }
    pos += 1 + l;
  }
  if (pos + 2 > len) return 0;
  return (buf[pos] << 8) | buf[pos + 1];
}

void sendDNSResponse(uint8_t* query, int queryLen, IPAddress ip) {
  uint8_t response[512];
  int pos = 0;
  memcpy(response, query, queryLen);
  pos = queryLen;
  response[2] = 0x81; response[3] = 0x80;
  response[6] = 0x00; response[7] = 0x01;
  response[pos++] = 0xC0; response[pos++] = 0x0C;
  response[pos++] = 0x00; response[pos++] = 0x01;
  response[pos++] = 0x00; response[pos++] = 0x01;
  response[pos++] = 0x00; response[pos++] = 0x00;
  response[pos++] = 0x00; response[pos++] = 0x3C;
  response[pos++] = 0x00; response[pos++] = 0x04;
  response[pos++] = ip[0]; response[pos++] = ip[1];
  response[pos++] = ip[2]; response[pos++] = ip[3];
  udp.beginPacket(udp.remoteIP(), udp.remotePort());
  udp.write(response, pos);
  udp.endPacket();
}

bool forwardWithFallback(uint8_t* query, int queryLen, IPAddress dnsServer) {
  upstreamUdp.beginPacket(dnsServer, 53);
  upstreamUdp.write(query, queryLen);
  upstreamUdp.endPacket();
  unsigned long t0 = millis();
  while (!upstreamUdp.parsePacket() && millis() - t0 < UPSTREAM_TIMEOUT_MS) delay(1);
  if (!upstreamUdp.parsePacket()) return false;
  uint8_t response[512];
  int len = upstreamUdp.read(response, sizeof(response));
  if (len <= 0) return false;
  udp.beginPacket(udp.remoteIP(), udp.remotePort());
  udp.write(response, len);
  udp.endPacket();
  return true;
}

void forwardDNSQuery(uint8_t* query, int queryLen) {
  if (!forwardWithFallback(query, queryLen, PRIMARY_DNS)) {
    logWarn("Gateway DNS failed, using Fallback (8.8.8.8)");
    if (!forwardWithFallback(query, queryLen, FALLBACK_DNS)) {
      logWarn("Fallback 1 failed, using 1.1.1.1");
      if (!forwardWithFallback(query, queryLen, FALLBACK_DNS2)) {
        logError("All DNS servers failed!");
      }
    }
  }
}

// ====== Interactive Input ======
String readSerialLine() {
  while (!Serial.available()) delay(10);
  String s = Serial.readStringUntil('\n'); s.trim();
  return s;
}

void selectMode() {
  while (true) {
    printMenu();
    String choice = readSerialLine();
    String lc = choice; lc.toLowerCase();

    if (lc == "scan") { scanNetworks(true); continue; }
    if (lc == "test") { testInternetConnectivity(); continue; }

    if (choice == "1") { mode = 1; logSuccess("Mode 1: Monitor only."); return; }
    else if (choice == "2") {
      Serial.println("Enter source domain (e.g. facebook.com):");
      String req = readSerialLine(); if (req.length() == 0) { logError("Empty."); continue; }
      Serial.println("Enter target (IP or domain):");
      String tgt = readSerialLine(); if (tgt.length() == 0) { logError("Empty."); continue; }
      IPAddress ip;
      if (ip.fromString(tgt)) { targetIP = ip; }
      else {
        Serial.print("Resolving "); Serial.println(tgt);
        if (!WiFi.hostByName(tgt.c_str(), ip)) { logError("Failed to resolve target."); continue; }
        targetIP = ip;
      }
      targetDomain = req; mode = 2;
      logSuccess("Mode 2: " + req + " -> " + targetIP.toString());
      return;
    } else if (choice == "3") {
      Serial.println("Enter target domain/IP (all requests will go here):");
      String tgt = readSerialLine(); if (tgt.length() == 0) { logError("Empty."); continue; }
      IPAddress ip;
      if (ip.fromString(tgt)) { catchAllIP = ip; catchAllDomain = tgt; }
      else {
        Serial.print("Resolving "); Serial.println(tgt);
        if (!WiFi.hostByName(tgt.c_str(), ip)) { logError("Failed to resolve target."); continue; }
        catchAllIP = ip; catchAllDomain = tgt;
      }
      mode = 3; catchAllResolved = true;
      logSuccess("Mode 3: all requests -> " + catchAllDomain + " / " + catchAllIP.toString());
      return;
    } else if (choice == "4") {
      mode = 1; logSuccess("Redirect cancelled. Mode 1."); return;
    } else logError("Invalid choice.");
  }
}

// ====== Setup & Loop ======
void setup() {
  Serial.begin(SERIAL_BAUD);
  unsigned long usbStart = millis();
  while (!Serial && millis() - usbStart < 5000) { delay(10); }
  delay(300);

  bootTime = millis();
  printBanner();

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  delay(100);

  scanNetworks(true);

  prefs.begin("wifi_cfg", false);
  currentSSID = prefs.getString("ssid", "");
  currentPass = prefs.getString("pass", "");

  if (currentSSID.length() == 0) {
    logWarn("No saved WiFi credentials found.");
    requestWiFiCredentials();
  } else {
    logInfo("Found saved credentials, connecting...");
  }

  connectWiFi();
  if (wifiConnected) selectMode();
}

void loop() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n'); cmd.trim();
    String lc = cmd; lc.toLowerCase();
    if (lc == "reset") {
      logWarn("Clearing credentials and restarting...");
      prefs.clear(); delay(1000); ESP.restart();
    } else if (lc == "status") printStatus();
    else if (lc == "scan") scanNetworks(true);
    else if (lc == "test") testInternetConnectivity();
    else if (lc == "menu" || lc == "mode") selectMode();
  }

  if (!wifiConnected || WiFi.status() != WL_CONNECTED) {
    if (wifiConnected) {
      logWarn("Connection lost! Retrying...");
      wifiConnected = false;
    }
    delay(5000);
    if (currentSSID.length() > 0) connectWiFi();
    return;
  }

  int packetSize = udp.parsePacket();
  if (!packetSize) return;

  uint8_t buf[512];
  int len = udp.read(buf, sizeof(buf));
  if (len < 12) { logWarn("DNS packet too short."); return; }

  String domain = parseDomainName(buf, len);
  if (domain.length() == 0) { logWarn("Failed to parse domain."); return; }

  uint16_t qtype = getQueryType(buf, len);
  IPAddress clientIP = udp.remoteIP();
  unsigned long sec = (millis() - bootTime) / 1000;

  logDNS("[" + String(sec) + "s] [" + clientIP.toString() + "] " + domain + " (type " + String(qtype) + ")");

  if (qtype != 1) { forwardDNSQuery(buf, len); return; }

  if (mode == 1) {
    IPAddress cached;
    if (cacheLookup(domain, cached)) {
      logInfo("Cache Hit: " + cached.toString());
      sendDNSResponse(buf, len, cached);
      return;
    }
    upstreamUdp.beginPacket(PRIMARY_DNS, 53);
    upstreamUdp.write(buf, len);
    upstreamUdp.endPacket();
    unsigned long t0 = millis();
    while (!upstreamUdp.parsePacket() && millis() - t0 < UPSTREAM_TIMEOUT_MS) delay(1);
    if (upstreamUdp.parsePacket()) {
      uint8_t response[512];
      int rlen = upstreamUdp.read(response, sizeof(response));
      for (int i = 0; i + 13 < rlen; i++) {
        if (response[i] == 0x00 && response[i+1] == 0x01 &&
            response[i+2] == 0x00 && response[i+3] == 0x01 &&
            response[i+4] == 0x00 && response[i+5] == 0x3C &&
            response[i+8] == 0x00 && response[i+9] == 0x04) {
          IPAddress found(response[i+10], response[i+11], response[i+12], response[i+13]);
          cacheStore(domain, found);
          break;
        }
      }
      udp.beginPacket(udp.remoteIP(), udp.remotePort());
      udp.write(response, rlen);
      udp.endPacket();
    } else {
      logWarn("Gateway DNS failed, using Fallback");
      forwardDNSQuery(buf, len);
    }
  } else if (mode == 2) {
    if (domain.equalsIgnoreCase(targetDomain)) {
      logInfo("Redirect -> " + targetIP.toString());
      sendDNSResponse(buf, len, targetIP);
    } else {
      IPAddress cached;
      if (cacheLookup(domain, cached)) {
        logInfo("Cache Hit: " + cached.toString());
        sendDNSResponse(buf, len, cached);
      } else forwardDNSQuery(buf, len);
    }
  } else if (mode == 3) {
    if (catchAllResolved && !domain.equalsIgnoreCase(catchAllDomain)) {
      logInfo("Catch-All -> " + catchAllIP.toString());
      sendDNSResponse(buf, len, catchAllIP);
    } else {
      forwardDNSQuery(buf, len);
    }
  } else {
    forwardDNSQuery(buf, len);
  }
}
