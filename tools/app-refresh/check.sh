#!/bin/bash
# launchd가 3시간마다 실행한다. 만료가 가깝고 iPhone이 보일 때만 터미널에서 refresh를 연다.
# install.sh가 ~/Library/Application Support/nu40ipod-refresh/ 로 복사해서 쓴다.
set -uo pipefail

STATE_DIR="$HOME/Library/Application Support/nu40ipod-refresh"
source "$STATE_DIR/config" || exit 1
RENEW_DAYS=3          # 남은 기간이 이보다 적으면 다시 설치
RETRY_HOURS=6         # 실패했을 때 다시 시도하는 간격

notify() { osascript -e "display notification \"$1\" with title \"NU40 iPod 자동 재설치\"" >/dev/null 2>&1; }
log() { echo "$(date '+%F %T') $1"; }

now=$(date +%s)
expiry=$(cat "$STATE_DIR/expiry" 2>/dev/null || echo 0)
left=$(( expiry - now ))
(( left > RENEW_DAYS * 86400 )) && exit 0

last=$(cat "$STATE_DIR/last-try" 2>/dev/null || echo 0)
(( now - last < RETRY_HOURS * 3600 )) && exit 0

json=$(mktemp)
xcrun devicectl list devices --json-output "$json" >/dev/null 2>&1
seen=$(/usr/bin/python3 -I -c '
import json, sys
for d in json.load(open(sys.argv[1]))["result"]["devices"]:
    if d["identifier"] == sys.argv[2] and d.get("connectionProperties", {}).get("tunnelState") != "unavailable":
        print("yes")
' "$json" "$DEVICE_ID" 2>/dev/null)
rm -f "$json"

if [[ "$seen" != yes ]]; then
    log "iPhone이 보이지 않음"
    if (( left < 86400 )); then
        notify "앱이 곧 만료돼요. iPhone을 같은 Wi-Fi에 두거나 케이블로 연결하세요"
        echo "$now" >"$STATE_DIR/last-try"
    fi
    exit 0
fi

echo "$now" >"$STATE_DIR/last-try"
log "재설치 시작"
open -g -a Terminal "$STATE_DIR/refresh.command"
