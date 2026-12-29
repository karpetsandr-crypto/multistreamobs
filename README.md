# KoHan Stream for OBS

**English** · [Русский](README.ru.md)

An OBS Studio plugin that streams to **YouTube and Twitch at the same time** from one program.
YouTube is set up in OBS as usual, while Twitch has its own quality settings in the plugin.
It comes with Twitch panels inside OBS and an Android remote.

> ⚠️ **Early version.** It has not been tested in real broadcasts yet. Do a test run before an actual
> stream. Report problems in Issues (without keys, tokens or passwords).

The code was written with AI assistance (Claude), based on the ideas and direction of KoHanGL.

## Contents

1. [Features](#features)
2. [Requirements](#requirements)
3. [Install](#install)
4. [First-time setup](#first-time-setup)
5. [A regular stream, step by step](#a-regular-stream-step-by-step)
6. [Panels and tabs](#panels-and-tabs)
7. [All settings](#all-settings)
8. [Telegram and Discord announcement](#telegram-and-discord-announcement)
9. [Markers and the post-stream report](#markers-and-the-post-stream-report)
10. [Android remote](#android-remote)
11. [Updating and uninstalling](#updating-and-uninstalling)
12. [Troubleshooting](#troubleshooting)
13. [Where secrets are stored](#where-secrets-are-stored)
14. [Building from source](#building-from-source)

## Features

There are two editions: **Lite** (streaming and control only) and **Full** (plus tools for running a show).

| | Lite | Full |
|---|:---:|:---:|
| Second stream to Twitch with its own bitrate and resolution | ✅ | ✅ |
| Starts and stops together with the YouTube stream | ✅ | ✅ |
| Twitch chat and stream manager inside OBS | ✅ | ✅ |
| Status panel for both streams | ✅ | ✅ |
| Android remote, also from other networks | ✅ | ✅ |
| Warning about a muted or silent microphone | ✅ | ✅ |
| Update check and install | ✅ | ✅ |
| English, Russian and Ukrainian interface | ✅ | ✅ |
| Twitch title, category and tags from OBS | | ✅ |
| Pre-start checklist | | ✅ |
| Telegram and Discord announcement | | ✅ |
| Markers, timecodes and a post-stream report | | ✅ |

Your main OBS settings (for YouTube) are not changed.

## Requirements

- Windows 10 or 11 (x64)
- **OBS Studio 33.0.3**
- A GPU with hardware H.264 encoding (NVIDIA NVENC recommended) or a powerful CPU (x264)
- Upload speed with headroom for two streams. For example, YouTube 9000 + Twitch 6000 Kbps is
  15 Mbps, so you need at least 20–25 Mbps of upload
- For the remote: Android 7.0 or newer

## Install

Everything is in **Releases**; nothing to compile.

1. Close OBS.
2. Download and run **one** installer:
   `kohan-stream-full-setup.exe` (Full) or `kohan-stream-lite-setup.exe` (Lite).
   It is not signed: in the Windows warning choose "More info" → "Run anyway".
3. Disable other multistream plugins (such as Aitum Multistream), or Twitch may get two streams.
4. Open OBS. On the first run the panels appear by themselves and a **"Quick start"** window opens.

You can drag the **"Twitch: control"**, **"Twitch: status"** and **"Twitch: chat"** panels anywhere; OBS
remembers the layout. Bring back a closed panel from the **"Docks"** menu.

## First-time setup

You do this **once**. Everything is saved automatically; there is no "Save" button for settings.

### 1. YouTube

Set it up as usual: OBS → "Settings" → "Stream". The plugin does not touch it.

### 2. Twitch

Press **"Sign in to Twitch"** in the quick start window or in "Settings" → "Twitch". A browser opens:
confirm access. **Your username and stream key are filled in automatically**; nothing to copy.

The plugin asks for two permissions: manage your broadcast information and read your stream key.

If you prefer not to sign in, enter them by hand: "Settings" → "Twitch" → "Username and key (manual)".
The key is on Twitch: Creator Dashboard → "Settings" → "Stream".

**The key is the password to your broadcast. Never show it on stream or send it to anyone.**

### 3. Chat and manager

For chat, sign in to Twitch once more inside the "Twitch: chat" panel (and on the "Manager" tab).
It is a separate sign-in because of how the Twitch website works.

### 4. YouTube link (Full only)

In the quick start window or "Settings" → "Announcement: what to write" → **"Your YouTube channel"**, enter your channel `@name`.
The plugin builds `https://youtube.com/@name/live`, which always leads to the current stream,
so there is nothing to change before each broadcast.

## A regular stream, step by step

**YouTube is the main platform.** Set the title there once; Twitch and the announcement take it from YouTube.

1. Set the title on YouTube (or in OBS when creating the broadcast). In Full you can also pick the Twitch
   category on the **"Stream"** tab → **"Save to Twitch"**.
2. For an announcement, tick "Send announcement on start" and choose the links (Full).
3. Press **"Check and go live"** (Full) or the usual OBS "Start Streaming" button.
4. Twitch starts together with YouTube (if "Start together with YouTube" is on).
5. Keep an eye on the "Twitch: status" panel.
6. Stop streaming in OBS; Twitch stops with it.

**How the YouTube title is read (Full):** from the OBS "YouTube Broadcast Setup" window. Press
**"Create broadcast"** (or "Create broadcast and start streaming") and the plugin puts that title on Twitch at
once and uses it in the announcement. Any privacy setting works. It needs your YouTube account connected in OBS.

If you stream with a stream key, without that window, the plugin reads the title from your channel's `…/live`
page after you go live: it needs your `@name` and a **public** stream. "Twitch title same as on YouTube" is on
by default. The plugin never changes anything on YouTube.

### Twitch only or YouTube only

- **Twitch only:** the "Twitch only" button at the top of the control panel. It is a **real broadcast**, and the
  plugin asks to confirm. If YouTube is already live, the same button reads "Start Twitch" and adds the second stream.
- **YouTube only:** untick "Start together with YouTube" and start streaming in OBS.

## Panels and tabs

### "Twitch: control"

The Twitch start/stop button, the stream state, the microphone warning and the update button
(when a new version is out) are always visible at the top.

| Tab | What is there |
|---|---|
| **Stream** (Full) | What you need before each stream: title, category, tags, announcement, pre-start check, markers |
| **Manager** | Twitch stream manager |
| **Settings** | What you set up once |

### "Twitch: status"

A separate panel to keep in sight. For each platform (YouTube and Twitch): state, time live, bitrate,
dropped frames and data sent. Below: FPS, CPU load, render lag and skipped encoding frames.

Colour of the "live" label: green is fine, yellow means the network is struggling or reconnecting,
red means heavy congestion.

### "Twitch: chat"

Your channel chat. The username comes from the settings.

### Microphone warning

While live, OBS and the phone warn you if:
- the microphone has been muted for more than 10 seconds;
- the microphone is on but has been silent for 2 minutes (an unplugged cable, for example).

It watches the "Mic/Aux" devices from the OBS audio settings.

## All settings

| Section | Setting | Notes |
|---|---|---|
| Twitch | Sign in to Twitch | Fills in username and key |
| | Username and key (manual) | If you prefer not to sign in |
| Quality and start | Resolution | 1920×1080, 1280×720 or same as OBS |
| | Video bitrate | 1000–6000 Kbps, default 6000 |
| | Start together with YouTube | On by default |
| | Warn about a silent microphone | On by default |
| Phone remote | Remote from other networks | Built-in Tailscale |
| Advanced | Encoder (H.264) | NVENC by default |
| | NVENC preset | p1 (faster) to p7 (better quality), default p5 |
| | Audio bitrate | 96–160 Kbps |
| | Server | `rtmp://live.twitch.tv/app` by default |
| About and updates | Update automatically | On by default |

Quality changes apply the next time Twitch starts. Twitch is encoded separately, so 720p for Twitch
does not affect YouTube. FPS follows OBS; keyframes are every 2 seconds. If the connection drops,
the plugin tries to reconnect up to 20 times.

Follow the [Twitch simulcasting guidelines](https://help.twitch.tv/s/article/simulcasting-guidelines).

## Telegram and Discord announcement

Full only. Everything is set up on the **"Settings"** tab.

### Telegram

1. Open [@BotFather](https://t.me/BotFather) in Telegram, send `/newbot`, choose a name and a username.
2. BotFather sends a **token**, a long string. It is the bot's password; do not share it.
3. In your channel: "Manage channel" → "Administrators" → "Add administrator" →
   find the bot by its username and allow it to post messages.
4. In OBS: "Settings" → "Telegram":
   - **Bot token**: paste the string from BotFather;
   - **Channel**: `@channel_name` (for the link `t.me/mychannel` it is `@mychannel`).

### Discord

1. Channel settings → "Integrations" → "Webhooks" → "New Webhook" → "Copy Webhook URL".
2. Paste it into "Settings" → "Discord".

Leave the fields empty for a service you do not use.

### Message text

| Placeholder | Replaced with |
|---|---|
| `{title}` | YouTube stream title (from Twitch only if no YouTube channel is set) |
| `{game}` | Twitch category |
| `{twitch}` | Twitch link |
| `{youtube}` | Direct link to the current YouTube stream |

If there is no data for a placeholder, or its link is unticked, **the whole line** is removed.

- **"Preview"** shows the message without sending anything.
- **"Send test"** **really** publishes the message (it asks first).
- On stream start the announcement is sent after a delay (60 seconds by default, 10 to 600).
- Restarting the stream within 15 minutes does not send it again.

## Markers and the post-stream report

Full only.

- A marker notes an interesting moment: a button on the "Stream" tab, on the phone, or a hotkey
  (OBS → "Settings" → "Hotkeys" → "KoHan Stream: add marker").
- Markers can only be added while live.
- After the stream a **report** is created with duration, average bitrate, dropped frames and
  timecodes for your YouTube description. Use "Open reports folder".
- YouTube needs at least three timecodes, 10 seconds or more apart, to create chapters.

The **pre-start check** shows whether the microphone is on, which scene is selected, whether the key
is entered and the replay buffer is running, plus your own items ("Settings" → "Pre-start checklist").

## Android remote

From the phone you can start and stop YouTube and Twitch, record, save a replay, switch scenes,
control audio, watch statistics and add markers (Full). The phone vibrates if a stream drops
or the microphone has a problem.

**Chats in the app.** The Twitch username comes from the plugin. In Full, if your YouTube `@name` is set in the
plugin, the YouTube chat opens by itself shortly after a **public** stream starts. For an unlisted or private stream,
or in Lite, paste the link with the stream link button.

### Connecting

1. Install `kohan-remote-full.apk` or `kohan-remote-lite.apk` from Releases
   (Android asks to allow installing from this source).
2. In the app press **"+ Add computer"**. You can keep a list of several computers.
3. Choose **"From my network"** or **"From another network"** and follow the steps. "← Back"
   (and the phone's back button) returns to the previous step.

Next time pick the computer and press the button: it connects right away.

### From your network (same Wi-Fi)

1. In OBS: "Tools" → "WebSocket Server Settings" → enable the server and authentication.
2. Press "Show Connect Info": OBS shows a QR code.
3. In the app press **"Scan QR code"**. Address, port and password are filled in
   (you can also type them).
4. If it does not connect, allow OBS through Windows Firewall on private networks.

With Radmin VPN, Hamachi or another virtual network on the PC, the QR code may hold its address
(for example `fdfd::…` or `26.…`). The app takes the password from the code; type the home IP yourself:
the plugin shows it under "Phone remote".

### From another network (mobile data)

Tailscale is built in; you do not need to install it separately.

1. On the PC: "Settings" → "Phone remote" → "Remote from other networks" → "Sign in to Tailscale".
2. On the phone: "From another network" → step 2 → "Sign in to Tailscale", **the same** account.
3. Type the WebSocket password (or scan the QR code) and press "Connect".

With several computers Tailscale names them `obs-pc`, `obs-pc-1` and so on. The plugin shows the name;
type it in the app.

OBS must be open and the PC awake. The sign-in expires after a while; repeat it then.
**Do not forward port 4455 on your router.**

## Updating and uninstalling

- The **plugin** checks Releases when OBS starts. With "Update automatically" the new version is
  downloaded and installed after you close OBS (Windows asks for permission). Without it an
  "Update to …" button appears. Manual check: "Settings" → "About and updates".
- You can also install a new version **over the old one**. Settings are kept.
- The **app** shows an "Update to …" button by itself.
- **Uninstall:** Windows "Settings" → "Apps" → "KoHan Stream". Settings stay in
  `%APPDATA%\obs-studio\plugin_config\twitch-second\`; delete the folder if you do not need them.

## Troubleshooting

| Problem | What to check |
|---|---|
| No panels | Enable them in the "Docks" menu. Make sure OBS is 33.0.3 |
| Twitch does not start | Is the key entered? Details in "Help" → "Log Files" |
| Twitch keeps dropping | Is there enough upload speed? Lower the bitrate or resolution |
| Dropped frames | Network: lower the bitrate |
| Skipped encoding or render lag | GPU or CPU is overloaded: lower preset, 720p, cap the game's FPS |
| Empty chat | Sign in to Twitch on the "Settings" tab |
| "Sign in to Twitch" or no stream key | "Settings" → "Sign in to Twitch" |
| QR code does not scan | Allow the camera or type the details by hand |
| Telegram: error 401 | Wrong bot token |
| Telegram: error 400 or 403 | Wrong channel name, or the bot is not an admin |
| Remote does not connect | OBS open, WebSocket server enabled, same password, same network or Tailscale sign-in on both |
| `device with nodekey ... already exists` | Remove `obs-pc` / `obs-phone` in the [Tailscale console](https://login.tailscale.com/admin/machines), then delete `%APPDATA%\obs-studio\plugin_config\twitch-second\tailscale` (with OBS closed) or clear the app data, and sign in again |

## Where secrets are stored

`%APPDATA%\obs-studio\plugin_config\twitch-second\` holds the stream key, tokens, webhook and Tailscale
node keys **in plain text**. Never share this folder or commit it.

## Building from source

GitHub Actions (`.github/workflows/build.yml`) builds on every push and, if it succeeds, publishes a
release with the installers and APKs.

| Folder | Contents |
|---|---|
| `src/` | OBS plugin (C++, Qt) |
| `data/locale/` | plugin translations |
| `android/` | remote app |
| `link/` | built-in Tailscale (Go) |

For a complete build set these in Settings → Secrets and variables → Actions:

| Name | Type | Purpose |
|---|---|---|
| `TWITCH_CLIENT_ID` | variable | So users do not have to enter a Client ID |
| `ANDROID_KEYSTORE_BASE64` | secret | Permanent APK signing key |
| `ANDROID_KEYSTORE_PASSWORD` | secret | Password of that key |

**Client ID:** create an app at <https://dev.twitch.tv/console/apps>
(Redirect URL `http://localhost`, client type `Public`) and copy the Client ID. No Client Secret is needed.

**APK signing key** (without it a new app version will not install over the old one):

```
keytool -genkeypair -keystore release.keystore -alias twitch-second -keyalg RSA -keysize 2048 -validity 10000
```

The store and key passwords must be the same. The file as base64 (PowerShell):

```
[Convert]::ToBase64String([IO.File]::ReadAllBytes("release.keystore"))
```

Never commit the key file or its password. Keep a backup somewhere safe.

## License

By **KoHanGL**. GPL-2.0, see [LICENSE](LICENSE). Not affiliated with OBS Project, Twitch, YouTube,
Telegram, Discord or Tailscale.
