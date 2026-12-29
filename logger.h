#pragma once

#include <Arduino.h>

// ====== Logging ======
inline void logInfo(const String &msg) {
  Serial.printf("[INFO][%lu] %s\n", millis(), msg.c_str());
}

inline void logError(const String &msg) {
  Serial.printf("[ERROR][%lu] %s\n", millis(), msg.c_str());
}

inline void logWarn(const String &msg) {
  Serial.printf("[WARN][%lu] %s\n", millis(), msg.c_str());
}

inline void logSuccess(const String &msg) {
  Serial.printf("[OK][%lu] %s\n", millis(), msg.c_str());
}

inline void logDNS(const String &msg) {
  Serial.printf("[DNS][%lu] %s\n", millis(), msg.c_str());
}
