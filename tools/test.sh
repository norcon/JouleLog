#!/bin/sh
# host checks, no board and no ESP-IDF needed
set -e
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
m=logger/main
cc -Wall -Wextra -I $m tools/host/test_net.c $m/form.c $m/settings_form.c $m/ha.c -o "$tmp/net"
"$tmp/net" > /dev/null && echo "form, settings, Home Assistant ok"
cc -Wall -Wextra -include stddef.h -I $m tools/host/test_time.c $m/tesla.c $m/trips.c -o "$tmp/time"
"$tmp/time"
cc -Wall -Wextra -include stddef.h -I $m tools/host/test_writer.c $m/writer.c -o "$tmp/writer"
"$tmp/writer"
(cd tools && PYTHONDONTWRITEBYTECODE=1 python3 test_jlg2log.py)
