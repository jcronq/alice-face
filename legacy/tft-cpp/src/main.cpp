// Alice Face — ESP32 Arduino-flavored C++ port. Drop-in replacement for the
// MicroPython face firmware. Same HTTP surface (GET / for status, POST /state,
// POST /status), same chibi sprite, same state machine.
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include "secrets.h"
#include "ssd1289.h"
#include "face.h"

static constexpr uint16_t PORT = 8080;
static WiFiServer server(PORT);
static uint32_t boot_ms = 0;
static String status_text = "";

static void start_wifi() {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("alice-face");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    Serial.print("wifi: connecting");
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
        delay(250);
        Serial.print(".");
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\nwifi: connected, ip=%s\n", WiFi.localIP().toString().c_str());
    } else {
        Serial.println("\nwifi: failed");
    }
}

// ---------- tiny JSON helpers (no deps) ----------
static String json_escape(const String& s) {
    String o; o.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        switch (c) {
            case '"':  o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n";  break;
            case '\r': o += "\\r";  break;
            case '\t': o += "\\t";  break;
            default:
                if ((uint8_t)c < 0x20) { char buf[8]; snprintf(buf,8,"\\u%04x",c); o += buf; }
                else o += c;
        }
    }
    return o;
}

// Extract a string value for given key from a JSON-ish body. Very forgiving.
// Returns empty string if not found.
static String json_get_string(const String& body, const char* key) {
    String needle = String("\"") + key + "\"";
    int k = body.indexOf(needle);
    if (k < 0) return "";
    int c = body.indexOf(':', k);
    if (c < 0) return "";
    int q1 = body.indexOf('"', c);
    if (q1 < 0) return "";
    // handle escaped quotes minimally
    int q2 = q1 + 1;
    while (q2 < (int)body.length()) {
        if (body[q2] == '\\') { q2 += 2; continue; }
        if (body[q2] == '"') break;
        q2++;
    }
    if (q2 >= (int)body.length()) return "";
    return body.substring(q1 + 1, q2);
}

// ---------- HTTP ----------
static void send_response(WiFiClient& cl, int code, const String& body) {
    const char* reason = "OK";
    if (code == 400) reason = "Bad Request";
    else if (code == 404) reason = "Not Found";
    else if (code == 405) reason = "Method Not Allowed";
    cl.print("HTTP/1.0 "); cl.print(code); cl.print(' '); cl.print(reason); cl.print("\r\n");
    cl.print("Content-Type: application/json\r\n");
    cl.print("Content-Length: "); cl.print(body.length()); cl.print("\r\n");
    cl.print("Connection: close\r\n\r\n");
    cl.print(body);
}

static String build_root_json() {
    size_t count;
    auto names = Face::valid_states(count);
    String j = "{\"state\":\"" + Face::state() + "\"";
    j += ",\"uptime_s\":" + String((millis() - boot_ms) / 1000);
    j += ",\"ip\":\"" + WiFi.localIP().toString() + "\"";
    j += ",\"valid_states\":[";
    for (size_t i = 0; i < count; i++) {
        if (i) j += ",";
        j += "\"";
        j += names[i];
        j += "\"";
    }
    j += "],\"fill_screen_us\":" + String(SSD1289::last_fill_screen_us());
    j += ",\"diff_us\":" + String(Face::last_diff_us());
    j += "}";
    return j;
}

static void handle_request(WiFiClient& cl, const String& method, const String& path, const String& body) {
    if (method == "GET" && path == "/") {
        send_response(cl, 200, build_root_json());
        return;
    }
    if (method == "POST" && path == "/state") {
        String st = json_get_string(body, "state");
        if (st.length() == 0) { send_response(cl, 400, "{\"error\":\"missing state\"}"); return; }
        if (!Face::set_state(st)) {
            String e = "{\"error\":\"unknown state\",\"state\":\"" + json_escape(st) + "\"}";
            send_response(cl, 400, e);
            return;
        }
        send_response(cl, 200, String("{\"state\":\"") + Face::state() + "\"}");
        return;
    }
    if (method == "POST" && path == "/status") {
        String txt = json_get_string(body, "text");
        status_text = txt;
        send_response(cl, 200, String("{\"ok\":true,\"len\":") + status_text.length() + "}");
        return;
    }
    send_response(cl, 404, "{\"error\":\"not found\"}");
}

static void service_client(WiFiClient& cl) {
    cl.setTimeout(2);
    // Read headers
    String head;
    uint32_t t0 = millis();
    while (cl.connected() && millis() - t0 < 2000) {
        while (cl.available()) {
            char c = (char)cl.read();
            head += c;
            if (head.length() >= 4 && head.endsWith("\r\n\r\n")) goto have_head;
            if (head.length() > 8192) goto have_head;
        }
        delay(1);
    }
have_head:
    int nl = head.indexOf("\r\n");
    if (nl < 0) { send_response(cl, 400, "{\"error\":\"bad request\"}"); return; }
    String request_line = head.substring(0, nl);
    int sp1 = request_line.indexOf(' ');
    int sp2 = request_line.indexOf(' ', sp1 + 1);
    if (sp1 < 0 || sp2 < 0) { send_response(cl, 400, "{\"error\":\"bad request\"}"); return; }
    String method = request_line.substring(0, sp1);
    String path = request_line.substring(sp1 + 1, sp2);

    // Content-Length
    int n = 0;
    int clh = head.indexOf("\r\nContent-Length:");
    if (clh < 0) clh = head.indexOf("\r\ncontent-length:");
    if (clh >= 0) {
        int eol = head.indexOf("\r\n", clh + 2);
        String v = head.substring(clh + 17, eol);
        v.trim();
        n = v.toInt();
    }
    String body;
    if (n > 0) {
        body.reserve(n);
        t0 = millis();
        while ((int)body.length() < n && millis() - t0 < 2000) {
            while (cl.available() && (int)body.length() < n) {
                body += (char)cl.read();
            }
            delay(1);
        }
    }
    handle_request(cl, method, path, body);
}

void setup() {
    Serial.begin(115200);
    delay(100);
    Serial.println("\nface: boot");

    SSD1289::init();
    Serial.println("face: lcd init done");

    Face::init();
    Serial.printf("face: fill_screen took %lu us\n", (unsigned long)SSD1289::last_fill_screen_us());

    start_wifi();
    if (MDNS.begin("alice-face")) {
        MDNS.addService("http", "tcp", PORT);
    }

    server.begin();
    Serial.printf("face: http listening on :%u\n", PORT);
    boot_ms = millis();
}

void loop() {
    WiFiClient cl = server.available();
    if (cl) {
        service_client(cl);
        cl.stop();
    }
    Face::tick(millis());
    delay(2);
}
