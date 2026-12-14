#include "project.h"

// HTTP server: parsing, auth, pages, endpoints, OTA upload.

// --- Network configuration helpers ----------------------------------------
static bool parseIp(const char* s, uint8_t out[4]) {
  for (uint8_t i = 0; i < 4; i++) {
    int v = 0, digits = 0;
    while (*s >= '0' && *s <= '9') {
      v = v * 10 + (*s - '0');
      if (v > 255 || ++digits > 3) return false;
      s++;
    }
    if (digits == 0) return false;
    out[i] = (uint8_t)v;
    if (i < 3) {
      if (*s != '.') return false;
      s++;
    } else if (*s != '\0') {
      return false;
    }
  }
  return true;
}

static bool parseMac(const char* s, uint8_t out[6]) {
  for (uint8_t i = 0; i < 6; i++) {
    int v = 0;
    for (uint8_t n = 0; n < 2; n++) {
      char c = *s++;
      int d;
      if      (c >= '0' && c <= '9') d = c - '0';
      else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
      else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
      else return false;
      v = (v << 4) | d;
    }
    out[i] = (uint8_t)v;
    if (i < 5) {
      if (*s == ':' || *s == '-') s++; else return false;
    } else if (*s != '\0') {
      return false;
    }
  }
  return true;
}

static int hexDigitVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

static bool queryValue(const char* query, const char* name, char* out, size_t outSize) {
  if (query == NULL || outSize == 0) return false;
  const char* p = strstr(query, name);
  if (p == NULL) return false;
  p += strlen(name);
  size_t n = 0;
  while (*p && *p != '&' && n < outSize - 1) {
    // Percent-decode (%3A -> ':'): clients such as PowerShell's
    // Invoke-WebRequest escape MAC colons, everything else sends them raw.
    if (*p == '%' && p[1] && p[2]) {
      int hi = hexDigitVal(p[1]);
      int lo = hexDigitVal(p[2]);
      if (hi >= 0 && lo >= 0) {
        out[n++] = (char)((hi << 4) | lo);
        p += 3;
        continue;
      }
    }
    out[n++] = *p++;
  }
  out[n] = '\0';
  return n > 0;
}

static void handleNetworkGet() {
  GevinoNetCfg net = gevinoReadNet(webConfig);
  sendTextHeader();
  webClient.print(F("ip="));   printIp(webClient, Ethernet.localIP());
  webClient.print(F("\nmask=")); printIp(webClient, Ethernet.subnetMask());
  webClient.print(F("\ngw="));   printIp(webClient, Ethernet.gatewayIP());
  webClient.print(F("\ndns="));  printIp(webClient, Ethernet.dnsServerIP());
  webClient.print(F("\nmac="));  printMac(webClient, mac);
  webClient.print(F("\nstored="));
  webClient.println(net.magic == GEVINO_NET_MAGIC ? (net.commit ? 1 : 0) : -1);
}

static void handleNetworkPost(char* query) {
  char buf[64];

  if (queryValue(query, "stage=", buf, sizeof(buf)) && atoi(buf) == 1) {
    uint8_t a[4], m[4], g[4], d[4], hw[6];
    if (!queryValue(query, "ip=",   buf, sizeof(buf)) || !parseIp(buf, a)) { sendHttpError(400, "Bad ip");   return; }
    if (!queryValue(query, "mask=", buf, sizeof(buf)) || !parseIp(buf, m)) { sendHttpError(400, "Bad mask"); return; }
    if (!queryValue(query, "gw=",   buf, sizeof(buf)) || !parseIp(buf, g)) { sendHttpError(400, "Bad gw");   return; }
    if (!queryValue(query, "dns=",  buf, sizeof(buf)) || !parseIp(buf, d)) { sendHttpError(400, "Bad dns");  return; }
    if (!queryValue(query, "mac=",  buf, sizeof(buf)) || !parseMac(buf, hw)){ sendHttpError(400, "Bad mac");  return; }

    GevinoNetCfg net;
    memset(&net, 0, sizeof(net));
    net.magic = GEVINO_NET_MAGIC;
    net.commit = 0;
    memcpy(net.mac, hw, 6);
    memcpy(net.ip, a, 4);
    memcpy(net.mask, m, 4);
    memcpy(net.gw, g, 4);
    memcpy(net.dns, d, 4);
    gevinoStoreNet(webConfig, net);
    gevinoWriteConfig(webConfig);
    sendTextHeader();
    webClient.println(F("Staged. Confirm with POST /api/network?commit=1"));
    return;
  }

  if (queryValue(query, "commit=", buf, sizeof(buf)) && atoi(buf) == 1) {
    GevinoNetCfg net = gevinoReadNet(webConfig);
    if (net.magic != GEVINO_NET_MAGIC || net.commit != 0) {
      sendHttpError(400, "Nothing staged");
      return;
    }
    net.commit = 1;
    gevinoStoreNet(webConfig, net);
    gevinoWriteConfig(webConfig);
    sendTextHeader();
    webClient.println(F("Network settings committed; rebooting"));
    otaRebootMs = millis();
    return;
  }

  if (queryValue(query, "revert=", buf, sizeof(buf)) && atoi(buf) == 1) {
    memset(webConfig.reserved, 0, sizeof(webConfig.reserved));
    gevinoWriteConfig(webConfig);
    sendTextHeader();
    webClient.println(F("Network settings cleared; rebooting to compiled defaults"));
    otaRebootMs = millis();
    return;
  }

  sendHttpError(400, "Unknown network action");
}

// Small helpers shared by /io/state and /api/info.
void printIp(Print& p, IPAddress a) {
  for (uint8_t i = 0; i < 4; i++) {
    if (i) p.print('.');
    p.print(a[i]);
  }
}

void printMac(Print& p, const byte* m) {
  static const char hex[] = "0123456789ABCDEF";
  for (uint8_t i = 0; i < 6; i++) {
    if (i) p.print(':');
    p.print(hex[m[i] >> 4]);
    p.print(hex[m[i] & 0x0F]);
  }
}

// Unauthenticated identity payload, shared by /api/info and UDP discovery.
// Exposes only non-secret identity/network metadata; trusted VLAN only.
void writeDeviceInfo(Print& p) {
  p.print(F("name=GevinoModbus_NPN_1.5"));
  p.print(F("\nmac="));  printMac(p, mac);
  p.print(F("\nip="));   printIp(p, Ethernet.localIP());
  p.print(F("\nmask=")); printIp(p, Ethernet.subnetMask());
  p.print(F("\ngw="));   printIp(p, Ethernet.gatewayIP());
  p.print(F("\ndns="));  printIp(p, Ethernet.dnsServerIP());
  p.print(F("\nbuild=")); p.println(firmwareBuildStamp);
  p.print(F("\nota="));
#if GEVINO_OTA_SBOOT_AVAILABLE == 0
  p.println(0);
#else
  p.println(1);
#endif
  p.print(F("\nclients=")); p.println(modbusTCPServer.clientCount());
  p.print(F("\nuptime=")); p.println(millis() / 1000);
  p.print(F("\ndiscovery=")); p.print(discoveryState());
  p.print(':'); p.print(discoveryRemainingMs() / 1000);
  p.print(':'); p.print(discoveryRxCount());
  p.print(':'); p.print(discoveryTxCount());
  p.print(':'); p.print(discoveryLastSendOkValue());
  p.print(':'); p.print(discoveryLastBeginOkValue());
  p.print(':'); p.print(discoveryLastRemoteValue());
  p.print(':'); p.println(discoveryLastBcastOkValue());
}

static void sendDeviceInfo() {
  sendTextHeader();
  writeDeviceInfo(webClient);
}

void resetWebParsing() {
  webLineLen = 0;
  webFirstLine = true;
  webIsPost = false;
  webContentLength = 0;
  webBodyLen = 0;
  webPhase = WEB_HEADERS;
  webCookie[0] = '\0';
  webBody[0] = '\0';
  webLine[0] = '\0';
  webRequestLine[0] = '\0';
}

void dropWebRequest() {
  if (otaUpload.active) {
    gevinoOtaClearHeader();
    otaMaintenance = false;
  }
  gevinoOtaReset(otaUpload);
  resetWebParsing();
  if (webRequestActive == true) {
    webClient.stop();
    webRequestActive = false;
    webRequestLen = 0;
  }
}

// Ethernet 2.0.x caps a single socketSend() at W5100.SSIZE (2048 bytes) but
// EthernetClient::write() still returns the full requested size, so
// Print::print() silently truncates anything longer. WEB_UPDATE_PAGE is
// 2782 bytes, which cut the JavaScript in half and left the Upload button
// with no handler. Always emit long constants in small chunks.
void webPrint(const char* s) {
  const size_t chunkSize = 512;
  size_t remaining = strlen(s);
  while (remaining > 0) {
    size_t chunk = remaining < chunkSize ? remaining : chunkSize;
    webClient.write((const uint8_t*)s, chunk);
    s += chunk;
    remaining -= chunk;
  }
}

void sendHttpOkHtml() {
  webClient.println(F("HTTP/1.1 200 OK"));
  webClient.println(F("Content-Type: text/html; charset=utf-8"));
  webClient.println(F("Connection: close"));
  webClient.println(F("Cache-Control: no-store"));
  webClient.println();
}

// Compact "proof of update" block appended to HTML pages. Kept short so the
// 2048-byte single-write Ethernet limit is never an issue.
void sendFirmwareBuildInfo() {
  webClient.print(F("<section><h2>Firmware build</h2><p class=\"dim\">Compiled: <b>"));
  webClient.print(firmwareBuildStamp);
  webClient.print(F("</b><br>OTA bootloader: "));
#if GEVINO_OTA_SBOOT_AVAILABLE == 0
  webClient.print(F("<span class=\"bad\">disabled</span>"));
#else
  webClient.print(F("<span class=\"ok\">enabled</span>"));
#endif
  webClient.println(F("</p></section>"));
}

void sendHttpRedirect(const char* location, const char* setCookie) {
  webClient.println(F("HTTP/1.1 303 See Other"));
  webClient.print(F("Location: "));
  webClient.println(location);
  if (setCookie != NULL) {
    webClient.print(F("Set-Cookie: "));
    webClient.println(setCookie);
  }
  webClient.println(F("Connection: close"));
  webClient.println(F("Content-Length: 0"));
  webClient.println();
}

void sendHttpError(int code, const char* reason) {
  webClient.print(F("HTTP/1.1 "));
  webClient.print(code);
  webClient.print(' ');
  webClient.println(reason);
  webClient.println(F("Content-Type: text/plain; charset=utf-8"));
  webClient.println(F("Connection: close"));
  webClient.println();
  webClient.println(reason);
}

void sendTextHeader() {
  webClient.println(F("HTTP/1.1 200 OK"));
  webClient.println(F("Content-Type: text/plain; charset=utf-8"));
  webClient.println(F("Connection: close"));
  webClient.println(F("Cache-Control: no-store"));
  webClient.println();
}

int queryInt(const char* query, const char* name) {
  if (query == NULL) {
    return -1;
  }
  const char* param = strstr(query, name);
  if (param == NULL) {
    return -1;
  }
  return atoi(param + strlen(name));
}

// Extracts a form-urlencoded value from a small POST body ("a=1&b=2").
bool bodyValue(const char* name, char* out, size_t outSize) {
  const char* p = strstr(webBody, name);
  if (p == NULL || outSize == 0) {
    return false;
  }
  p += strlen(name);
  size_t n = 0;
  while (*p && *p != '&' && n < outSize - 1) {
    char c = *p++;
    // Minimal percent-decoding for spaces and '%' itself.
    if (c == '%' && p[0] && p[1]) {
      char h[3] = { p[0], p[1], 0 };
      c = (char)strtol(h, NULL, 16);
      p += 2;
    } else if (c == '+') {
      c = ' ';
    }
    out[n++] = c;
  }
  out[n] = '\0';
  return true;
}

bool webAuthenticated() {
  if (webSessionToken == 0) {
    return false;
  }
  const char* p = strstr(webCookie, "gevino=");
  if (p == NULL) {
    return false;
  }
  return (uint32_t)strtoul(p + 7, NULL, 16) == webSessionToken;
}

void setWebSessionCookie(char* buf, size_t size) {
  snprintf(buf, size, "gevino=%08lX; Path=/; HttpOnly; SameSite=Strict",
           (unsigned long)webSessionToken);
}

void sendWebPage() {
  // Read-only view: do NOT re-apply the coil table here. Polling would then
  // overwrite outputs that were changed outside the Modbus table.
  updateDiscreteInput();
  syncOutputStatesFromCoils();

  sendHttpOkHtml();
  webPrint(WEB_IO_HEAD);
  webClient.print(modbusTCPServer.clientCount());
  webPrint(WEB_IO_MID);

  for (int i = 0; i < numDiscreteInputs; i++) {
    int value = modbusTCPServer.discreteInputRead(i);
    webClient.print(F("<tr><td>IN"));
    webClient.print(i + 1);
    webClient.print(F("<td id=\"i"));
    webClient.print(i);
    webClient.print(F("\" class=\""));
    if (value == 1) {
      webClient.print(F("on"));
    } else {
      webClient.print(F("off"));
    }
    webClient.print(F("\">"));
    if (value == 1) {
      webClient.print(F("ON"));
    } else {
      webClient.print(F("OFF"));
    }
    webClient.print(F("<td><a class=\"btn\" href=\"/getinput?i="));
    webClient.print(i);
    webClient.print(F("\" onclick=\"getInput("));
    webClient.print(i);
    webClient.println(F(");return false\">GET</a>"));
  }

  webPrint(WEB_IO_OUTPUT_HEAD);
  for (int i = 0; i < numCoils; i++) {
    int value = outputStates[i];
    webClient.print(F("<tr><td>OUT"));
    webClient.print(i + 1);
    webClient.print(F("<td id=\"o"));
    webClient.print(i);
    webClient.print(F("\" class=\""));
    if (value == 1) {
      webClient.print(F("on"));
    } else {
      webClient.print(F("off"));
    }
    webClient.print(F("\">"));
    if (value == 1) {
      webClient.print(F("ON"));
    } else {
      webClient.print(F("OFF"));
    }
    webClient.print(F("<td><a class=\"btn\" href=\"/toggle?i="));
    webClient.print(i);
    webClient.print(F("\" onclick=\"toggleOutput("));
    webClient.print(i);
    webClient.println(F(");return false\">Toggle</a>"));
  }

  webPrint(WEB_IO_TAIL);
}

void sendDhtPage() {
  sendHttpOkHtml();
  webPrint(WEB_DHT_HEAD);

  webClient.print(F("<p><a class=\"btn\" href=\"/dht?read=1\" onclick=\"getNow();return false\">Get now</a> <button id=\"monBtn\" onclick=\"toggleMon()\">"));
  if (webDhtMonitor) {
    webClient.print(F("Stop polling"));
  } else {
    webClient.print(F("Start polling"));
  }
  webClient.print(F("</button> <span id=\"monState\">"));
  if (webDhtMonitor) {
    webClient.print(F("on"));
  } else {
    webClient.print(F("off"));
  }
  webClient.println(F("</span></p>"));
  webClient.println(F("<noscript>Polling needs JavaScript; Get now still works.</noscript>"));

  webClient.print(F("<p>Status: <span id=\"status\" class=\""));
  if (dhtStatus == 1) {
    webClient.print(F("ok"));
  } else if (dhtStatus == 0) {
    webClient.print(F("bad"));
  } else {
    webClient.print(F("dim"));
  }
  webClient.print(F("\">"));
  if (dhtStatus == 1) {
    webClient.print(F("present / last read OK"));
  } else if (dhtStatus == 0) {
    webClient.print(F("not detected / last read failed"));
  } else {
    webClient.print(F("unknown (no read yet)"));
  }
  webClient.println(F("</span></p>"));

  webClient.print(F("<p>Last humidity: <b id=\"hum\">"));
  if (isnan(lastHumidity)) {
    webClient.print(F("--"));
  } else {
    webClient.print(lastHumidity, 1);
  }
  webClient.println(F(" %</b></p>"));

  webClient.print(F("<p>Last temperature: <b id=\"temp\">"));
  if (isnan(lastTemperature)) {
    webClient.print(F("--"));
  } else {
    webClient.print(lastTemperature, 1);
  }
  webClient.println(F(" &deg;C</b></p>"));

  webClient.print(F("<p>Last good read: <span id=\"age\">"));
  if (lastDhtOkMs == 0) {
    webClient.print(F("never"));
  } else {
    webClient.print((millis() - lastDhtOkMs) / 1000);
    webClient.print(F(" s ago"));
  }
  webClient.println(F("</span></p>"));

  webClient.print(F("<p>Modbus clients: <span id=\"clients\">"));
  webClient.print(modbusTCPServer.clientCount());
  webClient.println(F("</span></p>"));

  if (modbusTCPServer.clientCount() > 0) {
    webClient.println(F("<p class=\"dim\">Web DHT reads are deferred while Modbus clients are connected.</p>"));
  }
  webClient.println(F("<p class=\"dim\">Polling refreshes without reloading. Leaving the page stops it (5 s server timeout). Sensor reads stay at most every 2 s.</p>"));

  webPrint(WEB_DHT_JS);
  if (webDhtMonitor) {
    webClient.println(F("monTimer=setInterval(refreshDht,1000);document.getElementById('monBtn').textContent='Stop polling';"));
  }
  webClient.println(F("</script></body></html>"));
}

void handleWebDht(char* query) {
  if (query != NULL) {
    char* param = strstr(query, "read=");
    if (param != NULL && atoi(param + 5) == 1) {
      webDhtQuery = true;
      webDhtQueryMs = millis();
      lastWebActivityMs = millis();
      sendHttpRedirect("/dht", NULL);
      return;
    }
  }

  sendDhtPage();
}

void sendState() {
  // Read-only view: sample physical inputs and the COMMANDED output state,
  // but never re-apply the coil table. Physical pad level is emitted as pN
  // diagnostics only; it is not what the GUI displays.
  updateDiscreteInput();
  syncOutputStatesFromCoils();
  sendTextHeader();

  for (int i = 0; i < numDiscreteInputs; i++) {
    webClient.print('i');
    webClient.print(i);
    webClient.print('=');
    webClient.println(modbusTCPServer.discreteInputRead(i) == 1 ? 1 : 0);
  }
  for (int i = 0; i < numCoils; i++) {
    // oN is the authoritative COMMANDED state, bound to the GUI.
    webClient.print('o');
    webClient.print(i);
    webClient.print('=');
    webClient.println(outputStates[i] == 1 ? 1 : 0);

    // cN: commanded coil table value (diagnostic / backwards compatibility).
    webClient.print('c');
    webClient.print(i);
    webClient.print('=');
    webClient.println(modbusTCPServer.coilRead(i) == 1 ? 1 : 0);

    // pN: physical pad readback. Informational only - on SAMD21 this reads
    // PORT.IN, which can differ from the command for NPN / active-low outputs.
    webClient.print('p');
    webClient.print(i);
    webClient.print('=');
    webClient.println(digitalRead(outputs[i]) == HIGH ? 1 : 0);
  }

  // Diagnostic: number of rate-limited (skipped) requests per Modbus slot,
  // plus the active minimum interval.
  for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
    webClient.print('s');
    webClient.print(i);
    webClient.print('=');
    webClient.println(modbusTCPServer.skippedRequests(i));
  }
  webClient.print(F("rate="));
  webClient.println(modbusTCPServer.minRequestIntervalMs());

  // Verifiable "proof of update" for scripts / CLI checks.
  webClient.print(F("build="));
  webClient.println(firmwareBuildStamp);
}

void sendDhtState() {
  sendTextHeader();

  webClient.print(F("s="));
  webClient.println((int)dhtStatus);

  webClient.print(F("h="));
  if (isnan(lastHumidity)) {
    webClient.print(F("nan"));
  } else {
    webClient.print(lastHumidity, 1);
  }
  webClient.println();

  webClient.print(F("t="));
  if (isnan(lastTemperature)) {
    webClient.print(F("nan"));
  } else {
    webClient.print(lastTemperature, 1);
  }
  webClient.println();

  webClient.print(F("a="));
  if (lastDhtOkMs == 0) {
    webClient.print(-1);
  } else {
    webClient.print((millis() - lastDhtOkMs) / 1000);
  }
  webClient.println();

  webClient.print(F("q="));
  webClient.println(webDhtQuery ? 1 : 0);

  webClient.print(F("m="));
  webClient.println(webDhtMonitor ? 1 : 0);

  webClient.print(F("c="));
  webClient.println(modbusTCPServer.clientCount());
}

void handleGetInput(char* query) {
  int index = queryInt(query, "i=");
  if (index >= 0 && index < numDiscreteInputs) {
    updateDiscreteInput();
  }
  sendHttpRedirect("/", NULL);
}

void handleToggle(char* query) {
  int index = queryInt(query, "i=");
  bool raw = queryInt(query, "raw=") == 1;

  if (index < 0 || index >= numCoils) {
    if (raw) {
      sendTextHeader();
      webClient.println(F("err=1"));
    } else {
      sendHttpRedirect("/", NULL);
    }
    return;
  }

  // Flip the authoritative COMMANDED state, not a physical pad readback that
  // may disagree with the coil table.
  int value = modbusTCPServer.coilRead(index) == 1 ? 0 : 1;
  modbusTCPServer.coilWrite(index, value);
  updateCoil();
  value = outputStates[index];

  if (raw) {
    sendTextHeader();
    webClient.print('o');
    webClient.print(index);
    webClient.print('=');
    webClient.println(value);
  } else {
    sendHttpRedirect("/", NULL);
  }
}

void handleDhtMon(char* query) {
  int on = queryInt(query, "on=");
  if (on == 0 || on == 1) {
    webDhtMonitor = on == 1;
    if (on == 0) {
      webDhtQuery = false;
    }
    lastWebActivityMs = millis();
  }
  sendTextHeader();
  webClient.print(F("m="));
  webClient.println(webDhtMonitor ? 1 : 0);
}

void handleDhtRead() {
  webDhtQuery = true;
  webDhtQueryMs = millis();
  lastWebActivityMs = millis();
  sendTextHeader();
  webClient.println(F("q=1"));
}

void handleWebSet(char* query) {
  int index = -1;
  int value = -1;

  if (query != NULL) {
    char* param = strstr(query, "i=");
    if (param != NULL) {
      index = atoi(param + 2);
    }
    param = strstr(query, "v=");
    if (param != NULL) {
      value = atoi(param + 2);
    }
  }

  if (index >= 0 && index < numCoils && (value == 0 || value == 1)) {
    modbusTCPServer.coilWrite(index, value);
    updateCoil();
  }

  sendHttpRedirect("/", NULL);
}

// Splits "METHOD /path?query HTTP/1.1" into path + query.
void splitWebRequest(char* path, size_t pathSize, char** query) {
  char* space = strchr(webRequestLine, ' ');
  if (space == NULL) {
    path[0] = '\0';
    *query = NULL;
    return;
  }
  snprintf(path, pathSize, "%s", space + 1);
  char* end = strchr(path, ' ');
  if (end != NULL) {
    *end = '\0';
  }
  *query = strchr(path, '?');
  if (*query != NULL) {
    *(*query) = '\0';
    (*query)++;
  }
}

void handlePasswordChange() {
  char oldPwd[64], newPwd[64];
  if (!bodyValue("old=", oldPwd, sizeof(oldPwd)) ||
      gevinoPasswordHash(oldPwd) != webConfig.passwordHash) {
    sendHttpError(403, "Wrong current password");
    return;
  }
  if (!bodyValue("new=", newPwd, sizeof(newPwd)) || strlen(newPwd) == 0) {
    sendHttpError(400, "New password required");
    return;
  }

  webConfig.magic = GEVINO_CONFIG_MAGIC;
  webConfig.passwordHash = gevinoPasswordHash(newPwd);
  memset(webConfig.reserved, 0, sizeof(webConfig.reserved));
  gevinoWriteConfig(webConfig);   // persisted in the last flash row

  // Force a fresh login with the new password.
  webSessionToken = 0;
  sendHttpRedirect("/login", "gevino=; Path=/; Max-Age=0");
}

void dispatchWebRequest() {
  lastWebActivityMs = millis();

  char path[256];
  char* query;
  splitWebRequest(path, sizeof(path), &query);

  if (!webIsPost && strncmp(webRequestLine, "GET ", 4) != 0) {
    sendHttpError(405, "Method Not Allowed");
    return;
  }

  if (strcmp(path, "/login") == 0) {
    if (webIsPost) {
      char pwd[64];
      if (bodyValue("pwd=", pwd, sizeof(pwd)) &&
          gevinoPasswordHash(pwd) == webConfig.passwordHash) {
        webSessionToken = (millis() ^ ((uint32_t)micros() << 3)) | 1u;
        char cookie[96];
        setWebSessionCookie(cookie, sizeof(cookie));
        sendHttpRedirect("/", cookie);
        return;
      }
    }
    sendHttpOkHtml();
    webPrint(WEB_LOGIN_PAGE);
    return;
  }

  if (strcmp(path, "/logout") == 0) {
    webSessionToken = 0;
    sendHttpRedirect("/login", "gevino=; Path=/; Max-Age=0");
    return;
  }

  // Discovery (unauthenticated on purpose so a scanner with no password can
  // enumerate boards; identity/network metadata only, no control).
  if (strcmp(path, "/api/info") == 0) {
    sendDeviceInfo();
    return;
  }

  // Everything below requires the session cookie.
  if (!webAuthenticated()) {
    sendHttpRedirect("/login", NULL);
    return;
  }

  if (strcmp(path, "/api/network") == 0) {
    if (webIsPost) {
      handleNetworkPost(query);
    } else {
      handleNetworkGet();
    }
    return;
  }

  if (strcmp(path, "/update") == 0) {
    sendHttpOkHtml();
#if GEVINO_OTA_SBOOT_AVAILABLE == 0
    webPrint(WEB_OTA_DISABLED_PAGE);
#else
    webPrint(WEB_UPDATE_PAGE);
#endif
    sendFirmwareBuildInfo();
    return;
  }

  if (strcmp(path, "/password") == 0) {
    if (webIsPost) {
      handlePasswordChange();
    } else {
      sendHttpRedirect("/update", NULL);
    }
    return;
  }

  // Monitor belongs to the DHT page: navigating back to the I/O page (or
  // polling it) stops the sensor reads. Incidental 404s do not.
  if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0 ||
      strcmp(path, "/set") == 0 || strcmp(path, "/io/state") == 0 ||
      strcmp(path, "/getinput") == 0 || strcmp(path, "/toggle") == 0) {
    webDhtMonitor = false;
  }

  if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
    sendWebPage();
    sendFirmwareBuildInfo();
  } else if (strcmp(path, "/set") == 0) {
    handleWebSet(query);
  } else if (strcmp(path, "/getinput") == 0) {
    handleGetInput(query);
  } else if (strcmp(path, "/toggle") == 0) {
    handleToggle(query);
  } else if (strcmp(path, "/io/state") == 0) {
    sendState();
  } else if (strcmp(path, "/dht/state") == 0) {
    sendDhtState();
  } else if (strcmp(path, "/dht/mon") == 0) {
    handleDhtMon(query);
  } else if (strcmp(path, "/dht/read") == 0) {
    handleDhtRead();
  } else if (strcmp(path, "/dht") == 0) {
    handleWebDht(query);
  } else {
    sendHttpError(404, "Not Found");
  }
}

void handleHeaderLine() {
  if (webFirstLine) {
    snprintf(webRequestLine, sizeof(webRequestLine), "%s", webLine);
    webIsPost = strncmp(webLine, "POST ", 5) == 0;
    webFirstLine = false;
  } else if (strncmp(webLine, "Cookie:", 7) == 0) {
    snprintf(webCookie, sizeof(webCookie), "%s", webLine + 8);
  } else if (strncmp(webLine, "Content-Length:", 15) == 0) {
    webContentLength = (uint32_t)strtoul(webLine + 16, NULL, 10);
  }
}

void startOtaUpload(char* query) {
  if (!webAuthenticated()) {
    sendHttpRedirect("/login", NULL);
    finishWebRequest();
    return;
  }

#if GEVINO_OTA_SBOOT_AVAILABLE == 0
  (void)query;
  // 503 (not 200) so the browser/CLI reports a failure instead of implying
  // the image was staged and a reboot is coming.
  sendHttpError(503, "OTA disabled: .sketch_boot bootloader not generated");
  finishWebRequest();
  return;
#else
  uint32_t maxContainer = GEVINO_STAGING_LIMIT - GEVINO_STAGING_BASE;
  if (webContentLength <= GEVINO_HEADER_SIZE || webContentLength > maxContainer ||
      (webContentLength - GEVINO_HEADER_SIZE) > GEVINO_PAYLOAD_MAX) {
    sendHttpError(413, "OTA image too large or too small");
    finishWebRequest();
    return;
  }
  if (isCanDoSerialLog == true) {
    SerialUSB.print("OTA upload start, bytes: ");
    SerialUSB.println(webContentLength);
  }

  // Park outputs, then take Modbus offline for the whole staging phase.
  for (int i = 0; i < numCoils; i++) {
    modbusTCPServer.coilWrite(i, 0);
  }
  updateCoil();
  modbusTCPServer.dropAll();
  otaMaintenance = true;

  gevinoOtaReset(otaUpload);
  otaUpload.active = true;
  otaUpload.remaining = webContentLength;
  otaUpload.lastByteMs = millis();
  const char* crcParam = (query != NULL) ? strstr(query, "crc=") : NULL;
  otaUpload.expectedCrc = (crcParam != NULL)
      ? (uint32_t)strtoul(crcParam + 4, NULL, 16) : 0;
  webPhase = WEB_UPLOAD_BODY;
#endif
}

void onHeadersComplete() {
  char path[256];
  char* query;
  splitWebRequest(path, sizeof(path), &query);

  if (webIsPost && webContentLength > 0) {
    if (strcmp(path, "/update") == 0) {
      startOtaUpload(query);
    } else {
      webPhase = WEB_SMALL_BODY;
    }
    return;
  }

  dispatchWebRequest();
  finishWebRequest();
}

void serviceOtaUpload() {
  // Stream at most 512 bytes per loop pass so the cooperative loop keeps its
  // cadence and can still service the link watchdog.
  int budget = 512;
  while (webClient.connected() && webClient.available() > 0 &&
         otaUpload.remaining > 0 && budget-- > 0) {
    int c = webClient.read();
    if (c < 0) {
      break;
    }
    if (!gevinoOtaPush(otaUpload, (uint8_t)c)) {
      gevinoOtaClearHeader();
      otaMaintenance = false;
      gevinoOtaReset(otaUpload);
      sendHttpError(413, "OTA staging area exhausted");
      finishWebRequest();
      return;
    }
    otaUpload.remaining--;
    otaUpload.lastByteMs = millis();
  }

  if (millis() - otaUpload.lastByteMs > 5000) {
    if (isCanDoSerialLog == true) {
      SerialUSB.println("OTA upload timed out");
    }
    gevinoOtaClearHeader();
    otaMaintenance = false;
    gevinoOtaReset(otaUpload);
    sendHttpError(408, "OTA upload timeout");
    finishWebRequest();
    return;
  }

  if (otaUpload.remaining == 0) {
    bool ok = gevinoOtaFinalize(otaUpload, 0);
    otaUpload.active = false;
    if (ok) {
      sendTextHeader();
      webClient.println(F("OTA staged, rebooting"));
      otaRebootMs = millis();
    } else {
      gevinoOtaClearHeader();
      otaMaintenance = false;
      sendHttpError(400, "OTA validation failed");
    }
    finishWebRequest();
  }
}

void finishWebRequest() {
  // Discard a bounded amount of unread bytes before closing; this avoids an
  // RST that could truncate the response on some Ethernet stacks.
  if (webPhase != WEB_UPLOAD_BODY) {
    for (int i = 0; i < 512 && webClient.available() > 0; i++) {
      webClient.read();
    }
  }
  delay(1); // let the Ethernet chip push the last response bytes
  webClient.stop();
  webRequestActive = false;
  webRequestLen = 0;
  resetWebParsing();
}

void serviceWeb() {
  // An upload in progress is the only long-lived web request; give it its own
  // path so the generic 1 s header timeout cannot kill it.
  if (webPhase == WEB_UPLOAD_BODY && otaUpload.active && webRequestActive) {
    serviceOtaUpload();
    return;
  }

  // Never let a half-read HTTP request occupy the web slot forever while
  // Modbus is busy. Dropping it is cheap; serving it is optional.
  if (webRequestActive && (millis() - webRequestMs) > 1000) {
    dropWebRequest();
    return;
  }

  // The web UI is secondary: if any Modbus master has bytes waiting, do no
  // HTTP work this pass. Better to make the browser wait than a Modbus master.
  if (!otaMaintenance && modbusTCPServer.hasPendingBytes()) {
    return;
  }

  // Check the listening socket at most every webPollIntervalMs. There is one
  // web user only: a new connection takes the slot from the previous one.
  if (millis() - webLastPollMs >= webPollIntervalMs) {
    webLastPollMs = millis();

    EthernetClient newWebClient = webServer.accept();
    if (newWebClient) {
      if (webRequestActive) {
        dropWebRequest();
      }
      webClient = newWebClient;
      webClient.setConnectionTimeout(10);
      webRequestActive = true;
      webRequestLen = 0;
      webRequestMs = millis();
      resetWebParsing();
    }
  }

  if (webRequestActive == false) {
    return;
  }

  while (webClient.connected() && webClient.available() > 0) {
    char c = (char)webClient.read();

    if (webPhase == WEB_SMALL_BODY) {
      if (webBodyLen < sizeof(webBody) - 1) {
        webBody[webBodyLen++] = c;
      }
      if (webContentLength > 0) {
        webContentLength--;
      }
      if (webContentLength == 0) {
        webBody[webBodyLen] = '\0';
        dispatchWebRequest();
        finishWebRequest();
        return;
      }
      continue;
    }

    if (c == '\n') {
      webLine[webLineLen] = '\0';
      if (webLineLen == 0) {
        onHeadersComplete();
        return;
      }
      handleHeaderLine();
      webLineLen = 0;
      continue;
    }
    if (c != '\r' && webLineLen < sizeof(webLine) - 1) {
      webLine[webLineLen++] = c;
    }
  }

  if (webClient.connected() == false || (millis() - webRequestMs) > 1000) {
    dropWebRequest();
  }
}
