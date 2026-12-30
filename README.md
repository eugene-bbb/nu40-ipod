# NU40 iPod

**한국어** · [English](README.en.md)

아이팟 같은 손바닥 기기를 **iPhone과 블루투스(BLE)로만** 연결해서 쓰는 프로젝트예요. 케이블 없이 동작하고, 무거운 일(인터넷, 검색, 음악 서비스, 글자 변환)은 폰 앱이 하고 기기는 화면과 노브만 맡아요.

| 부품 | 내용 |
|---|---|
| 보드 | NU40 DK (nRF52840) |
| 화면 | 2.0" ST7789 TFT, 가로 320×240 |
| 입력 | ANO 엔코더 (노브 + 상/하/좌/우 + OK) |
| 폰 앱 | SwiftUI + CoreBluetooth (iOS 18+) |

## 기능

| 메뉴 | 하는 일 |
|---|---|
| **홈** | 시계, 배터리, 날씨·일정 위젯, 배경화면과 테마를 앱에서 꾸밈 |
| **알림** | iPhone 알림(ANCS)을 받아 앱별로 필터링해서 표시 |
| **스포티파이** | Spotify 곡·팟캐스트 선택/재생, 앨범 커버, 재생 컨트롤, 볼륨 |
| **애플 뮤직** | 보관함의 재생목록·앨범·최근 곡 선택/재생, 곡 정보와 커버, 재생 컨트롤, 볼륨 |
| **뮤직 리모컨** | YouTube Music 등 폰에서 틀어 둔 음악의 재생/정지, 곡 넘기기, 볼륨 (블루투스 미디어 키) |
| **지도** | 대중교통 길찾기. 실시간 버스·지하철 도착 시간을 구간마다 표시, 이동 중 단계 자동 진행 |
| **단어장** | 앱에서 단어를 만들거나 사진 속 글자에서 뽑아서 기기에서 암기. 연속 학습은 🔥로 표시 |
| **다마고치** | 키우는 캐릭터 |
| **책** | 앱에 넣은 TXT(UTF-8, EUC-KR/CP949 자동)를 기기에서 읽음. 읽던 위치 저장 |
| **설정** | 기기 정보(배터리·충전 상태·연결), 홈 위젯, 테마 |

기기 조작은 이렇게 해요.

| 입력 | 동작 |
|---|---|
| 노브 | 이동 / 스크롤 |
| OK | 선택 |
| 왼쪽 | 뒤로 |
| OK 길게 | 홈으로 |
| **OK를 누른 채 노브** | 어느 화면에서든 볼륨 조절 |

전원을 켤 때 뒤로가기(왼쪽) 버튼을 누르고 있으면 저장된 페어링 정보를 지워요. 이때 iPhone 설정 > Bluetooth에서도 이 기기를 잊어야 해요.

## 폴더

| 폴더 | 내용 |
|---|---|
| `firmware/NU40_iPod/` | 기기 펌웨어 (Arduino, Bluefruit/SoftDevice) |
| `ios/` | iPhone 앱 (XcodeGen 프로젝트) |
| `tools/app-refresh/` | 무료 Apple 계정의 7일 만료를 자동으로 갱신하는 스크립트 (macOS) |
| `docs/PROTOCOL.md` | 기기 ⇄ 앱 BLE 프로토콜 |
| `docs/WIRING.md` | 배선(TFT, 엔코더 핀)과 방향 설정 |

핀 번호와 화면·엔코더 방향 설정은 `firmware/NU40_iPod/Config.h`에 있어요.

## 만들기

### 1. 펌웨어

필요한 것: [arduino-cli](https://arduino.github.io/arduino-cli/), `nucode:nrf52` 보드 패키지, 라이브러리 Adafruit GFX · Adafruit ST7735 and ST7789 · U8g2_for_Adafruit_GFX.

```bash
cd firmware
arduino-cli compile --fqbn nucode:nrf52:nu40dk NU40_iPod
arduino-cli upload --fqbn nucode:nrf52:nu40dk -p <보드 포트> NU40_iPod
```

보드에 있던 기존 펌웨어는 덮어써져요. 프로그램 영역이 거의 차 있어서(약 60%) 기능을 더 넣을 때는 용량을 확인하세요.

- 엔코더 보드를 180° 돌려 달았다면 `Config.h`의 `ENCODER_BOARD_ROTATED_180`을 1로 두세요(기본값 1). 원래 방향이면 0, 노브 방향이 반대면 `REVERSE_ENCODER`를 1로 하세요.
- 충전 중 전압이 높게 읽히면 `CHARGE_V_OFFSET_MV`로 보정하세요.

### 2. iPhone 앱

필요한 것: Xcode, [XcodeGen](https://github.com/yonaskolb/XcodeGen), 실제 iPhone (블루투스는 시뮬레이터에서 동작하지 않아요).

```bash
cd ios
cp Config/Keys.example.xcconfig Config/Keys.local.xcconfig   # 키 파일 (아래 참고)
xcodegen generate
open NU40iPod.xcodeproj
```

`ios/project.yml`의 `DEVELOPMENT_TEAM`을 **본인 Apple 개발자 팀 ID로 바꾸고**(또는 Xcode의 Signing & Capabilities에서 Team 선택) 기기에 설치하세요. 무료 계정이면 `PRODUCT_BUNDLE_IDENTIFIER`(`com.nucode.nu40ipod`)도 본인만의 값으로 바꿔야 해요.

처음 설치하면 iPhone에서 **설정 > 일반 > VPN 및 기기 관리 > 개발자 앱 > 신뢰**를 눌러야 앱이 열려요.

#### 7일 만료 자동 갱신 (무료 Apple 계정)

무료 계정으로 설치한 앱은 7일 뒤에 열리지 않아요. `tools/app-refresh/`를 켜 두면 Mac이 만료 전에 다시 빌드해 설치해요. (유료 개발자 계정이면 1년 유지되므로 필요 없어요.)

먼저 위 순서대로 **한 번은 직접 설치**한 뒤에 켜세요.

```bash
xcrun devicectl list devices    # 내 iPhone 이름이나 식별자 확인
```

```bash
./tools/app-refresh/install.sh "내 iPhone"
```

- 3시간마다 확인해서 만료까지 3일이 안 남으면 터미널 창을 열고 다시 설치해요. 결과는 알림으로 알려줘요. 켜는 직후에도 한 번 설치해요.
- Mac이 켜져 로그인돼 있고, iPhone이 같은 Wi-Fi에 있거나 케이블로 연결돼 있어야 해요. 만료 하루 전까지 iPhone이 안 보이면 알려줘요.
- 저장소가 데스크탑·문서 폴더에 있으면 터미널의 폴더 접근을 허용해야 할 수 있어요.
- 그때 Mac에 있는 코드를 그대로 빌드해요. 빌드가 깨져 있으면 설치에 실패하고 알림이 떠요.
- 기록: `~/Library/Application Support/nu40ipod-refresh/`의 `check.log`, `build.log`
- 저장소 위치나 iPhone이 바뀌면 `install.sh`를 다시 실행하고, 끄려면 `./tools/app-refresh/install.sh --remove`

### 3. 처음 연결

1. 기기 전원을 켜면 홈 왼쪽 위에 "연결 대기 중"이 보여요.
2. 앱을 열면 기기를 찾고 iOS 페어링 팝업이 떠요. 허용하세요.
3. 연결되면 시계가 맞춰지고 배터리가 표시돼요. 알림 접근은 iOS가 같은 팝업에서 묻는 "알림 공유"를 허용해야 해요.

## 직접 넣어야 하는 키

비밀 값은 저장소에 없어요. 아래 중 쓰려는 기능만 준비하면 돼요.

| 기능 | 필요한 것 | 어디서 받나 | 어디에 넣나 |
|---|---|---|---|
| 실시간 버스 도착 | 서비스 키 | 공공데이터포털(data.go.kr)의 "서울특별시 버스도착정보조회 서비스" | `Keys.local.xcconfig`의 `BUS_SERVICE_KEY` 또는 앱 길찾기 > 키 |
| 실시간 지하철 도착 | 인증키 | 서울 열린데이터광장(data.seoul.go.kr)의 "실시간 지하철 도착정보" | `SUBWAY_SERVICE_KEY` 또는 앱 길찾기 > 키 |
| 대중교통 경로 | ODsay 키 | [ODsay Lab](https://lab.odsay.com) | **앱** 길찾기 > 키 |
| 장소 검색(선택) | 네이버 검색 API ID/Secret | 네이버 개발자센터 | **앱** 길찾기 > 키. 없으면 Apple 지도 검색 사용 |
| Spotify | Client ID | [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) 앱 생성 | **앱** 음악 화면. 리디렉션 URI는 `nu40ipod://spotify-callback` 등록 |

- `Keys.local.xcconfig`는 `.gitignore`에 있어 GitHub에 올라가지 않아요. 비워 둬도 빌드되고, 앱에서 직접 입력한 값은 기기 키체인에만 저장돼요. 앱에서 입력한 키가 있으면 그 값이 우선이에요.
- Spotify 로그인은 Spotify 자체 로그인 페이지에서 해요. 앱은 비밀번호를 보지 않아요. 재생 제어는 Spotify Premium 계정이 필요할 수 있어요.
- 실시간 도착은 **서울** 버스·지하철만 지원해요. 다른 지역은 경로 검색만 돼요.

## 개인정보

- 날씨와 길찾기는 현재 위치를 써요. 날씨는 대략적인 위치를 Open-Meteo로 보내요. 길찾기는 ODsay·서울시 API로 출발/도착 좌표를 보내요.
- 길 안내를 이어가는 동안에만 백그라운드 위치를 써요.
- 책, 단어장, 즐겨찾기는 폰 안에만 저장돼요.

## 알려진 한계

- Spotify가 백그라운드에서 잠들면 기기가 블루투스 재생 키로 깨워서 틀어요. 앱을 완전히 종료했거나 폰을 다시 켠 뒤에는 깨우지 못할 수 있어요. 그때는 Spotify를 한 번 열어 주세요. 다른 앱에서 소리가 나는 중에는 깨우지 않아요.
- 기기는 책 본문을 저장하지 않고 필요한 줄만 BLE로 받아요. 읽는 동안 iPhone이 범위 안에 있고 앱이 꺼져 있지 않아야 해요.
- 충전 여부는 USB 전원(VBUS) 감지로 판단해요. 보드가 USB-C로 배터리를 충전하는 구조여야 정확해요.

프로토콜 세부 내용은 [docs/PROTOCOL.md](docs/PROTOCOL.md)를 보세요.
