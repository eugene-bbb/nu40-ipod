#!/bin/bash
# iPhone 앱을 다시 빌드해 설치해서 무료 Apple 계정의 7일 만료를 갱신한다.
# 터미널에서 실행해야 한다(예약 작업은 데스크탑 폴더를 못 읽는다). 설정값은 install.sh가 만든다.
set -uo pipefail

STATE_DIR="$HOME/Library/Application Support/nu40ipod-refresh"
source "$STATE_DIR/config" || exit 1          # PROJECT_DIR, DEVICE_ID
BUNDLE_ID=$(awk '/PRODUCT_BUNDLE_IDENTIFIER:/ {print $2; exit}' "$PROJECT_DIR/project.yml")
[[ -n "$BUNDLE_ID" ]] || { echo "project.yml에서 앱 식별자를 찾지 못했어요."; exit 1; }
PROFILES="$HOME/Library/Developer/Xcode/UserData/Provisioning Profiles"
APP="$STATE_DIR/dd/Build/Products/Debug-iphoneos/NU40iPod.app"
BACKUP="$STATE_DIR/old-profiles"
LOG="$STATE_DIR/build.log"

notify() { osascript -e "display notification \"$1\" with title \"NU40 iPod 자동 재설치\"" >/dev/null 2>&1; }
fail() {
    mv "$BACKUP"/*.mobileprovision "$PROFILES"/ 2>/dev/null
    echo "실패: $1 (자세한 내용: $LOG)"
    notify "실패: $1"
    exit 1
}

# 남아 있는 프로필을 치워야 Xcode가 만료일이 새로 시작하는 프로필을 받아온다.
mkdir -p "$BACKUP"
rm -f "$BACKUP"/*.mobileprovision
for f in "$PROFILES"/*.mobileprovision; do
    [ -f "$f" ] || continue
    security cms -D -i "$f" 2>/dev/null | grep -q "\.${BUNDLE_ID}</string>" && mv "$f" "$BACKUP/"
done

echo "빌드 중…"
xcodebuild -project "$PROJECT_DIR/NU40iPod.xcodeproj" -scheme NU40iPod -configuration Debug \
    -destination 'generic/platform=iOS' -derivedDataPath "$STATE_DIR/dd" -allowProvisioningUpdates build >"$LOG" 2>&1 \
    || fail "빌드 오류"

echo "iPhone에 설치 중…"
xcrun devicectl device install app --device "$DEVICE_ID" "$APP" >>"$LOG" 2>&1 || fail "설치 오류 (폰 연결을 확인하세요)"

EXPIRY=$(security cms -D -i "$APP/embedded.mobileprovision" 2>/dev/null | plutil -extract ExpirationDate raw -)
EPOCH=$(date -j -u -f "%Y-%m-%dT%H:%M:%SZ" "$EXPIRY" +%s) || fail "만료일을 읽지 못함"
echo "$EPOCH" >"$STATE_DIR/expiry"
rm -f "$BACKUP"/*.mobileprovision

UNTIL=$(date -r "$EPOCH" "+%m월 %d일 %H:%M")
echo "완료. $UNTIL 까지 사용할 수 있어요."
notify "설치 완료. ${UNTIL}까지 사용 가능"
