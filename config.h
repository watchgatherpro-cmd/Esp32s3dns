#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <map>

#define DNS_PORT 53
#define SERIAL_BAUD 115200
#define CACHE_TTL_MS 300000UL
#define CACHE_MAX_SIZE 80
#define UPSTREAM_TIMEOUT_MS 2000
#define MAX_AP_CLIENTS 5

extern IPAddress PRIMARY_DNS;
extern IPAddress FALLBACK_DNS;
extern IPAddress FALLBACK_DNS2;

extern WiFiUDP udp;
extern WiFiUDP upstreamUdp;
extern Preferences prefs;

extern String currentSSID;
extern String currentPass;
extern bool wifiConnected;
extern unsigned long bootTime;

extern int mode;
extern String targetDomain;
extern IPAddress targetIP;
extern String catchAllDomain;
extern IPAddress catchAllIP;
extern bool catchAllResolved;

extern bool mitmActive;
extern String mitmAPName;
extern String mitmAPPass;
