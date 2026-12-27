# Twitch Second Stream for OBS

**English** · [Русский](README.ru.md)

Stream to YouTube and Twitch at the same time from one OBS, with separate settings for Twitch
and an Android remote.

> ⚠️ **Early version.** It has not been tested in real broadcasts yet. Do a test run before an actual
> stream. Report problems in Issues (without keys, tokens or passwords).

## Features

| | Lite | Full |
|---|:---:|:---:|
| Second stream to Twitch with its own bitrate and resolution | ✅ | ✅ |
| Starts and stops together with the YouTube stream | ✅ | ✅ |
| Twitch chat and stream manager inside OBS | ✅ | ✅ |
| Statistics for both streams | ✅ | ✅ |
| Android remote, also from other networks | ✅ | ✅ |
| Warning about a muted or silent microphone, in OBS and on the phone | ✅ | ✅ |
| Update check and one-click update | ✅ | ✅ |
| English, Russian and Ukrainian interface | ✅ | ✅ |
| Twitch title, category and tags from the dock | | ✅ |
| Pre-start checklist | | ✅ |
| Telegram and Discord announcement with title and game from Twitch | | ✅ |
| Markers, timecodes and a post-stream report | | ✅ |

Your main OBS settings (for YouTube) are not changed.

## Requirements

- Windows 10/11 x64, **OBS Studio 33.0.3**
- A GPU with hardware H.264 encoding (NVIDIA NVENC recommended) or a powerful CPU (x264)
- Upload speed with headroom for two streams
- Android 7.0 or newer (for the remote)

## Install

Everything is in **Releases**; nothing to compile.

1. Close OBS.
2. Run **one** installer: `twitch-second-lite-setup.exe` or `twitch-second-full-setup.exe`.
   It is not signed: in the Windows warning choose "More info" → "Run anyway".
3. Disable other multistream plugins so Twitch does not get two streams.
4. In OBS open the "Docks" menu and enable **"Twitch: control"** and **"Twitch: chat"**.

**Updates:** the plugin checks Releases when OBS starts. With "Update automatically" (Settings → About and updates) it downloads the new version and installs it after you close OBS; Windows will ask for permission. Settings are kept.

## Setup

On the **Settings** tab enter your Twitch username and stream key (Twitch → Settings → Stream).
Changes are saved automatically. Sign in to Twitch in the chat and on the Manager tab.

Defaults: H.264, 1920×1080, 6000 Kbps CBR, 2-second keyframes, same FPS as OBS.
The "Start Twitch" button starts a **real broadcast**.

Follow the [Twitch simulcasting guidelines](https://help.twitch.tv/s/article/simulcasting-guidelines).

The plugin language follows OBS, the remote follows the phone, and the installer lets you choose.
English is used for other languages.

## Android remote

1. Install `obs-pult-lite.apk` or `obs-pult-full.apk` from Releases.
2. In OBS: "Tools" → "WebSocket Server Settings" → enable the server and authentication.
3. In the app enter the PC's IP, port (usually 4455) and password from "Show Connect Info".
4. If it cannot connect, allow OBS through Windows Firewall on private networks.

**APK updates:** the app checks Releases on start and offers an "Update to …" button. Installing over the old version needs a permanent signing key (see below); Android will ask you to allow installs from your browser.

### From another network

Tailscale is built in; you do not need to install it separately.

1. On the PC: Settings tab → "Phone remote" → "Remote from other networks" → "Sign in to Tailscale".
2. In the app: "Also connect from other networks" → "Connect" → "Sign in to Tailscale".
3. Use the **same** account both times.

If sign-in shows `device with nodekey ... already exists`, remove `obs-pc` / `obs-phone` in the
[Tailscale console](https://login.tailscale.com/admin/machines), then delete the folder
`%APPDATA%\obs-studio\plugin_config\twitch-second\tailscale` (on the PC, with OBS closed) or clear the
app data (on the phone), and sign in again.

OBS must be open and the PC awake. The sign-in expires after a while; repeat it then.
**Do not forward port 4455 on your router.**

## Full version: the Assistant tab

- **Twitch sign-in** (for the title and game in announcements): create an application at
  <https://dev.twitch.tv/console/apps> (Redirect URL `http://localhost`, type `Public`), paste the
  Client ID and press "Sign in to Twitch". No Client Secret is needed.
- **Telegram:** create a bot with @BotFather and make it an admin of your channel.
- **Discord:** channel settings → Integrations → Webhooks.
- **Markers:** button in OBS or on the phone, or a hotkey (Settings → Hotkeys).
- A **report** with timecodes is created after the stream ends.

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

### APK signing key

Add the repository secrets `ANDROID_KEYSTORE_BASE64` and `ANDROID_KEYSTORE_PASSWORD`
(Settings → Secrets and variables → Actions). The key alias is `twitch-second`. Never commit the key.

## License

By **KoHanGL**. GPL-2.0, see [LICENSE](LICENSE). Not affiliated with OBS Project, Twitch, YouTube or Tailscale.
