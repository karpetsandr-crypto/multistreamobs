# YouTube sign-in: title, viewers and ads

**Full** edition only. After signing in, the plugin takes the stream title and link straight from YouTube,
shows viewers and runs ads. A one-time setup of about 10 minutes, free of charge.

The button does the same as “Insert ad” in the YouTube live dock, but lets you pick the length
(30, 60, 90, 120 or 180 seconds) and works from your phone.

## Why you need your own Google Cloud project

Starting ads on your channel requires your permission. You create your own key at Google, and the plugin
talks to YouTube directly from OBS on your computer. Neither the plugin author nor anyone else gets
access to your channel.

## Requirements

- For ads: a channel with monetization turned on (the rest works without it).
- KoHan Stream **Full** and the KoHan Remote app (to start ads from the phone).

## 1. Create the key

1. In your browser, sign in to the Google account that holds the channel.
2. Open <https://console.cloud.google.com/auth/overview/personal> (Personal mode).
3. Create a new project or keep the suggested one.
4. **Application type** must be **Desktop app**.
5. Accept the terms and press **Continue**.
6. In the **OAuth client created** window press **Download JSON**. Do it right away: the secret cannot be
   downloaded again after you close the window.

## 2. Enable YouTube Data API

1. Open <https://console.cloud.google.com/apis/library/youtube.googleapis.com>.
2. Check at the top that the same project is selected.
3. Press **Enable**.

## 3. Sign in from the plugin

1. In OBS open the plugin **Settings** tab → **YouTube sign-in**.
2. **Choose the JSON file from Google** → pick the downloaded file.
3. **Sign in to YouTube** → in the browser choose the account (and channel) and allow access.
4. You will see “Signed in to YouTube”.

## Using it

- **In OBS:** on the live tab pick a length and press **Show ad**.
- **On the phone:** the **YouTube ad** section of the remote. Pick a length, press the button and confirm.
  It is active only while you are live on YouTube.

A second ad cannot be started while one is running.

## Troubleshooting

**`client_user_mismatch` error.** Personal mode only allows the account that created the project. This can
happen with Brand Account channels. Create a regular project instead:

1. Create a **new** project in [Google Cloud Console](https://console.cloud.google.com/).
2. Enable YouTube Data API v3 in it.
3. **Google Auth Platform**: fill in the app name and email, audience **External**.
4. **Audience** → **Publish app** (status must be **In production**, otherwise the sign-in expires every
   7 days).
5. **Clients** → **Create client** → **Desktop app** → download the JSON.
6. Google will warn that the app is not verified. It is your own app: **Advanced** → continue.

**“This file does not fit”.** The client type must be **Desktop app**, not Web application.

**An error about YouTube Data API.** Step 2 is missing or another project is selected. Wait a few minutes
after enabling.

**“No live broadcast”.** The YouTube stream is not live yet.

**YouTube rejects the ad.** In YouTube Studio check that monetization is on for both the channel and
this broadcast.

## Security

- Never share the JSON file or the `plugin_config` folder.
- The sign-in token is stored encrypted by Windows.
- To revoke access: <https://myaccount.google.com/permissions>, or press **Sign out** (removes the sign-in
  on this PC).
