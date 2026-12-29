#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <map>

// ====== عام ======
#define DNS_PORT 53
#define SERIAL_BAUD 115200
#define CACHE_TTL_MS 300000UL      // 5 دقائق
#define CACHE_MAX_SIZE 80
#define UPSTREAM_TIMEOUT_MS 2000

// ====== خوادم DNS ======
extern IPAddress PRIMARY_DNS;        // يُملأ تلقائياً من gateway
extern IPAddress FALLBACK_DNS;       // 8.8.8.8
extern IPAddress FALLBACK_DNS2;      // 1.1.1.1

// ====== كائنات مشتركة ======
extern WiFiUDP udp;
extern WiFiUDP upstreamUdp;
extern Preferences prefs;

// ====== حالة WiFi ======
extern String currentSSID;
extern String currentPass;
extern bool wifiConnected;
extern unsigned long bootTime;

// ====== وضع DNS ======
extern int mode;                     // 0=not set, 1=monitor, 2=single, 3=catch-all
extern String targetDomain;
extern IPAddress targetIP;
extern String catchAllDomain;
extern IPAddress catchAllIP;
extern bool catchAllResolved;

// ====== وضع MITM ======
extern bool mitmActive;
extern String mitmAPName;
extern String mitmAPPass;
