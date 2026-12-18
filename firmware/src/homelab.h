#pragma once
#include <stdint.h>
#include <stddef.h>

// Homelab page data (fork feature). The app forwards a small JSON object that
// a script on the computer writes (`homelab_file`, docs/homelab.md) as its own
// write, separate from the usage payload. It is told apart by the `hx` key:
//
//   {"hx":1,
//    "sv":[["Jellyfin",1],["Valheim",0]],     services: name, 0 down / 1 up /
//                                             2 pending / 3 maintenance
//    "st":[["CPU","12%"],["GPU","48C"]],     stats: label, value
//    "np":[["The Bear S3E4","Living room",42]],      now playing: title, who, % played
//    "nt":[17,"Valheim","Server crashed"],    newest alert: id, title, message
//    "cy":20}                                 cycle: seconds each on the meters
//                                             and the page while idle; 0 off
//
// Every list is optional; an absent one empties that section. Text is kept as
// printable ASCII (anything else reads '?'), cut to the field sizes below.
// Pure: no Arduino, no LVGL, so it runs in the native tests (test_homelab).

#define HOMELAB_MAX_SVC   8
#define HOMELAB_MAX_STAT  4
#define HOMELAB_MAX_NP    2

enum HomelabState : uint8_t { HL_DOWN = 0, HL_UP = 1, HL_PENDING = 2, HL_MAINT = 3 };

struct HomelabService {
    char    name[16];
    uint8_t state;           // HomelabState; unknown values read as HL_PENDING
};

struct HomelabStat {
    char label[8];
    char value[14];
};

struct HomelabPlaying {
    char   title[48];
    char   who[20];
    int8_t pct;              // 0-100 played; -1 unknown
};

struct HomelabData {
    HomelabService svc[HOMELAB_MAX_SVC];
    uint8_t        n_svc;
    HomelabStat    stat[HOMELAB_MAX_STAT];
    uint8_t        n_stat;
    HomelabPlaying np[HOMELAB_MAX_NP];
    uint8_t        n_np;
    bool           has_alert;
    uint32_t       alert_id;
    char           alert_title[32];
    char           alert_msg[96];
    uint16_t       cycle_s;          // `cy`: 0 = no cycling, else 5-600 s
};

// True when `json` is a homelab write (has a top-level "hx" key). Cheap: a
// substring test, so a usage payload never pays for a second parse.
bool homelab_is_payload(const char* json);

// Parse a homelab write. False on malformed JSON or a missing "hx"; `out` is
// then untouched.
bool homelab_parse(const char* json, HomelabData* out);

// The alert as one status line, "Title: message" (or just one of them),
// printable ASCII, cut to `cap`.
void homelab_alert_line(const HomelabData* d, char* out, size_t cap);
