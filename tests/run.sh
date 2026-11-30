#!/bin/sh
# Starts two test servers (normal and one that drops connections) and runs
# every test binary against them.
set -u
cd "$(dirname "$0")"

PORT=${PORT:-18080}
DROP_PORT=$((PORT + 1))

python3 ../tools/fota_server.py --dir build --port "$PORT" --bind 127.0.0.1 > build/server.log 2>&1 &
S1=$!
python3 ../tools/fota_server.py --dir build --port "$DROP_PORT" --bind 127.0.0.1 --drop 30000 \
    > build/server_drop.log 2>&1 &
S2=$!
trap 'kill $S1 $S2 2>/dev/null' EXIT
sleep 1

BASE="http://127.0.0.1:$PORT"
DROP="http://127.0.0.1:$DROP_PORT"
FAIL=0

for t in t_posix t_posix_ext t_quectel t_espat t_sim800 t_sim7600; do
    ./build/$t "$BASE" "$DROP" || FAIL=1
done
FAKE_ESPAT_V1=1 ./build/t_espat "$BASE" || FAIL=1

if [ $FAIL -ne 0 ]; then
    echo "SOME TESTS FAILED"
    exit 1
fi
echo "ALL TESTS PASSED"
