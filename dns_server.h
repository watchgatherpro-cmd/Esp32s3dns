#pragma once

#include "config.h"
#include "logger.h"

// ====== DNS Cache ======
struct CacheEntry {
  String domain;
  IPAddress ip;
  unsigned long timestamp;
};

std::map<String, CacheEntry> dnsCache;

inline bool cacheLookup(const String &domain, IPAddress &outIP) {
  auto it = dnsCache.find(domain);
  if (it == dnsCache.end()) return false;
  if (millis() - it->second.timestamp > CACHE_TTL_MS) {
    dnsCache.erase(it);
    return false;
  }
  outIP = it->second.ip;
  return true;
}

inline void cacheStore(const String &domain, IPAddress ip) {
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

// ====== DNS Parse ======
inline String parseDomainName(uint8_t* buf, int len) {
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

inline uint16_t getQueryType(uint8_t* buf, int len) {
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

// ====== DNS Response ======
inline void sendDNSResponse(uint8_t* query, int queryLen, IPAddress ip) {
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

// ====== DNS over TCP (upstream) ======
inline bool forwardDNSOverTCP(uint8_t* query, int queryLen, IPAddress dnsServer) {
  WiFiClient client;
  client.setTimeout(2000);
  if (!client.connect(dnsServer, 53)) return false;

  uint8_t lenBuf[2];
  lenBuf[0] = (queryLen >> 8) & 0xFF;
  lenBuf[1] = queryLen & 0xFF;
  client.write(lenBuf, 2);
  client.write(query, queryLen);

  unsigned long t0 = millis();
  while (client.available() < 2 && millis() - t0 < 2000) delay(1);
  if (client.available() < 2) { client.stop(); return false; }

  uint8_t rlenBuf[2];
  client.read(rlenBuf, 2);
  int rlen = (rlenBuf[0] << 8) | rlenBuf[1];
  if (rlen <= 0 || rlen > 512) { client.stop(); return false; }

  uint8_t response[512];
  int got = 0;
  t0 = millis();
  while (got < rlen && millis() - t0 < 2000) {
    if (client.available()) response[got++] = client.read();
    else delay(1);
  }
  client.stop();
  if (got < rlen) return false;

  udp.beginPacket(udp.remoteIP(), udp.remotePort());
  udp.write(response, rlen);
  udp.endPacket();
  return true;
}

inline void forwardDNSQuery(uint8_t* query, int queryLen) {
  if (!forwardDNSOverTCP(query, queryLen, PRIMARY_DNS)) {
    if (!forwardDNSOverTCP(query, queryLen, FALLBACK_DNS)) {
      forwardDNSOverTCP(query, queryLen, FALLBACK_DNS2);
    }
  }
}
