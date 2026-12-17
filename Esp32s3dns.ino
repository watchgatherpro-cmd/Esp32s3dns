/*
 * ezzi54 DNS Monitor Server (ESP32-S3)
 * - Forwards DNS queries to AdGuard DNS (94.140.14.140)
 * - Prints queried domains over USB Serial
 * - Auto DHCP with preferred IP 192.168.1.200
 * - Saves WiFi credentials in flash
 */

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>

#define DNS_PORT 53
#define SERIAL_BAUD 115200

// AdGuard DNS Server (UDP/53)
IPAddress ADGUARD_DNS(94, 140, 14, 140);
// عنوان IP مفضل يطلبه ESP32 عبر DHCP
IPAddress preferredIP(192, 168, 1, 200);

WiFiUDP udp;
WiFiUDP upstreamUdp;
Preferences prefs;

String currentSSID = "";
String currentPass = "";
bool wifiConnected = false;
unsigned long bootTime = 0;

void printBanner() {
  Serial.println();
  Serial.println("  ███████╗███████╗███████╗██╗███████╗███████╗");
  Serial.println("  ██╔════╝╚══███╔╝╚══███╔╝██║██╔════╝██╔════╝");
  Serial.println("  █████╗    ███╔╝   ███╔╝ ██║███████╗███████╗");
  Serial.println("  ██╔══╝   ███╔╝   ███╔╝  ██║╚════██║╚════██║");
  Serial.println("  ███████╗███████╗███████╗██║███████║███████║");
  Serial.println("  ╚══════╝╚══════╝╚══════╝╚═╝╚══════╝╚══════╝");
  Serial.println("             D N S   M O N I T O R");
  Serial.println();
}

void printHelp() {
  Serial.println("📖 الأوامر المتاحة:");
  Serial.println("   reset  - مسح بيانات الشبكة وإعادة التشغيل");
  Serial.println("   status - عرض حالة الاتصال");
  Serial.println("   help   - عرض هذه المساعدة");
  Serial.println();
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
  Serial.print("   وقت التشغيل: ");
  Serial.print((millis() - bootTime) / 1000);
  Serial.println(" ثانية");
  Serial.println();
}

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
  Serial.println("\n⏳ جاري الاتصال بالشبكة (DHCP)...");
  WiFi.config(preferredIP); // طلب IP مفضل عبر DHCP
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
    Serial.print("🔖 MAC: "); Serial.println(WiFi.macAddress());
    Serial.println("------------------------------------------");
    Serial.println("👉 اضبط خادم DNS في الهاتف/الراوتر على:");
    Serial.println(WiFi.localIP());
    Serial.println("------------------------------------------\n");
    udp.begin(DNS_PORT);
    upstreamUdp.begin(0);
  } else {
    wifiConnected = false;
    Serial.println("\n❌ فشل الاتصال! تحقق من الاسم وكلمة المرور.");
    Serial.println("💡 اكتب 'reset' ثم Enter لمسح البيانات.");
  }
}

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

void forwardDNSQuery(uint8_t* query, int queryLen) {
  upstreamUdp.beginPacket(ADGUARD_DNS, 53);
  upstreamUdp.write(query, queryLen);
  upstreamUdp.endPacket();

  unsigned long start = millis();
  while (!upstreamUdp.parsePacket() && millis() - start < 2000) {
    delay(1);
  }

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
  printHelp();
}

void loop() {
  // أوامر Serial
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd.equalsIgnoreCase("reset")) {
      Serial.println("🔄 مسح البيانات وإعادة التشغيل...");
      prefs.clear();
      delay(1000);
      ESP.restart();
    } else if (cmd.equalsIgnoreCase("status")) {
      printStatus();
    } else if (cmd.equalsIgnoreCase("help")) {
      printHelp();
    }
  }

  // إعادة الاتصال التلقائية
  if (!wifiConnected || WiFi.status() != WL_CONNECTED) {
    if (wifiConnected) {
      Serial.println("⚠️ انقطع الاتصال! جاري إعادة المحاولة...");
      wifiConnected = false;
    }
    delay(5000);
    if (currentSSID.length() > 0) connectWiFi();
    return;
  }

  // معالجة DNS
  int packetSize = udp.parsePacket();
  if (!packetSize) return;

  uint8_t buf[512];
  int len = udp.read(buf, sizeof(buf));
  if (len < 12) return;

  String domain = parseDomainName(buf, len);
  if (domain.length() == 0) return;

  unsigned long sec = (millis() - bootTime) / 1000;
  Serial.printf("🔍 [%lu s] %s\n", sec, domain.c_str());

  // إعادة التوجيه إلى AdGuard DNS
  forwardDNSQuery(buf, len);
}
