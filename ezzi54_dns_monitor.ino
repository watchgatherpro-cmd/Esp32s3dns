/*
 * ezzi54 DNS Monitor Server
 * ESP32-S3 - DNS Server + Serial Monitor Output
 * 
 * الميزات:
 * - خادم DNS يعرض جميع النطاقات المطلوبة عبر USB Serial
 * - إدخال SSID وكلمة المرور عبر Serial أول مرة، وحفظهما في الفلاش
 * - عرض اسم ezzi54 بشكل بارز
 * - أوامر تحكم: reset, status, help
 * - إعادة اتصال تلقائية
 * - طابع زمني لكل طلب
 */

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>

// ====== الإعدادات العامة ======
#define DNS_PORT 53
#define SERIAL_BAUD 115200
#define APP_NAME "ezzi54"

// عنوان IP ثابت للـ ESP32 (عدّله حسب شبكتك)
IPAddress localIP(192, 168, 1, 200);
IPAddress gateway(192, 168, 1, 1);
IPAddress subnet(255, 255, 255, 0);

// ====== المتغيرات العامة ======
WiFiUDP udp;
Preferences prefs;
String currentSSID = "";
String currentPass = "";
bool wifiConnected = false;
unsigned long bootTime = 0;

// ====== الدوال المساعدة ======
void printBanner() {
  Serial.println();
  Serial.println("╔══════════════════════════════════════════╗");
  Serial.println("║                                          ║");
  Serial.println("║              ezzi54                      ║");
  Serial.println("║          DNS MONITOR SERVER              ║");
  Serial.println("║                                          ║");
  Serial.println("╚══════════════════════════════════════════╝");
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
    Serial.print("   IP: ");
    Serial.println(WiFi.localIP());
    Serial.print("   SSID: ");
    Serial.println(currentSSID);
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
  Serial.println("\n⏳ جاري الاتصال بالشبكة...");
  WiFi.config(localIP, gateway, subnet);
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
    Serial.print("🌐 IP: ");
    Serial.println(WiFi.localIP());
    Serial.println("------------------------------------------");
    Serial.println("👉 اضبط خادم DNS في الراوتر على:");
    Serial.println(WiFi.localIP());
    Serial.println("------------------------------------------\n");
    udp.begin(DNS_PORT);
  } else {
    wifiConnected = false;
    Serial.println("\n❌ فشل الاتصال! تحقق من الاسم وكلمة المرور.");
    Serial.println("💡 اكتب 'reset' ثم Enter لمسح البيانات والمحاولة مجدداً.");
  }
}

// ====== تحليل DNS ======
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

    for (int i = 0; i < labelLen; i++) {
      domain += (char)buf[pos + i];
    }
    domain += ".";
    pos += labelLen;
  }

  if (domain.endsWith(".")) domain.remove(domain.length() - 1);
  return domain;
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

  response[pos++] = 0xC0;
  response[pos++] = 0x0C;
  response[pos++] = 0x00;
  response[pos++] = 0x01;
  response[pos++] = 0x00;
  response[pos++] = 0x01;
  response[pos++] = 0x00;
  response[pos++] = 0x00;
  response[pos++] = 0x00;
  response[pos++] = 0x3C;
  response[pos++] = 0x00;
  response[pos++] = 0x04;
  response[pos++] = ip[0];
  response[pos++] = ip[1];
  response[pos++] = ip[2];
  response[pos++] = ip[3];

  udp.beginPacket(udp.remoteIP(), udp.remotePort());
  udp.write(response, pos);
  udp.endPacket();
}

// ====== الإعداد ======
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

// ====== الحلقة الرئيسية ======
void loop() {
  // مراقبة الأوامر عبر Serial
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

  // إعادة الاتصال التلقائية إذا انقطع
  if (!wifiConnected || WiFi.status() != WL_CONNECTED) {
    if (wifiConnected) {
      Serial.println("⚠️ انقطع الاتصال! جاري إعادة المحاولة...");
      wifiConnected = false;
    }
    delay(5000);
    if (currentSSID.length() > 0) {
      connectWiFi();
    }
    return;
  }

  // معالجة طلبات DNS
  int packetSize = udp.parsePacket();
  if (!packetSize) return;

  uint8_t buf[512];
  int len = udp.read(buf, sizeof(buf));
  if (len < 12) return;

  String domain = parseDomainName(buf, len);
  if (domain.length() == 0) return;

  // طباعة النطاق مع طابع زمني
  unsigned long sec = (millis() - bootTime) / 1000;
  Serial.printf("🔍 [%lu s] %s\n", sec, domain.c_str());

  // الرد بعنوان IP
  sendDNSResponse(buf, len, localIP);
}
