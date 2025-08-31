#!/usr/bin/env bash
set -euo pipefail

# System Integration Test (SIT) script using curl to exercise pricing service.
# Usage: ./equityOptino.sh [host] [port]
# Defaults: host=localhost, port=18080 (choose non-standard to avoid existing nginx on 8080)

HOST="${1:-localhost}"
PORT="${2:-18080}"
BASE_URL="http://$HOST:$PORT/api/v1"

curl_post() {
	local endpoint="$1"; shift
	local data="$1"; shift || true
	local resp http
	resp=$(curl -s -D - -o /tmp/resp_body.$$ -H 'Content-Type: application/json' -X POST "$BASE_URL/$endpoint" -d "$data" || true)
	http=$(echo "$resp" | awk 'NR==1{print $2}')
	body=$(cat /tmp/resp_body.$$)
	rm -f /tmp/resp_body.$$
	if [[ "$http" != "200" ]]; then
		echo "ERROR: HTTP $http for /$endpoint" >&2
		echo "$body" >&2
		exit 1
	fi
	echo "$body"
}

echo "== Using BASE_URL: $BASE_URL =="

echo "Uploading yield curve..."
curl_post curves '{"id":"USD_RF","type":"yield","rate":0.06,"dayCounter":"Actual365Fixed","settlementDate":"1998-05-17"}'

echo "Uploading dividend curve..."
curl_post curves '{"id":"EQ_DIV","type":"dividend","rate":0.00,"dayCounter":"Actual365Fixed","settlementDate":"1998-05-17"}'

echo "Uploading vol surface..."
curl_post vols '{"id":"EQ_VOL","volatility":0.20,"settlementDate":"1998-05-17"}'

echo "Registering instrument..."
curl_post instruments '{"id":"OPT1","type":"EuropeanOption","optionType":"Put","underlying":36,"strike":40,"maturity":"1999-05-17","yieldCurveId":"USD_RF","dividendCurveId":"EQ_DIV","volId":"EQ_VOL"}'

echo "Request pricing..."
PRICE_JSON=$(curl_post price '{"instrumentId":"OPT1","model":"BlackScholes"}')
echo "$PRICE_JSON" | (command -v jq >/dev/null 2>&1 && jq . || cat)

echo "Registering scripted barrier instrument (on-the-fly pricing)..."
SCRIPT=$(cat <<'LUA'
state = { KO=false }
function on_observation(spot,strike,upMult,downMult,state)
	if state.KO then return true end
	if spot > strike*upMult then state.KO=true; return true end
	if spot < strike*downMult then state.KO=true; return true end
	return false
end
LUA
)

echo "Pricing scripted barrier via direct price request (no separate store step)..."
# Collapse script to single line (replace newlines & tabs with spaces) for simpler JSON
ESC_SCRIPT=$(printf '%s' "$SCRIPT" | tr '\n\t' '  ' | sed 's/"/\\"/g')
BAR_JSON=$(curl_post price "{\"instrumentId\":\"OPT1\",\"model\":\"ScriptedBarrier\",\"upMult\":30.10,\"downMult\":0.10,\"paths\":50000,\"observations\":7,\"script\":\"$ESC_SCRIPT\"}")
echo "$BAR_JSON" | (command -v jq >/dev/null 2>&1 && jq . || cat)

echo "SIT completed successfully." 

