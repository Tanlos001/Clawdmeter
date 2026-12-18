# Homelab page (fork feature)

This fork (`Tanlos001/Clawdmeter`) adds a second page to the board: your
homelab at a glance, plus ntfy alerts that pop up and chime like a Claude
Code alert.

- **Services**: up to eight Uptime Kuma monitors, each with a coloured dot
  (green up, red down, amber pending, grey maintenance). Down ones are listed
  first.
- **Stats**: up to four values, by default CPU load, RAM used, GPU
  temperature and free space on one drive.
- **Now playing**: up to two Jellyfin streams with a progress bar.
- **Alerts**: a new message on your ntfy topic chimes and shows on the
  status line with Clawd pointing, the same way a "Waiting for you!" alert
  does. Tap to dismiss; it also ends on its own after two minutes.

**Swipe left or right on the meters** to open the page. A tap, another
swipe or any button closes it, and it goes back to the meters by itself after
90 seconds. With `$CycleSec` set in the script (20 by default), the board
also flips between the meters and the page on its own while idle, never over
an alert, the screensaver face or a dark panel. If no data has arrived for three minutes the title reads
"Homelab (stale)".

## How the data gets there

```
Clawdmeter-Homelab.ps1  ──writes──▶  %LOCALAPPDATA%\Clawdmeter\homelab.json
(Task Scheduler, every 15 s)                  │
                                              ▼
                         Clawdmeter app (this fork) ──Bluetooth──▶ board
```

The board has no Wi‑Fi code of its own. The script gathers everything on the
computer, and the app forwards the file over the Bluetooth link it already
has, as a separate write from the usage payload. The app re‑reads the file
every 5 seconds, sends it when it changes and again every 60 seconds.

## Setup on the server

1. **Install this fork's app and firmware.** Install the `.msi` from this
   fork's Releases page. The fork's app gets firmware from this fork's
   releases, so **Flash** (USB) or the Bluetooth update on the Device page
   installs the Homelab firmware. If it still offers upstream firmware, remove
   any `release_repo` line from `%LOCALAPPDATA%\Clawdmeter\config`.
2. **Uptime Kuma status page.** In Uptime Kuma open **Status Pages → New
   Status Page**, name it anything, set the slug to `homelab`, add the
   monitors you want on the board and save. The script reads its public
   API, so it needs no Kuma login.
3. **Jellyfin API key.** In Jellyfin open **Dashboard → API Keys → +**, name it
   `Clawdmeter`, and copy the key.
4. **Edit the settings block** at the top of
   `tools/homelab/Clawdmeter-Homelab.ps1`: `$JellyfinApiKey`, your ntfy
   topics, the drive letter in `$Drives`, and optional short names in
   `$NameMap` (for example `@{ 'Jellyfin (media.example.com)' = 'Jellyfin' }`).
   Copy the script somewhere permanent, such as `C:\Scripts\`.
5. **Test it once**, as the Windows user that runs the Clawdmeter app:

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File C:\Scripts\Clawdmeter-Homelab.ps1 -Once -Verbose
   ```

   It prints the JSON it wrote. Swipe on the board: the page should fill in
   within a few seconds.
6. **Run it at sign in:**

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File C:\Scripts\Clawdmeter-Homelab.ps1 -Install
   ```

   This registers a hidden Task Scheduler task, "Clawdmeter Homelab", that
   restarts itself if it crashes. `-Uninstall` removes it.

## The file format

One JSON object, at most 500 bytes once compacted (the board's receive
buffer; the script keeps it under 480). The `hx` key marks it. Every list is
optional, and a missing list empties that section on the board.

```json
{"hx":1,
 "sv":[["Jellyfin",1],["Valheim",0]],
 "st":[["CPU","12%"],["GPU","48C"]],
 "np":[["The Bear S3E4","Living room",42]],
 "nt":[1797583805,"Valheim","Server crashed"]}
```

| Key | Meaning |
| --- | --- |
| `hx` | Marks a Homelab write. Required. |
| `sv` | Services: `[name, state]`, state `0` down, `1` up, `2` pending, `3` maintenance. At most 8; names up to 15 characters. |
| `st` | Stats: `[label, value]`, at most 4; labels up to 7 characters, values up to 13. |
| `np` | Now playing: `[title, who, percent]`, at most 2; percent optional. |
| `cy` | Cycle: seconds on the meters, then on the page, while idle. `0` or absent = only on a swipe; otherwise 5 to 600. |
| `nt` | Newest alert: `[id, title, message]`. The board chimes once per new `id` (the script uses the ntfy message's Unix time), never for the first one it sees after starting, and never in quiet hours. |

Text is shown as printable ASCII only: the script strips accents, and the
board shows anything else as `?`.

Anything can write this file, not just the PowerShell script. A cron job on
Linux writing `~/.config/clawdmeter/homelab.json` works the same way.

## Code map

| Part | Files |
| --- | --- |
| Board: parser (unit tested) | `firmware/src/homelab.h`, `homelab.cpp`, `firmware/test/test_homelab/` |
| Board: page, swipe, alert | `firmware/src/homelab_ui.h`, `homelab_ui.cpp`, `main.cpp` (search `homelab`) |
| App: forwarding | `desktop/crates/clawdmeter-core/src/homelab.rs`, `daemon.rs` (search `homelab`) |
| Script | `tools/homelab/Clawdmeter-Homelab.ps1` |
| Simulator scenario | `firmware/sim/homelab.jsonl` (serial command `homelab on|off|toggle`) |

## Screensaver face (fork feature)

**Device → Screensaver face** picks the face's colours: **Clawd** (the
theme's, as upstream) or **Black**, with **Face eyes** in orange, cyan,
pink, green, purple or white. Only the screensaver face changes; the little
Clawd on the meters keeps the theme's colour. Black also saves power on an
AMOLED, whose black pixels are off.

The app sends it as `sf` with every data payload: `t` for the theme's
colours, or the face's colour and its eyes' as twelve hex digits
(`00000000e5ff`). The board keeps the last value in its settings
(`theme_face_set`, `firmware/src/theme_palette.h`). Config keys:
`face_style = clawd|black`, `face_eyes = orange|cyan|pink|green|purple|white`.
