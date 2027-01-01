# KoHan Stream for OBS

**English** · [Русский](README.ru.md)

An OBS Studio plugin that streams to **YouTube and Twitch at the same time** from one program.
YouTube is set up in OBS as usual, while Twitch has its own quality settings in the plugin.
It comes with Twitch panels inside OBS and an Android remote.

> A young project. Do a test run before an important stream. Report problems in Issues
> (without keys, tokens or passwords).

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
   - [YouTube sign-in and ads](#youtube-sign-in-and-ads)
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
| One “Go live” button with the state of both platforms | ✅ | ✅ |
| Starts and stops together with the YouTube stream | ✅ | ✅ |
| Picks the encoder of your graphics card (NVIDIA, AMD, Intel) | ✅ | ✅ |
| Twitch chat and stream manager inside OBS | ✅ | ✅ |
| Status panel for both streams, Twitch viewers | ✅ | ✅ |
| Android remote, also from other networks, reconnects by itself | ✅ | ✅ |
| Warning about a muted or silent microphone | ✅ | ✅ |
| Keys and tokens stored encrypted | ✅ | ✅ |
| Update check and install | ✅ | ✅ |
| English, Russian and Ukrainian interface | ✅ | ✅ |
| Twitch title, category and tags from OBS | | ✅ |
| Pre-start checklist | | ✅ |
| Telegram and Discord announcement | | ✅ |
| Markers, timecodes and a post-stream report | | ✅ |
| YouTube sign-in: title, link, viewers ([setup](docs/youtube-ads.md)) | | ✅ |
| YouTube ads from OBS and the phone | | ✅ |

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

There are two ways to let the plugin know about your YouTube stream:

- **Sign in to YouTube (better).** Settings → YouTube sign-in → How to set up. Title, link and chat come straight
  from YouTube, unlisted streams included; you see viewers and can run ads.
  A one-time setup of about 10 minutes: [guide](docs/youtube-ads.md).
- **Channel name only.** In the quick start window or in Settings → Announcement → **your YouTube channel** enter
  `@name`. The plugin then sees **public** streams only and no viewers.

## A regular stream, step by step

**YouTube is the main platform.** Set the title there once; Twitch and the announcement take it from YouTube.

1. Set the title on YouTube (or in OBS when creating the broadcast). In Full, on the **live tab**, you can also
   pick a Twitch category → save to Twitch.
2. For an announcement open **Before going live**, turn on sending it at start and tick the links (Full).
3. Press the big **Go live** button at the top of the panel. In Full a pre-start check opens first.
4. Twitch starts together with YouTube (if starting together is enabled).
5. Under the button you see who is live: **● YouTube** and **● Twitch**, with viewer counts.
6. **End stream** stops everything (after a confirmation).

**Where the YouTube title comes from (Full):** the OBS YouTube broadcast window; if the broadcast was not created
there, from YouTube itself (after sign-in) or from the channel `…/live` page (needs `@name` and a public stream).
The “same title as on YouTube” checkbox is under **Before going live**.

### Twitch only or YouTube only

- **Twitch only:** the “Twitch only” button under the main one. It is a **real stream**, the plugin asks first.
  If YouTube is already live, it is called “Start Twitch” and adds the second stream.
- **YouTube only:** turn off starting Twitch together with YouTube and press “Go live”.

## Panels and tabs

### "Twitch: control"

Always on top: the **Go live / End stream** button, the state of YouTube and Twitch with viewers, a separate
Twitch button, the microphone warning and an update button when a new version is out.

| Tab | What is there |
|---|---|
| **Live** (Full) | Ads, Before going live, Twitch title, category and tags, markers |
| **Manager** | Twitch stream manager |
| **Settings** | One-time setup: Accounts, Stream, Remote, About |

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
- optional: the microphone has been silent for 5 minutes (an unplugged cable, for example). Off by default.

### Picture warning
While you are live, the plugin and the phone warn you if the screen has been black for more than 10 seconds,
or a scene with a game, window or display capture has not changed for a minute. It can be turned off in settings.

### Remote in the background
While connected, the remote stays online even when minimised; a notification shows this. If your phone still
stops the app, remove its battery restrictions.

It watches the "Mic/Aux" devices from the OBS audio settings.

## All settings

| Group | Setting | Notes |
|---|---|---|
| Accounts | Sign in to Twitch | Fills in the username and key |
| | Username and key (manual) | If you prefer not to sign in |
| | YouTube sign-in (Full) | Title, link, viewers, ads |
| | Telegram, Discord (Full) | Where the announcement goes |
| Stream | Announcement (Full) | YouTube channel, text, delay |
| | Pre-start checklist (Full) | Your own items |
| | Resolution | 1920×1080, 1280×720 or same as OBS |
| | Video bitrate | 1000–6000 Kbps, 6000 by default |
| | Start together with YouTube | On by default |
| | Watch the microphone | On by default |
| | Encoder (H.264) | Picked for your graphics card: NVIDIA, AMD, Intel, otherwise x264 |
| | NVENC preset | NVIDIA only: p1 (faster) to p7 (better), p5 by default |
| | Audio bitrate | 96–160 Kbps |
| | Server | `rtmp://live.twitch.tv/app` by default |
| Remote | Remote from other networks | Built-in Tailscale |
| About | Update automatically | On by default |

Quality changes apply the next time Twitch starts. Twitch is encoded separately, so 720p for Twitch does not
affect YouTube. FPS comes from OBS, the keyframe interval is 2 seconds. If the connection drops, the plugin
retries up to 20 times.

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

## YouTube sign-in and ads

Full only. A one-time setup: **Settings → YouTube sign-in → How to set up**, the guide is built into the plugin.
It is also **[on GitHub](docs/youtube-ads.md)**.

After signing in:
- the stream title and link come straight from YouTube, and the phone chat opens for unlisted streams too;
- YouTube viewers are shown in the status and on the phone;
- a **Show ad** button (a 60-second break) appears in OBS and in the remote. Ads require monetization.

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
control audio, watch statistics and viewers, add markers and run ads (Full). If the connection drops, the remote
stays on screen and reconnects by itself. The phone vibrates if a stream drops
or the microphone or picture has a problem.

**Chats in the app.** The Twitch username comes from the plugin. In Full the YouTube chat opens by itself shortly
after the stream starts: for any visibility after signing in to YouTube, and only for **public** streams with just
the `@name`. In Lite paste the link with the stream link button.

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

`%APPDATA%\obs-studio\plugin_config\twitch-second\` holds the plugin settings. The stream key, Twitch and YouTube
tokens, Telegram token and Discord webhook are **encrypted by Windows**: only your account on this computer can read
them. Values saved by older versions are encrypted on first start.

Tailscale node keys are not encrypted. Never share this folder or commit it. After moving to another computer,
sign in again.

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
