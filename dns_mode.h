#pragma once

#include "config.h"
#include "logger.h"
#include "wifi_manager.h"

// ====== قائمة أوضاع DNS ======
inline void printDNSMenu() {
  Serial.println("+------------------------------------------+");
  Serial.println("|        Select DNS Operating Mode:        |");
  Serial.println("|  1 = Monitor traffic only                |");
  Serial.println("|  2 = Redirect one domain to another      |");
  Serial.println("|  3 = Redirect all domains to one target  |");
  Serial.println("|  4 = Cancel redirect (back to monitor)   |");
  Serial.println("+------------------------------------------+");
  Serial.println("Type the number and press Enter (or 'scan' / 'test' / 'menu'):");
}

// ====== اختيار وضع DNS ======
inline void selectDNSMode() {
  while (true) {
    printDNSMenu();
    String choice = readSerialLine();
    String lc = choice;
    lc.toLowerCase();

    if (lc == "scan") {
      scanNetworksPrint();
      continue;
    }
    if (lc == "test") {
      testInternetConnectivity();
      continue;
    }
    if (lc == "menu") {
      return; // العودة للقائمة الرئيسية (تُطبع في الملف الرئيسي)
    }

    if (choice == "1") {
      mode = 1;
      logSuccess("Mode 1: Monitor only.");
      return;
    } else if (choice == "2") {
      Serial.println("Enter source domain (e.g. facebook.com):");
      String req = readSerialLine();
      if (req.length() == 0) {
        logError("Empty.");
        continue;
      }

      Serial.println("Enter target (IP or domain):");
      String tgt = readSerialLine();
      if (tgt.length() == 0) {
        logError("Empty.");
        continue;
      }

      IPAddress ip;
      if (ip.fromString(tgt)) {
        targetIP = ip;
      } else {
        Serial.print("Resolving ");
        Serial.println(tgt);
        if (!WiFi.hostByName(tgt.c_str(), ip)) {
          logError("Failed to resolve target.");
          continue;
        }
        targetIP = ip;
      }

      targetDomain = req;
      mode = 2;
      logSuccess("Mode 2: " + req + " -> " + targetIP.toString());
      return;
    } else if (choice == "3") {
      Serial.println("Enter target domain/IP (all requests will go here):");
      String tgt = readSerialLine();
      if (tgt.length() == 0) {
        logError("Empty.");
        continue;
      }

      IPAddress ip;
      if (ip.fromString(tgt)) {
        catchAllIP = ip;
        catchAllDomain = tgt;
      } else {
        Serial.print("Resolving ");
        Serial.println(tgt);
        if (!WiFi.hostByName(tgt.c_str(), ip)) {
          logError("Failed to resolve target.");
          continue;
        }
        catchAllIP = ip;
        catchAllDomain = tgt;
      }

      mode = 3;
      catchAllResolved = true;
      logSuccess("Mode 3: all requests -> " + catchAllDomain + " / " + catchAllIP.toString());
      return;
    } else if (choice == "4") {
      mode = 1;
      logSuccess("Redirect cancelled. Mode 1.");
      return;
    } else {
      logError("Invalid choice.");
    }
  }
}
