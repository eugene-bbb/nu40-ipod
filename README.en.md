# NU40 iPod

[한국어](README.md) · **English**

An iPod-style handheld that works with an iPhone **over Bluetooth Low Energy only**. No cable is needed. The iPhone app does the heavy lifting (internet, search, music service, text recognition), and the device handles the screen and the knob.

| Part | Details |
|---|---|
| Board | NU40 DK (nRF52840) |
| Display | 2.0" ST7789 TFT, 320×240 landscape |
| Input | ANO encoder (knob + up/down/left/right + OK) |
| Phone app | SwiftUI + CoreBluetooth (iOS 18+) |

## Features

| Menu | What it does |
|---|---|
| **Home** | Clock, battery, weather / next event / phone battery widgets, wallpaper and themes set from the app |
| **Notifications** | Receives iPhone notifications (ANCS) and filters them per app and per sender |
| **Spotify** | Browse and play Spotify songs and podcasts, album cover, transport controls, volume |
| **Apple Music** | Pick and play playlists, albums and recent songs from your library, with song info, cover art, controls and volume |
| **Music remote** | Play / pause, skip and volume for whatever the phone is playing, such as YouTube Music (Bluetooth media keys) |
| **Map** | Public-transit directions. Real-time bus and subway arrival per leg, step-by-step guidance that follows your GPS |
| **Vocabulary** | Make word lists in the app or extract words from a photo, then study on the device with spaced repetition and a daily streak (🔥) |
| **Tamagotchi** | A pet to raise |
| **Books** | Read TXT files added in the app (UTF-8 and EUC-KR/CP949 detected automatically). The reading position is saved per book |
| **Settings** | Device info (battery, charging, link), home widgets, themes |

Controls:

| Input | Action |
|---|---|
| Knob | Move / scroll |
| OK | Select |
| Left | Back |
| Hold OK | Home |
| **Hold OK and turn the knob** | Volume, on any screen |

If you hold the back (left) button while powering on, the stored pairing is erased. Also forget the device in iPhone Settings > Bluetooth.

## Repository layout

| Folder | Contents |
|---|---|
| `firmware/NU40_iPod/` | Device firmware (Arduino, Bluefruit / SoftDevice) |
| `ios/` | iPhone app (XcodeGen project) |
| `tools/app-refresh/` | Scripts that renew the 7-day expiry of a free Apple account (macOS) |
| `docs/PROTOCOL.md` | Device ⇄ app BLE protocol (Korean) |
| `docs/WIRING.md` | Wiring for the TFT and the encoder, orientation settings |

Pin numbers and screen / encoder orientation are set in `firmware/NU40_iPod/Config.h`.

## Build

### 1. Firmware

You need [arduino-cli](https://arduino.github.io/arduino-cli/), the `nucode:nrf52` board package, and the libraries Adafruit GFX, Adafruit ST7735 and ST7789, and U8g2_for_Adafruit_GFX.

```bash
cd firmware
arduino-cli compile --fqbn nucode:nrf52:nu40dk NU40_iPod
arduino-cli upload --fqbn nucode:nrf52:nu40dk -p <board port> NU40_iPod
```

Uploading overwrites whatever firmware was on the board. The program area is about 60% full, so check the size when you add features.

- If the encoder board is mounted rotated by 180°, keep `ENCODER_BOARD_ROTATED_180` at 1 in `Config.h` (the default). Use 0 for the original orientation, and set `REVERSE_ENCODER` to 1 if the knob turns the wrong way.
- If the voltage reads high while charging, correct it with `CHARGE_V_OFFSET_MV`.

### 2. iPhone app

You need Xcode, [XcodeGen](https://github.com/yonaskolb/XcodeGen), and a real iPhone (Bluetooth does not work in the simulator).

```bash
cd ios
cp Config/Keys.example.xcconfig Config/Keys.local.xcconfig   # key file, see below
xcodegen generate
open NU40iPod.xcodeproj
```

**Change `DEVELOPMENT_TEAM` in `ios/project.yml` to your own Apple developer team ID** (or pick a Team under Signing & Capabilities in Xcode), then install on your iPhone. With a free account, also change `PRODUCT_BUNDLE_IDENTIFIER` (`com.nucode.nu40ipod`) to a value of your own.

After the first install, the app opens only once you trust it on the iPhone: **Settings > General > VPN & Device Management > Developer App > Trust**.

#### Auto-renewing the 7-day expiry (free Apple account)

An app installed with a free account stops opening after 7 days. With `tools/app-refresh/` turned on, your Mac rebuilds and reinstalls it before that happens. (A paid developer account lasts a year, so you do not need this.)

**Install by hand once** with the steps above, then turn it on.

```bash
xcrun devicectl list devices    # find your iPhone's name or identifier
```

```bash
./tools/app-refresh/install.sh "My iPhone"
```

- It checks every 3 hours. With less than 3 days left, it opens a Terminal window and reinstalls, then shows a notification. It also reinstalls once right after you turn it on.
- The Mac must be on and logged in, and the iPhone on the same Wi-Fi or plugged in. If the iPhone is not seen by the last day, you get a warning.
- If the repository is under Desktop or Documents, you may have to allow Terminal to access that folder.
- It builds whatever code is on the Mac at that moment. If the build is broken, the reinstall fails and you are notified.
- Logs: `check.log` and `build.log` in `~/Library/Application Support/nu40ipod-refresh/`
- Run `install.sh` again if the repository or the iPhone changes. Turn it off with `./tools/app-refresh/install.sh --remove`
- The script messages are in Korean.

### 3. First connection

1. Power on the device. The top-left of the home screen shows a waiting message.
2. Open the app. It finds the device and iOS shows a pairing prompt. Allow it.
3. Once connected, the clock is set and the battery is shown. For notifications, allow the "share system notifications" request that iOS asks during pairing.

## Keys you provide

No secret is stored in this repository. Prepare only the keys for the features you want.

| Feature | What you need | Where to get it | Where to put it |
|---|---|---|---|
| Real-time bus arrivals | Service key | data.go.kr, "Seoul bus arrival information" service | `BUS_SERVICE_KEY` in `Keys.local.xcconfig`, or in the app under Map > Keys |
| Real-time subway arrivals | API key | data.seoul.go.kr, "real-time subway arrival" | `SUBWAY_SERVICE_KEY`, or in the app under Map > Keys |
| Transit routes | ODsay key | [ODsay Lab](https://lab.odsay.com) | **In the app**, Map > Keys |
| Place search (optional) | Naver Search API ID / Secret | Naver Developers | **In the app**, Map > Keys. Without it, Apple Maps search is used |
| Spotify | Client ID | Create an app in the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) | **In the app**, Music screen. Register the redirect URI `nu40ipod://spotify-callback` |

- `Keys.local.xcconfig` is git-ignored, so it never reaches GitHub. The app builds fine with it empty, and values typed in the app are stored only in the iPhone Keychain and take precedence.
- Spotify sign-in happens on Spotify's own login page, and the app never sees your password. Playback control may require a Spotify Premium account.
- Real-time arrivals support **Seoul** buses and subways only. Elsewhere you get route search only.

## Privacy

- Weather and directions use your location. Weather sends an approximate location to Open-Meteo. Directions send start and end coordinates to the ODsay and Seoul city APIs.
- Background location is used only while turn-by-turn guidance is running.
- Books, vocabulary and favorites stay on the phone.

## Known limits

- When Spotify falls asleep in the background, the device wakes it with the Bluetooth play key and then starts playback. This may not work after the app was force-quit or the phone restarted; open Spotify once in that case. It does not try while another app is playing audio.
- The device does not store book text. It fetches the lines it needs over BLE, so the iPhone must be in range with the app not killed while you read.
- Charging is detected from USB power (VBUS). The board must charge the battery through USB-C for this to be accurate.
- Real-time arrival data is Seoul only.

See [docs/PROTOCOL.md](docs/PROTOCOL.md) for the protocol details.
