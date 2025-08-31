# QuantLib RESTful Pricing Service

Minimal C++ QuantLib-based REST service exposing pricing functionality with configurable market data and instrument definitions.

## Features

- Register flat yield & dividend curves and constant volatility surfaces
- Define European vanilla equity options
- Price instruments (NPV + Greeks) via REST (Black-Scholes analytic)
- In-memory storage (ephemeral) for demo
- Unit test validating pricing engine consistency
- System Integration Test (SIT) script using `curl`
 - (Optional) Scripted barrier Monte Carlo pricing (requires Lua dev library at build time)

## Architecture Summary

See detailed design in `docs/design/README.md`.

Key concepts:
1. Instrument definition contains event types, indices/static data, payoff logic.
2. Pricers (analytic, lattice/PDE, Monte Carlo) consume instrument + market data + model.
3. QuantLib Bridge layer maps abstractions to QuantLib objects.

## Build Prerequisites

- C++17 compiler (g++ 11+, clang 13+)
- CMake >= 3.16
- QuantLib library installed (headers + shared lib)
- Boost (system, thread, headers, ASIO, Beast)
- (Optional) `jq` for pretty-printing JSON in SIT script

### Install QuantLib & Boost (Ubuntu example)

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake libquantlib0-dev libboost-all-dev liblua5.3-dev jq
```

## Build

```bash
mkdir -p build
cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . --parallel
ctest --output-on-failure
```

Artifacts:
- `pricing_service` (server)
- `test_equity_option` (unit test)

## Run Server

```bash
./build/pricing_service 18080
```

Server listens on provided port (default 8080 if omitted).

## REST Endpoints

All endpoints are `POST` in this minimal prototype.

| Endpoint | Purpose | Sample Payload |
|----------|---------|----------------|
| /api/v1/curves | Register flat yield or dividend curve | `{ "id": "USD_RF", "type": "yield", "rate": 0.06, "settlementDate": "1998-05-17" }` |
| /api/v1/vols | Register constant volatility | `{ "id": "EQ_VOL", "volatility": 0.2, "settlementDate": "1998-05-17" }` |
| /api/v1/instruments | Define instrument | `{ "id": "OPT1", "optionType":"Put", ... }` |
| /api/v1/price | Price instrument | `{ "instrumentId": "OPT1", "model": "BlackScholes" }` |

Response example:

```json
{"instrumentId":"OPT1","npv":4.4531234567,"delta":-0.4,"gamma":0.02,"vega":12.34}
```

Field values depend on inputs; numbers above illustrative.

## SIT Script

Run after starting server:

```bash
chmod +x docs/tests/equityOptino.sh
./docs/tests/equityOptino.sh
```

## Unit Test

Executes analytic vs integral pricing consistency check:

```bash
./build/test_equity_option
```

### Scripted Barrier Monte Carlo (Optional)

If built with Lua (install `liblua5.3-dev` before running CMake and ensure it is detected), you can price a double knock-out barrier with a user script (no separate registration step, parameters supplied in the price call):

```bash
curl -s -H 'Content-Type: application/json' -X POST \
	http://localhost:18080/api/v1/price -d '{
	"instrumentId":"OPT1",
	"model":"ScriptedBarrier",
	"upMult":1.10,
	"downMult":0.90,
	"paths":10000,
	"observations":7,
	"script":"state={KO=false} function on_observation(spot,strike,up,down,state) if state.KO then return true end if spot>strike*up then state.KO=true return true end if spot<strike*down then state.KO=true return true end return false end"}'
```

Response (fields depend on randomness):
```json
{"instrumentId":"OPT1","npv":2.1234567890,"method":"ScriptedBarrierMC"}
```

Currently only mean NPV returned; adding standard error/CI is a planned enhancement.

## Extending

- Add alternative pricing engines (e.g., Heston) by switching engine selection in `/api/v1/price` based on `model`.
- Introduce persistence (database) for curves & instruments.
- Implement GET endpoints, authentication, batching, risk reports.
- Add Monte Carlo path-dependent support with scripted payoff evaluation.

## Limitations (Prototype)

- Only European vanilla options supported.
- Flat term structures & constant volatility only.
- No input validation / auth / concurrency safeguards.
- No error codes differentiation (always HTTP 200 with JSON error field).

## License

Project code is provided as an illustrative example. QuantLib is licensed under its own open-source license; ensure compliance when distributing.

## Quick Start (TL;DR)

```bash
sudo apt-get install -y build-essential cmake libquantlib0-dev libboost-all-dev jq
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/pricing_service &
./docs/tests/equityOptino.sh
```

## Container (Docker) Usage

Build image (multi-stage produces slim runtime):
```bash
docker build -t quantlib-pricer:latest .
```

Run (defaults to port 18080):
```bash
docker run --rm -p 18080:18080 quantlib-pricer:latest
```

Then invoke SIT script against container:
```bash
HOST=localhost PORT=18080 ./docs/tests/equityOptino.sh
```

Override port (maps host 9090 -> container 9090):
```bash
docker run --rm -e PORT=9090 -p 9090:9090 quantlib-pricer:latest 9090
```

Image contains Lua support; scripted barrier model available immediately.

### Quick Start: Build & Run Container then Price

```bash
docker build -t quantlib-pricer:latest .
docker run -d --name ql -p 18080:18080 quantlib-pricer:latest
sleep 2
HOST=localhost PORT=18080 ./docs/tests/equityOptino.sh
```

Stop & remove:
```bash
docker rm -f ql
```

## Troubleshooting

- Missing QuantLib: verify `find_package(QuantLib)` succeeds; check `cmake` output.
- Port in use: supply alternative port `./build/pricing_service 9090` and update script `BASE_URL`.
- JSON parse errors: ensure payloads are valid and quoted as shown.

