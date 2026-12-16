# NU40 iPod — iPhone과 블루투스(BLE)로 연동하는 무선 디바이스

NU40 DK(nRF52840) + 2.0" ST7789 TFT(320x240) + ANO 엔코더. 모든 통신은 BLE이고 USB 케이블 없이 동작합니다.

| 폴더 | 내용 |
|---|---|
| `firmware/NU40_iPod/` | 기기 펌웨어 (Arduino, Bluefruit/SoftDevice) |
| `ios/` | iPhone 앱 (SwiftUI + CoreBluetooth, XcodeGen) |
| `docs/PROTOCOL.md` | 기기 ⇄ 앱 BLE 프로토콜과 알림 필터(ANCS) 설계 |
| `NU40_Ebook_Reader/` | 기존 USB 시리얼 전자책 리더 (2단계에서 BLE로 이식) |
| `Arduino-Battery_ADC_DMA/` | 배터리 측정 참고 코드 (펌웨어에 복사해 사용) |

## 현재 상태 (0단계 + 전자책)

- BLE 광고, 페어링(본딩), 시계 동기화, 배터리 표시, 홈/메뉴/설정 화면
- 기기 화면 상단: 아이폰 스타일 상태바 (블루투스 아이콘, 배터리 %, 충전 번개 아이콘)
- 앱: 연결 상태, 배터리 카드, 시계 맞추기, 기기 잊기
- **전자책**: 앱의 "책" 화면에서 TXT를 추가하면(UTF-8, EUC-KR/CP949 자동) 기기 메뉴 > 책에 나타나고, 책장 넘김 애니메이션으로 읽을 수 있어요. 읽던 위치는 책마다 저장돼요.
  기기는 책 본문을 저장하지 않고 필요한 줄만 BLE로 받아 오므로, 읽는 동안 iPhone이 블루투스 범위 안에 있고 앱이 꺼져 있지 않아야 해요.

## 펌웨어 빌드 / 업로드

```bash
cd firmware
arduino-cli compile --fqbn nucode:nrf52:nu40dk NU40_iPod
arduino-cli upload --fqbn nucode:nrf52:nu40dk -p <보드포트> NU40_iPod
```

필요한 라이브러리: Adafruit GFX, Adafruit ST7735 and ST7789, U8g2_for_Adafruit_GFX (전자책 리더와 동일).
업로드하면 보드에 있던 기존 펌웨어(전자책 리더 등)는 덮어써집니다.

기기 조작: 엔코더 = 이동, OK = 선택, 왼쪽 = 뒤로, OK 길게 = 홈. 전원을 켤 때 (뒤로 가기) 왼쪽 버튼을 누르고 있으면 저장된 페어링 정보를 지웁니다.

책 읽기: 엔코더 = 한 줄씩 스크롤(16줄 후 책장 넘김), 좌/우 = 이전/다음 페이지, 위/아래 = 10페이지 점프, OK = 다시 불러오기, OK 길게 = 책 목록.

엔코더 보드를 180° 돌려 달아서 `Config.h`의 `ENCODER_BOARD_ROTATED_180`이 1이에요(상/하, 좌/우 버튼이 바뀜). 원래 방향이면 0, 노브 방향이 반대면 `REVERSE_ENCODER`를 1로 하세요.

## 앱 빌드

```bash
cd ios
xcodegen generate        # project.yml -> NU40iPod.xcodeproj
open NU40iPod.xcodeproj
```

Xcode에서 Signing & Capabilities의 Team을 선택하고 실제 iPhone에 설치하세요. (블루투스는 시뮬레이터에서 동작하지 않습니다.)

## 처음 연결

1. 기기 전원을 켭니다. 홈 화면 왼쪽 위에 "연결 대기 중"이 보입니다.
2. 앱을 열면 기기를 자동으로 찾고, iOS 페어링 팝업이 뜹니다. 허용하세요.
3. 연결되면 기기에 시계가 맞춰지고 배터리 상태가 앱과 기기에 표시됩니다.

## 알려진 가정

- 충전 중 여부는 USB 전원(VBUS) 감지로 판단합니다. 보드가 USB-C로 배터리를 충전하는 구조여야 정확합니다.
- 충전 중 측정 전압은 실제보다 약간 높게 읽힙니다. 보정이 필요하면 `Config.h`의 `CHARGE_V_OFFSET_MV`를 조정하세요.

## 키 설정 (API 키는 저장소에 없어요)

실시간 버스/지하철 도착은 공공 API 키가 필요해요. 키는 소스에 넣지 않고 로컬 파일에서 읽어요.

```bash
cp ios/Config/Keys.example.xcconfig ios/Config/Keys.local.xcconfig
# Keys.local.xcconfig 에 BUS_SERVICE_KEY(공공데이터포털), SUBWAY_SERVICE_KEY(서울 열린데이터광장) 입력
cd ios && xcodegen generate
```

- `Keys.local.xcconfig`는 `.gitignore`에 있어 GitHub에 올라가지 않아요. 비워 둬도 빌드되고, 앱의 길찾기 > 키 화면에서 직접 입력할 수도 있어요.
- ODsay / 네이버 / Spotify Client ID는 앱 화면에서 직접 입력해요(기기 키체인에만 저장).
- `ios/project.yml`의 `DEVELOPMENT_TEAM`은 본인 Apple 개발자 팀 ID로 바꾸세요.
