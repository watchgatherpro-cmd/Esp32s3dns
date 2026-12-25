/*
 * ezzi54 DNS Monitor & Traffic Control v2.2 (ESP32-S3)
 * - Waits for USB CDC readiness before printing banner
 * - DNS Cache (5 min TTL, 80 entries)
 * - Fallback to 8.8.8.8 if AdGuard fails
 * - WiFi.hostByName for reliable domain resolution
 * - Prints client IP only (no hostname lookup)
 * - Interactive menu: 1=monitor, 2=single, 3=catch-all, 4=off
 */

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <map>

#define DNS_PORT 53
#define SERIAL_BAUD 115200
#define CACHE_TTL_MS 300000UL   // 5 دقائق
#define CACHE_MAX_SIZE 80

IPAddress PRIMARY_DNS(94, 140, 14, 140);   // AdGuard DNS
IPAddress FALLBACK_DNS(8, 8, 8, 8);        // Google DNS

WiFiUDP udp;
WiFiUDP upstreamUdp;
Preferences prefs;

String currentSSID = "";
String currentPass = "";
bool wifiConnected = false;
unsigned long bootTime = 0;

// 1=monitor, 2=single redirect, 3=catch-all
int mode = 0;
String targetDomain = "";
IPAddress targetIP;
String catchAllDomain = "";
IPAddress catchAllIP;
bool catchAllResolved = false;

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

// ====== الإخراج ======
void printBanner() {
  Serial.println();
  Serial.println("  ███████╗███████╗███████╗██╗███████╗███████╗");
  Serial.println("  ██╔════╝╚══███╔╝╚══███╔╝██║██╔════╝██╔════╝");
  Serial.println("  █████╗    ███╔╝   ███╔╝ ██║███████╗███████╗");
  Serial.println("  ██╔══╝   ███╔╝   ███╔╝  ██║╚════██║╚════██║");
  Serial.println("  ███████╗███████╗███████╗██║███████║███████║");
  Serial.println("  ╚══════╝╚══════╝╚══════╝╚═╝╚══════╝╚══════╝");
  Serial.println("        DNS MONITOR & TRAFFIC CONTROL v2.2");
  Serial.println();
}

void printMenu() {
  Serial.println("╔══════════════════════════════════════════╗");
  Serial.println("║        اختر وضع التشغيل:                 ║");
  Serial.println("║  1 = عرض الترافيك فقط                    ║");
  Serial.println("║  2 = توجيه موقع واحد إلى موقع آخر        ║");
  Serial.println("║  3 = توجيه كل المواقع إلى موقع محدد      ║");
  Serial.println("║  4 = إلغاء التوجيه والعودة للعرض فقط     ║");
  Serial.println("╚══════════════════════════════════════════╝");
  Serial.println("🔹 اكتب الرقم ثم اضغط Enter:");
}

void printStatus() {
  Serial.println("📊 حالة النظام:");
  Serial.print("   WiFi: ");
  Serial.println(wifiConnected ? "✅ متصل" : "❌ غير متصل");
  if (wifiConnected) {
    Serial.print("   IP: "); Serial.println(WiFi.localIP());
    Serial.print("   Gateway: "); Serial.println(WiFi.gatewayIP());
    Serial.print("   SSID: "); Serial.println(currentSSID);
  }
  Serial.print("   DNS Cache size: "); Serial.println(dnsCache.size());
  Serial.print("   الوقت: "); Serial.print((millis() - bootTime) / 1000); Serial.println(" ثانية");
  Serial.print("   الوضع الحالي: ");
  switch (mode) {
    case 1: Serial.println("1 (عرض الترافيك)"); break;
    case 2: Serial.print("2 (توجيه "); Serial.print(targetDomain);
            Serial.print(" -> "); Serial.println(targetIP); break;
    case 3: Serial.print("3 (توجيه شامل -> "); Serial.print(catchAllDomain);
            Serial.print(" / "); Serial.println(catchAllIP); break;
    default: Serial.println("غير محدد");
  }
  Serial.println();
}

// ====== WiFi ======
void requestWiFiCredentials() {
  Serial.println("📶 إدخال بيانات الشبكة:");
  Serial.println("🔹 أدخل اسم الشبكة (SSID) ثم اضغط Enter:");
  while (!Serial.available()) { delay(10); }
  String ssid = Serial.readStringUntil('\n'); ssid.trim();
  if (ssid.length() == 0) { Serial.println("❌ SSID فارغ!"); return; }
  Serial.println("🔹 أدخل كلمة المرور ثم اضغط Enter:");
  while (!Serial.available()) { delay(10); }
  String pass = Serial.readStringUntil('\n'); pass.trim();
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  currentSSID = ssid; currentPass = pass;
  Serial.println("💾 تم حفظ بيانات الشبكة!");
}

void connectWiFi() {
  Serial.println("\n⏳ جاري الاتصال بالشبكة...");
  WiFi.begin(currentSSID.c_str(), currentPass.c_str());
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500); Serial.print("."); tries++;
  }
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    Serial.println("\n✅ تم الاتصال بنجاح!");
    Serial.print("🌐 IP: "); Serial.println(WiFi.localIP());
    Serial.print("🚪 Gateway: "); Serial.println(WiFi.gatewayIP());
    Serial.println("------------------------------------------");
    Serial.println("👉 اضبط DNS في الهاتف/الراوتر على:");
    Serial.println(WiFi.localIP());
    Serial.println("------------------------------------------\n");
    udp.begin(DNS_PORT);
    upstreamUdp.begin(0);
  } else {
    wifiConnected = false;
    Serial.println("\n❌ فشل الاتصال! اكتب 'reset' ثم Enter.");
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
  while (!upstreamUdp.parsePacket() && millis() - t0 < 1500) delay(1);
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
    Serial.println("   ⚠️ AdGuard فشل، جاري استخدام Fallback (8.8.8.8)");
    forwardWithFallback(query, queryLen, FALLBACK_DNS);
  }
}

// ====== إدخال تفاعلي ======
String readSerialLine() {
  while (!Serial.available()) delay(10);
  String s = Serial.readStringUntil('\n'); s.trim();
  return s;
}

void selectMode() {
  while (true) {
    printMenu();
    String choice = readSerialLine();
    if (choice == "1") { mode = 1; Serial.println("✅ الوضع 1: عرض الترافيك فقط."); return; }
    else if (choice == "2") {
      Serial.println("🔹 أدخل النطاق المطلوب (مثال: facebook.com):");
      String req = readSerialLine(); if (req.length() == 0) { Serial.println("❌ فارغ."); continue; }
      Serial.println("🔹 أدخل الهدف (IP أو نطاق):");
      String tgt = readSerialLine(); if (tgt.length() == 0) { Serial.println("❌ فارغ."); continue; }
      IPAddress ip;
      if (ip.fromString(tgt)) { targetIP = ip; }
      else {
        Serial.print("⏳ جاري حل النطاق "); Serial.println(tgt);
        if (!WiFi.hostByName(tgt.c_str(), ip)) { Serial.println("❌ فشل حل النطاق."); continue; }
        targetIP = ip;
      }
      targetDomain = req; mode = 2;
      Serial.print("✅ الوضع 2: "); Serial.print(req); Serial.print(" -> "); Serial.println(targetIP);
      return;
    } else if (choice == "3") {
      Serial.println("🔹 أدخل النطاق الهدف (سيتم توجيه كل الطلبات إليه):");
      String tgt = readSerialLine(); if (tgt.length() == 0) { Serial.println("❌ فارغ."); continue; }
      IPAddress ip;
      if (ip.fromString(tgt)) { catchAllIP = ip; catchAllDomain = tgt; }
      else {
        Serial.print("⏳ جاري حل النطاق "); Serial.println(tgt);
        if (!WiFi.hostByName(tgt.c_str(), ip)) { Serial.println("❌ فشل حل النطاق."); continue; }
        catchAllIP = ip; catchAllDomain = tgt;
      }
      mode = 3; catchAllResolved = true;
      Serial.print("✅ الوضع 3: كل الطلبات -> "); Serial.print(catchAllDomain);
      Serial.print(" / "); Serial.println(catchAllIP);
      return;
    } else if (choice == "4") {
      mode = 1; Serial.println("✅ تم إلغاء التوجيه. وضع 1."); return;
    } else Serial.println("❓ اختيار غير صالح.");
  }
}

// ====== Setup & Loop ======
void setup() {
  Serial.begin(SERIAL_BAUD);

  // انتظر جاهزية USB CDC (ESP32-S3 Native USB) حتى 5 ثوانٍ
  unsigned long usbStart = millis();
  while (!Serial && millis() - usbStart < 5000) {
    delay(10);
  }
  delay(300);

  bootTime = millis();
  printBanner();

  prefs.begin("wifi_cfg", false);
  currentSSID = prefs.getString("ssid", "");
  currentPass = prefs.getString("pass", "");

  if (currentSSID.length() == 0) {
    Serial.println("⚠️ لم يتم العثور على بيانات شبكة محفوظة.");
    requestWiFiCredentials();
  }
  connectWiFi();
  if (wifiConnected) selectMode();
}

void loop() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n'); cmd.trim();
    String lc = cmd; lc.toLowerCase();
    if (lc == "reset") {
      Serial.println("🔄 مسح البيانات وإعادة التشغيل...");
      prefs.clear(); delay(1000); ESP.restart();
    } else if (lc == "status") printStatus();
    else if (lc == "menu" || lc == "mode") selectMode();
  }

  if (!wifiConnected || WiFi.status() != WL_CONNECTED) {
    if (wifiConnected) { Serial.println("⚠️ انقطع الاتصال! جاري إعادة المحاولة..."); wifiConnected = false; }
    delay(5000);
    if (currentSSID.length() > 0) connectWiFi();
    return;
  }

  int packetSize = udp.parsePacket();
  if (!packetSize) return;

  uint8_t buf[512];
  int len = udp.read(buf, sizeof(buf));
  if (len < 12) return;

  String domain = parseDomainName(buf, len);
  if (domain.length() == 0) return;

  uint16_t qtype = getQueryType(buf, len);
  IPAddress clientIP = udp.remoteIP();
  unsigned long sec = (millis() - bootTime) / 1000;

  // طباعة بدون اسم الجهاز
  Serial.printf("🔍 [%lu s] [%s] %s (type %u)\n",
                sec, clientIP.toString().c_str(),
                domain.c_str(), qtype);

  // تمرير استعلامات non-A إلى AdGuard
  if (qtype != 1) {
    forwardDNSQuery(buf, len);
    return;
  }

  // معالجة حسب الوضع
  if (mode == 1) {
    IPAddress cached;
    if (cacheLookup(domain, cached)) {
      Serial.print("   ↳ [Cache] "); Serial.println(cached);
      sendDNSResponse(buf, len, cached);
      return;
    }
    upstreamUdp.beginPacket(PRIMARY_DNS, 53);
    upstreamUdp.write(buf, len);
    upstreamUdp.endPacket();
    unsigned long t0 = millis();
    while (!upstreamUdp.parsePacket() && millis() - t0 < 1500) delay(1);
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
      Serial.println("   ⚠️ AdGuard فشل، استخدام Fallback");
      forwardWithFallback(buf, len, FALLBACK_DNS);
    }
  } else if (mode == 2) {
    if (domain.equalsIgnoreCase(targetDomain)) {
      Serial.print("   ↳ Redirect -> "); Serial.println(targetIP);
      sendDNSResponse(buf, len, targetIP);
    } else {
      IPAddress cached;
      if (cacheLookup(domain, cached)) {
        Serial.print("   ↳ [Cache] "); Serial.println(cached);
        sendDNSResponse(buf, len, cached);
      } else forwardDNSQuery(buf, len);
    }
  } else if (mode == 3) {
    if (catchAllResolved && !domain.equalsIgnoreCase(catchAllDomain)) {
      Serial.print("   ↳ Catch-All -> "); Serial.println(catchAllIP);
      sendDNSResponse(buf, len, catchAllIP);
    } else {
      forwardDNSQuery(buf, len);
    }
  } else {
    forwardDNSQuery(buf, len);
  }
}
