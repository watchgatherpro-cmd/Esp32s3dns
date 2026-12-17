/*
 * ezzi54 DNS Monitor & Traffic Control (ESP32-S3)
 * - Interactive menu after WiFi connection
 * - Option 1: Monitor traffic only (forward to AdGuard)
 * - Option 2: Redirect one domain to another domain/IP
 * - Option 3: Catch-all redirect to one domain (except the target itself)
 * - Supports domain names and IP addresses as targets
 */

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <map>

#define DNS_PORT 53
#define SERIAL_BAUD 115200

IPAddress ADGUARD_DNS(94, 140, 14, 140);

WiFiUDP udp;
WiFiUDP upstreamUdp;
Preferences prefs;

String currentSSID = "";
String currentPass = "";
bool wifiConnected = false;
unsigned long bootTime = 0;

// وضع التشغيل
// 0 = لم يتم الاختيار بعد
// 1 = عرض الترافيك فقط
// 2 = توجيه موقع واحد
// 3 = توجيه شامل
int mode = 0;

// إعدادات وضع 2 و 3
String targetDomain = "";   // النطاق المطلوب (في وضع 2)
IPAddress targetIP;         // IP الهدف (بعد الحل)
String catchAllDomain = ""; // النطاق الهدف في وضع 3
IPAddress catchAllIP;       // IP الهدف في وضع 3
bool catchAllResolved = false;

// ====== شعار ======
void printBanner() {
  Serial.println();
  Serial.println("  ███████╗███████╗███████╗██╗███████╗███████╗");
  Serial.println("  ██╔════╝╚══███╔╝╚══███╔╝██║██╔════╝██╔════╝");
  Serial.println("  █████╗    ███╔╝   ███╔╝ ██║███████╗███████╗");
  Serial.println("  ██╔══╝   ███╔╝   ███╔╝  ██║╚════██║╚════██║");
  Serial.println("  ███████╗███████╗███████╗██║███████║███████║");
  Serial.println("  ╚══════╝╚══════╝╚══════╝╚═╝╚══════╝╚══════╝");
  Serial.println("        DNS MONITOR & TRAFFIC CONTROL");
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
  Serial.print("   الوقت: ");
  Serial.print((millis() - bootTime) / 1000);
  Serial.println(" ثانية");
  Serial.print("   الوضع الحالي: ");
  switch (mode) {
    case 1: Serial.println("1 (عرض الترافيك)"); break;
    case 2: Serial.print("2 (توجيه ");
            Serial.print(targetDomain);
            Serial.print(" -> ");
            Serial.println(targetIP);
            break;
    case 3: Serial.print("3 (توجيه شامل -> ");
            Serial.print(catchAllDomain);
            Serial.print(" / ");
            Serial.println(catchAllIP);
            break;
    default: Serial.println("غير محدد");
  }
  Serial.println();
}

// ====== WiFi ======
void requestWiFiCredentials() {
  Serial.println("📶 إدخال بيانات الشبكة:");
  Serial.println("🔹 أدخل اسم الشبكة (SSID) ثم اضغط Enter:");
  while (!Serial.available()) { delay(10); }
  String ssid = Serial.readStringUntil('\n');
  ssid.trim();
  if (ssid.length() == 0) {
    Serial.println("❌ SSID لا يمكن أن يكون فارغاً!");
    return;
  }
  Serial.println("🔹 أدخل كلمة المرور ثم اضغط Enter:");
  while (!Serial.available()) { delay(10); }
  String pass = Serial.readStringUntil('\n');
  pass.trim();
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  currentSSID = ssid;
  currentPass = pass;
  Serial.println("💾 تم حفظ بيانات الشبكة!");
}

void connectWiFi() {
  Serial.println("\n⏳ جاري الاتصال بالشبكة...");
  WiFi.begin(currentSSID.c_str(), currentPass.c_str());
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500);
    Serial.print(".");
    tries++;
  }
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    Serial.println("\n✅ تم الاتصال بنجاح!");
    Serial.print("🌐 IP: "); Serial.println(WiFi.localIP());
    Serial.print("🚪 Gateway: "); Serial.println(WiFi.gatewayIP());
    Serial.println("------------------------------------------");
    Serial.println("👉 اضبط خادم DNS في الراوتر/الهاتف على:");
    Serial.println(WiFi.localIP());
    Serial.println("------------------------------------------\n");
    udp.begin(DNS_PORT);
    upstreamUdp.begin(0);
  } else {
    wifiConnected = false;
    Serial.println("\n❌ فشل الاتصال! اكتب 'reset' ثم Enter.");
  }
}

// ====== DNS Helpers ======
String parseDomainName(uint8_t* buf, int len) {
  if (len < 13) return "";
  int pos = 12;
  String domain = "";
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

bool resolveViaAdGuard(String domain, IPAddress &outIP) {
  // بناء استعلام A بسيط
  uint8_t query[256];
  int pos = 0;
  query[pos++] = 0x12; query[pos++] = 0x34; // ID
  query[pos++] = 0x01; query[pos++] = 0x00; // Flags: standard query
  query[pos++] = 0x00; query[pos++] = 0x01; // QDCOUNT
  query[pos++] = 0x00; query[pos++] = 0x00;
  query[pos++] = 0x00; query[pos++] = 0x00;
  query[pos++] = 0x00; query[pos++] = 0x00;

  // QNAME
  int start = 0;
  for (int i = 0; i <= (int)domain.length(); i++) {
    if (i == (int)domain.length() || domain[i] == '.') {
      int len = i - start;
      if (len > 63) return false;
      query[pos++] = (uint8_t)len;
      for (int j = start; j < i; j++) query[pos++] = (uint8_t)domain[j];
      start = i + 1;
    }
  }
  query[pos++] = 0x00;
  query[pos++] = 0x00; query[pos++] = 0x01; // QTYPE A
  query[pos++] = 0x00; query[pos++] = 0x01; // QCLASS IN

  upstreamUdp.beginPacket(ADGUARD_DNS, 53);
  upstreamUdp.write(query, pos);
  upstreamUdp.endPacket();

  unsigned long t0 = millis();
  while (!upstreamUdp.parsePacket() && millis() - t0 < 3000) delay(1);
  if (!upstreamUdp.parsePacket()) return false;

  uint8_t resp[512];
  int len = upstreamUdp.read(resp, sizeof(resp));
  if (len < 12) return false;

  // ابحث عن أول A record في الرد
  int idx = 12;
  while (idx < len) {
    uint8_t lbl = resp[idx];
    if (lbl == 0) { idx++; break; }
    if (lbl & 0xC0) { idx += 2; break; }
    idx += 1 + lbl;
  }
  // تخطي QTYPE+QCLASS
  idx += 4;
  // تخطي أي إجابات/سلطة/إضافية قبل ANCOUNT غير ضروري هنا للتبسيط
  // لكن نبحث عن 4 بايت IP متبوعة بـ RDLENGTH=4
  for (int i = idx; i + 10 < len; i++) {
    if (resp[i] == 0x00 && resp[i+1] == 0x01 &&
        resp[i+2] == 0x00 && resp[i+3] == 0x01 &&
        resp[i+4] == 0x00 && resp[i+5] == 0x3C &&
        resp[i+8] == 0x00 && resp[i+9] == 0x04) {
      outIP = IPAddress(resp[i+10], resp[i+11], resp[i+12], resp[i+13]);
      return true;
    }
  }
  return false;
}

void sendDNSResponse(uint8_t* query, int queryLen, IPAddress ip) {
  uint8_t response[512];
  int pos = 0;
  memcpy(response, query, queryLen);
  pos = queryLen;
  response[2] = 0x81;
  response[3] = 0x80;
  response[6] = 0x00;
  response[7] = 0x01;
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

void forwardDNSQuery(uint8_t* query, int queryLen) {
  upstreamUdp.beginPacket(ADGUARD_DNS, 53);
  upstreamUdp.write(query, queryLen);
  upstreamUdp.endPacket();
  unsigned long t0 = millis();
  while (!upstreamUdp.parsePacket() && millis() - t0 < 2000) delay(1);
  if (upstreamUdp.parsePacket()) {
    uint8_t response[512];
    int len = upstreamUdp.read(response, sizeof(response));
    if (len > 0) {
      udp.beginPacket(udp.remoteIP(), udp.remotePort());
      udp.write(response, len);
      udp.endPacket();
    }
  }
}

// ====== الإدخال التفاعلي ======
String readSerialLine() {
  while (!Serial.available()) delay(10);
  String s = Serial.readStringUntil('\n');
  s.trim();
  return s;
}

void selectMode() {
  while (true) {
    printMenu();
    String choice = readSerialLine();
    if (choice == "1") {
      mode = 1;
      Serial.println("✅ الوضع 1: عرض الترافيك فقط.");
      return;
    } else if (choice == "2") {
      Serial.println("🔹 أدخل النطاق المطلوب (مثال: facebook.com):");
      String req = readSerialLine();
      if (req.length() == 0) { Serial.println("❌ فارغ."); continue; }
      Serial.println("🔹 أدخل الهدف (IP مثل 157.240.1.35 أو نطاق مثل instagram.com):");
      String tgt = readSerialLine();
      if (tgt.length() == 0) { Serial.println("❌ فارغ."); continue; }
      IPAddress ip;
      if (ip.fromString(tgt)) {
        targetIP = ip;
      } else {
        Serial.print("⏳ جاري حل النطاق "); Serial.println(tgt);
        if (!resolveViaAdGuard(tgt, ip)) {
          Serial.println("❌ فشل حل النطاق. تحقق من الاتصال.");
          continue;
        }
        targetIP = ip;
      }
      targetDomain = req;
      mode = 2;
      Serial.print("✅ الوضع 2: "); Serial.print(req);
      Serial.print(" -> "); Serial.println(targetIP);
      return;
    } else if (choice == "3") {
      Serial.println("🔹 أدخل النطاق الذي سيتم توجيه كل الطلبات إليه (مثال: example.com):");
      String tgt = readSerialLine();
      if (tgt.length() == 0) { Serial.println("❌ فارغ."); continue; }
      IPAddress ip;
      if (ip.fromString(tgt)) {
        catchAllIP = ip;
        catchAllDomain = tgt;
      } else {
        Serial.print("⏳ جاري حل النطاق "); Serial.println(tgt);
        if (!resolveViaAdGuard(tgt, ip)) {
          Serial.println("❌ فشل حل النطاق.");
          continue;
        }
        catchAllIP = ip;
        catchAllDomain = tgt;
      }
      mode = 3;
      catchAllResolved = true;
      Serial.print("✅ الوضع 3: كل الطلبات -> ");
      Serial.print(catchAllDomain);
      Serial.print(" / ");
      Serial.println(catchAllIP);
      return;
    } else if (choice == "4") {
      mode = 1;
      Serial.println("✅ تم إلغاء التوجيه. وضع 1: عرض الترافيك فقط.");
      return;
    } else {
      Serial.println("❓ اختيار غير صالح. اختر 1، 2، 3، أو 4.");
    }
  }
}

// ====== Setup & Loop ======
void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(1000);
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

  if (wifiConnected) {
    selectMode();
  }
}

void loop() {
  // أوامر سريعة أثناء التشغيل
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    String lc = cmd; lc.toLowerCase();
    if (lc == "reset") {
      Serial.println("🔄 مسح البيانات وإعادة التشغيل...");
      prefs.clear();
      delay(1000);
      ESP.restart();
    } else if (lc == "status") {
      printStatus();
    } else if (lc == "menu" || lc == "mode") {
      selectMode();
    }
  }

  if (!wifiConnected || WiFi.status() != WL_CONNECTED) {
    if (wifiConnected) {
      Serial.println("⚠️ انقطع الاتصال! جاري إعادة المحاولة...");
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
  if (len < 12) return;

  String domain = parseDomainName(buf, len);
  if (domain.length() == 0) return;

  unsigned long sec = (millis() - bootTime) / 1000;
  Serial.printf("🔍 [%lu s] %s\n", sec, domain.c_str());

  if (mode == 1) {
    forwardDNSQuery(buf, len);
  } else if (mode == 2) {
    if (domain.equalsIgnoreCase(targetDomain)) {
      Serial.print("   ↳ Redirect -> "); Serial.println(targetIP);
      sendDNSResponse(buf, len, targetIP);
    } else {
      forwardDNSQuery(buf, len);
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
