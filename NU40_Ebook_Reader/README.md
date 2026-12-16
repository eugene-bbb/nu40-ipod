# NU40 DK E-Book Reader

NU40 DK(nRF52840) + 2.0" TFT(GMT020-02-8P, ST7789 240x320) + ANO 엔코더로 만든 TXT 전자책 리더.
화면은 가로(320x240)이며, PC가 책을 줄 단위로 나눠 USB 시리얼로 보내 줍니다.
(나중에 PC 대신 아이폰 앱이 BLE로 같은 역할을 합니다.)

## 배선 (NU40 DK, `P포트.핀` 표기)

Arduino 핀 번호와의 대응: `0~31 = P0.00~P0.31`, `32~47 = P1.00~P1.15`

### TFT 디스플레이 (GMT020-02-8P)

| 디스플레이 신호 | NU40 DK | Arduino 핀 번호 | 비고 |
|---|---|---|---|
| SCL (SCK, 클럭) | **P1.15** | 47 | 하드웨어 SPI SCK |
| SDA (MOSI, 데이터) | **P1.13** | 45 | 하드웨어 SPI MOSI |
| RES (RST, 리셋) | **P0.05** | 5 | |
| DC (D/C, 데이터/명령) | **P0.04** | 4 | |
| CS (칩 셀렉트) | **P0.03** | 3 | |
| VCC | **3V3** | - | 3.3V |
| GND | **GND** | - | |
| BLK / LED (백라이트) | **3V3** | - | 모듈에 이 핀이 있으면 3.3V에 연결 |

- MISO(P1.14)는 사용하지 않습니다(연결 불필요).
- 8핀 모듈의 핀 순서는 제품마다 다르니 기판에 인쇄된 이름 기준으로 연결하세요.

### ANO 엔코더

| ANO 신호 | NU40 DK | Arduino 핀 번호 |
|---|---|---|
| ENC A | **P1.03** | 35 |
| ENC B | **P1.04** | 36 |
| CENTER (OK) | **P1.05** | 37 |
| DOWN | **P1.06** | 38 |
| RIGHT | **P1.07** | 39 |
| UP | **P1.08** | 40 |
| LEFT | **P1.09** | 41 |
| COMMON (공통) | **GND** | - |

- 모든 입력은 내부 풀업(`INPUT_PULLUP`)을 쓰므로 외부 저항이 필요 없습니다.
- 버튼/엔코더를 누르거나 돌리면 해당 핀이 GND와 연결(LOW)되는 방식입니다.

### 한눈에 보기

```
P0.03 -> TFT CS        P1.03 -> ENC A
P0.04 -> TFT DC        P1.04 -> ENC B
P0.05 -> TFT RST       P1.05 -> OK (CENTER)
P1.13 -> TFT SDA(MOSI) P1.06 -> DOWN
P1.15 -> TFT SCL(SCK)  P1.07 -> RIGHT
3V3   -> TFT VCC, BLK  P1.08 -> UP
GND   -> TFT GND       P1.09 -> LEFT
                       GND   -> ANO COMMON
```

## 책 넣기

`books/` 폴더에 TXT 파일을 넣으면 서재 메뉴에 나타납니다. (CP949/EUC-KR, UTF-8 모두 지원)
파일명이 `[작가]_제목-xxxx.txt` 형태면 `제목 - 작가`로 표시됩니다.
일부 뷰어가 앞에 붙이는 바이너리 헤더도 자동으로 건너뜁니다.

## 실행

```bash
arduino-cli compile --fqbn nucode:nrf52:nu40dk --upload -p <보드포트> .
```

```bash
pip3 install pyserial
python3 book_server.py            # books/ 폴더의 모든 책
python3 book_server.py a.txt b.txt   # 파일 지정도 가능
```

필요한 라이브러리: Adafruit GFX (1.12.6), Adafruit ST7735 and ST7789, U8g2_for_Adafruit_GFX

## 조작

**서재 메뉴**

| 입력 | 동작 |
|---|---|
| 엔코더 / 방향 버튼 | 책 선택 |
| OK | 책 열기 (읽던 곳부터 이어 읽기) |

**읽기 화면**

| 입력 | 동작 |
|---|---|
| 엔코더 돌리기 | 한 줄씩 스크롤, `SCROLL_LINES`(16)줄 후 책장 넘김 |
| RIGHT / LEFT | 다음 / 이전 페이지 (책장 넘김 애니메이션) |
| DOWN / UP | 10페이지 앞 / 뒤로 점프 |
| OK (짧게) | 다시 불러오기 |
| OK (0.7초 길게) | 서재로 돌아가기 |
