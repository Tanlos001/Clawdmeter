#include "homelab.h"
#include <ArduinoJson.h>
#include <string.h>
#include <stdio.h>

// Printable ASCII only: the panel's fonts have nothing else.
static void copy_ascii(char* dst, size_t cap, const char* src) {
    if (!cap) return;
    size_t n = src ? strlen(src) : 0;
    if (n >= cap) n = cap - 1;
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)src[i];
        dst[i] = (c < 0x20 || c > 0x7E) ? '?' : (char)c;
    }
    dst[n] = '\0';
}

bool homelab_is_payload(const char* json) {
    return json && strstr(json, "\"hx\"") != nullptr;
}

bool homelab_parse(const char* json, HomelabData* out) {
    if (!json || !out) return false;
    JsonDocument doc;
    if (deserializeJson(doc, json)) return false;
    if (!doc.is<JsonObject>() || doc["hx"].isNull()) return false;

    HomelabData d = {};

    for (JsonVariant v : doc["sv"].as<JsonArray>()) {
        if (d.n_svc >= HOMELAB_MAX_SVC) break;
        JsonArray a = v.as<JsonArray>();
        if (a.isNull() || !a[0].is<const char*>()) continue;
        HomelabService& s = d.svc[d.n_svc++];
        copy_ascii(s.name, sizeof(s.name), a[0].as<const char*>());
        const int st = a[1].is<int>() ? a[1].as<int>() : HL_PENDING;
        s.state = (st >= HL_DOWN && st <= HL_MAINT) ? (uint8_t)st : (uint8_t)HL_PENDING;
    }

    for (JsonVariant v : doc["st"].as<JsonArray>()) {
        if (d.n_stat >= HOMELAB_MAX_STAT) break;
        JsonArray a = v.as<JsonArray>();
        if (a.isNull() || !a[0].is<const char*>()) continue;
        HomelabStat& s = d.stat[d.n_stat++];
        copy_ascii(s.label, sizeof(s.label), a[0].as<const char*>());
        copy_ascii(s.value, sizeof(s.value), a[1].is<const char*>() ? a[1].as<const char*>() : "");
    }

    for (JsonVariant v : doc["np"].as<JsonArray>()) {
        if (d.n_np >= HOMELAB_MAX_NP) break;
        JsonArray a = v.as<JsonArray>();
        if (a.isNull() || !a[0].is<const char*>()) continue;
        HomelabPlaying& p = d.np[d.n_np++];
        copy_ascii(p.title, sizeof(p.title), a[0].as<const char*>());
        copy_ascii(p.who, sizeof(p.who), a[1].is<const char*>() ? a[1].as<const char*>() : "");
        if (a[2].is<int>()) {
            const int pct = a[2].as<int>();
            p.pct = (int8_t)(pct < 0 ? 0 : pct > 100 ? 100 : pct);
        } else {
            p.pct = -1;
        }
    }

    JsonArray nt = doc["nt"].as<JsonArray>();
    if (!nt.isNull() && nt[0].is<uint32_t>()) {
        d.has_alert = true;
        d.alert_id = nt[0].as<uint32_t>();
        copy_ascii(d.alert_title, sizeof(d.alert_title), nt[1].is<const char*>() ? nt[1].as<const char*>() : "");
        copy_ascii(d.alert_msg, sizeof(d.alert_msg), nt[2].is<const char*>() ? nt[2].as<const char*>() : "");
        if (!d.alert_title[0] && !d.alert_msg[0]) d.has_alert = false;
    }

    if (doc["cy"].is<int>()) {
        const int cy = doc["cy"].as<int>();
        d.cycle_s = (uint16_t)(cy <= 0 ? 0 : cy < 5 ? 5 : cy > 600 ? 600 : cy);
    }

    *out = d;
    return true;
}

void homelab_alert_line(const HomelabData* d, char* out, size_t cap) {
    if (!cap) return;
    out[0] = '\0';
    if (!d || !d->has_alert) return;
    if (d->alert_title[0] && d->alert_msg[0])
        snprintf(out, cap, "%s: %s", d->alert_title, d->alert_msg);
    else
        snprintf(out, cap, "%s", d->alert_title[0] ? d->alert_title : d->alert_msg);
}
