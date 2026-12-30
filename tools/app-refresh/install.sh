#!/bin/bash
# 자동 재설치 켜기:  ./install.sh "<iPhone 이름 또는 devicectl 식별자>"
# 끄기:              ./install.sh --remove
set -euo pipefail

LABEL=com.nucode.nu40ipod.refresh
STATE_DIR="$HOME/Library/Application Support/nu40ipod-refresh"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
HERE="$(cd "$(dirname "$0")" && pwd)"

launchctl bootout "gui/$(id -u)/$LABEL" 2>/dev/null || true
if [[ "${1:-}" == --remove ]]; then
    rm -f "$PLIST"
    rm -rf "$STATE_DIR"
    echo "자동 재설치를 껐어요."
    exit 0
fi
[[ -n "${1:-}" ]] || { echo "iPhone 이름을 알려 주세요. 목록: xcrun devicectl list devices"; exit 1; }

mkdir -p "$STATE_DIR" "$HOME/Library/LaunchAgents"

json=$(mktemp)
xcrun devicectl list devices --json-output "$json" >/dev/null
DEVICE_ID=$(/usr/bin/python3 -I -c '
import json, sys
for d in json.load(open(sys.argv[1]))["result"]["devices"]:
    if sys.argv[2] in (d["identifier"], d.get("deviceProperties", {}).get("name")):
        print(d["identifier"])
        break
' "$json" "$1")
rm -f "$json"
[[ -n "$DEVICE_ID" ]] || { echo "'$1' 기기를 찾지 못했어요."; exit 1; }

{
    printf 'PROJECT_DIR=%q\n' "$(cd "$HERE/../../ios" && pwd)"
    printf 'DEVICE_ID=%q\n' "$DEVICE_ID"
} >"$STATE_DIR/config"

cp "$HERE/check.sh" "$STATE_DIR/check.sh"
# 터미널이 여는 파일은 데스크탑 밖에 두고, 실제 작업은 저장소의 refresh.sh가 한다.
printf '#!/bin/bash\nexec /bin/bash %q\n' "$HERE/refresh.sh" >"$STATE_DIR/refresh.command"
chmod +x "$STATE_DIR/refresh.command" "$STATE_DIR/check.sh"

cat >"$PLIST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
    <key>Label</key><string>$LABEL</string>
    <key>ProgramArguments</key><array><string>/bin/bash</string><string>$STATE_DIR/check.sh</string></array>
    <key>RunAtLoad</key><true/>
    <key>StartInterval</key><integer>10800</integer>
    <key>StandardOutPath</key><string>$STATE_DIR/check.log</string>
    <key>StandardErrorPath</key><string>$STATE_DIR/check.log</string>
</dict></plist>
EOF
launchctl bootstrap "gui/$(id -u)" "$PLIST"
echo "자동 재설치를 켰어요."
