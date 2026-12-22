# ExteraOcean Desktop

Windows client for the OceanGram server, a fork of
[OceanGram Desktop](https://github.com/ilitovdanya/oceangram-desktop) (branch `og13`).

Production endpoint: `2.26.197.86:2398` (DC 2). API layer: **232**. Base: Telegram Desktop **7.3.3**
(`telegramdesktop/tdesktop`, commit pinned in `.github/workflows/build-exe.yml`).

`patch/apply.py` changes the upstream source:

- server: DC 2 at `2.26.197.86:2398`, no built-in IPv6 addresses, the server's RSA keys;
- name ExteraOcean: window title, file properties (`ExteraOcean Desktop`), data folder `%APPDATA%\ExteraOcean`;
- its own Windows ids (installer AppId, notification AppUserModelID, toast activator, shortcuts), so it
  installs next to Telegram Desktop and OceanGram Desktop without sharing settings or notifications;
- ExteraOcean icons from `patch/art` (window, taskbar, tray, .exe, installer);
- OceanGram features from `patch/files`: «Деньги» (GRAM) and the profile balance pill.
- Settings > «ExteraOcean», as on Android: ghost mode (no read receipts, «typing», online, story views),
  «Сохранять удалённые сообщения», «Профиль v2» (gift bubbles circling the profile photo), plugins;
- plugins as in ExteraOcean Android: `.plugin` files in Python with the Android SDK names (`base_plugin`,
  `ui.settings`, `ui.bulletin`, `client_utils`...). The SDK and the plugin host are in `patch/plugins`; the
  build ships an embeddable Python 3.11 in `python\` next to the exe. Send hooks, settings, message menu
  items, bulletins and the clipboard work; Java and MTProto hooks are accepted and do nothing on desktop.

Auto-update and crash reports are turned off at build time.

## Build

A push to `main` that touches `patch/`, `installer/` or the workflow starts **Build ExteraOcean Desktop**
(or run it from the Actions tab). The first run builds the libraries (Qt, WebRTC, FFmpeg...) and can take
several hours; if the Libraries job runs out of time, run the workflow again, it continues from the saved
progress. The result is attached to the run: `ExteraOcean-Setup-<version>.exe` and a portable zip.
