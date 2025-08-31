# Monte Carlo & Scripted Payoff Design (QuantLib + Lua Integration)

## 1. Monte Carlo Basics (Recap)

Monte Carlo (MC) pricing estimates the discounted expected payoff of a derivative under a risk-neutral measure:

	Price = E_Q[ Discount * Payoff(Path) ] ≈ (1/N) * Σ_{i=1..N} Discount_i * Payoff(Path_i)

Core components:
1. Stochastic Model: Defines dynamics for state variables (e.g. Geometric Brownian Motion: dS = r S dt + σ S dW).
2. Path Generation: Discretize time grid, simulate increments (Euler, exact solution, variance reduction optional).
3. Payoff Evaluation: Possibly path-dependent (barriers, Asians, lookbacks, scripted logic).
4. Aggregation & Statistics: Collect sample payoffs -> mean, variance, standard error.
5. Convergence Control: Number of paths, tolerance, confidence interval.

Challenges: variance reduction, discretization bias, barrier crossing accuracy, random seed management, memory vs streaming evaluation, and extensibility for custom payoffs.

## 2. QuantLib MC Building Blocks

QuantLib provides reusable abstractions:

| Concept | QuantLib Type | Notes |
|---------|---------------|-------|
| Stochastic Process | `StochasticProcess1D` (e.g. `BlackScholesMertonProcess`) | Supplies drift(), diffusion(), evolve(). |
| RNG Factory | `PseudoRandom`, `LowDiscrepancy` | Produces sequence generators for variates. |
| Time Grid | `TimeGrid` | Uniform or user-defined observation schedule. |
| Path Container | `Path`, `MultiPath` | Sequence of states along grid. |
| Path Generator | `PathGenerator<Process>` | Uses process + RNG to fill Path. |
| Path Pricer | `PathPricer<Path>` | Encapsulates payoff calculation for a single path. |
| MC Engine | `MonteCarloModel`, various `MC*Engine` specializations | Orchestrates simulation & aggregates statistics. |
| Statistics | `Statistics`, `GeneralStatistics` | Tracks mean, variance, errorEstimate(). |

Typical analytic MC engine layering (simplified):

```
MCInstrument::NPV()
	-> Engine::calculate()
			 -> generate paths (PathGenerator)
			 -> for each path: payoff = PathPricer(path)
			 -> stats.add(payoff)
			 -> return discount * stats.mean()
```

In this prototype we bypass a full `MC<Instrument>Engine` and manually replicate a thin version focused on flexibility for scripted payoffs.

## 3. Our Custom MC Loop vs QuantLib Engine

Reasons for a custom loop here:
- Rapid integration of Lua script without creating a full template MC engine.
- Simplicity: single underlying, European maturity, equally spaced observations.
- Control over each observation to allow the script to short-circuit (knock-out) early.

Differences from full QuantLib engines:
- No separate `PathGenerator` object (we inlined evolution using `process.evolve`).
- No `PathPricer` interface used directly; instead we have a `BarrierEvaluator` abstraction feeding Lua.
- Only one variate per step (1D underlying); we manually clamp RNG output before inverse normal.
- Statistics limited to sample mean (can extend to standard deviation, errorEstimate). 

## 4. Scripted Payoff Architecture

Objective: Support path-dependent barrier payoff whose KO logic is user-defined at runtime via scripting language (Lua) without recompiling.

Design elements:

| Element | Purpose |
|---------|---------|
| `ScriptedBarrierConfig` | Holds numerical parameters and script text. |
| `BarrierEvaluator` (abstract) | Interface: `bool apply(Real spot, const ScriptedBarrierConfig&)` returns true if knocked out after observing current spot. |
| `LuaBarrierEvaluator` | Concrete evaluator hosting embedded Lua state; calls `on_observation(...)`. |
| `priceScriptedBarrier` | MC loop: simulates paths, invokes evaluator at each observation, accumulates discounted intrinsic value if not KO. |
| REST `/api/v1/price` (model==`ScriptedBarrier`) | Extracts MC params & script from JSON, constructs config, invokes pricing routine. |

### Lifecycle per Pricing Request
1. HTTP POST `/api/v1/price` with base instrumentId + ScriptedBarrier params.
2. Service loads instrument market data (curves, vol) & constructs `BlackScholesMertonProcess`.
3. Builds `ScriptedBarrierConfig` (strike derived from instrument, but could be overridden in future).
4. Creates `LuaBarrierEvaluator` (if compiled with Lua) which:
	 - Initializes new Lua state, loads libraries, removes unsafe libs (io/os).
	 - Loads user script; ensures a `state` table exists.
5. Runs MC loop: for each path and each observation, call into Lua function `on_observation(spot,strike,upMult,downMult,state)`.
6. If function returns true (KO), payoff becomes 0 for that path (early exit). Otherwise after final observation compute intrinsic payoff.
7. Aggregate mean and return JSON.

### Lua Script Contract
The user must define:
```
state = { KO=false }
function on_observation(spot, strike, upMult, downMult, state)
	-- return true to indicate knock-out (terminal)
	-- modify state as needed (e.g., set state.KO)
	return false
end
```
Constraints: No file system or OS access; only standard base libs minus `io` and `os`. Execution must be fast and deterministic per call.

## 5. Lua Embedding Details

1. Detection: CMake `find_package(Lua QUIET)`; if found sets `HAVE_LUA` macro.
2. Conditional Compilation: `#ifdef HAVE_LUA` wraps evaluator class and factory.
3. State Management: One Lua state per pricing request (simplifies concurrency & avoids cross-request leakage). Potential optimization: pool states.
4. Sandbox Measures (basic): Removal of `io` and `os` globals. Future: restrict math functions, set instruction count limits (debug hooks) to prevent runaway scripts.
5. Error Handling: Script load or runtime errors throw C++ exceptions, propagated as JSON error message.
6. Data Exchange: Arguments pushed as numbers; `state` table shared across observations. Return value expected boolean.

## 6. Random Number Generation & Path Evolution

Current approach:
- Use `PseudoRandom::make_sequence_generator(dim, seed)` with `dim = observations-1`.
- For each step request a new sequence; use first component (enough for 1D GBM) and transform via `InverseCumulativeNormal` after clamping to (0,1).
- Use `process.evolve(tPrev, S_prev, dt, dw)` producing exact GBM evolution.

Potential enhancements:
- Antithetic variates (add paired -z) to reduce variance.
- Low discrepancy (Sobol) for convergence improvement.
- Brownian bridge for better barrier accuracy.
- Stratified sampling or control variates referencing analytic vanilla price.

## 7. Statistical Output & Extensions

Currently returned: mean NPV only.

Planned (simple to add):
```json
{
	"instrumentId": "OPT1",
	"method": "ScriptedBarrierMC",
	"npv": 2.1234,
	"stdDev": 5.67,
	"stderr": 0.08,
	"paths": 10000,
	"knockOutRate": 0.73
}
```

Implementation: track KO count and use `Statistics::standardDeviation()` / `errorEstimate()`.

## 8. Sequence Diagram (equityOptino.sh Invocation)

Legend: (Bash) script, (HTTP) request/response, (Srv) pricing_service, (QL) QuantLib library, (Lua) embedded interpreter.

```mermaid
sequenceDiagram
participant Script
participant Server as Srv
participant QuantLib as QL
participant Lua

Script->Srv: POST /curves {yield}
Srv->Srv: Store yield curve
Srv-->Script: {"status":"ok"}

Script->Srv: POST /curves {dividend}
Srv->Srv: Store dividend curve
Srv-->Script: {"status":"ok"}

Script->Srv: POST /vols {vol}
Srv->Srv: Store vol surface
Srv-->Script: {"status":"ok"}

Script->Srv: POST /instruments {vanilla option}
Srv->Srv: Store instrument metadata
Srv-->Script: {"status":"ok"}

Script->Srv: POST /price {instrumentId:OPT1, model:BlackScholes}
Srv->QL: Build BS process (curves, vol, spot)
Srv->QL: Create payoff & exercise
Srv->QL: AnalyticEuropeanEngine NPV()
QL-->Srv: npv + greeks
Srv-->Script: {npv, delta, gamma, vega}

Script->Srv: POST /price {instrumentId:OPT1, model:ScriptedBarrier, ... script}
alt HAVE_LUA
	Srv->QL: Build BS process
	Srv->Lua: Initialize state, load script
	loop paths
		 Srv->QL: evolve() step
		 Srv->Lua: on_observation(spot,...)
		 Lua-->Srv: KO? (bool)
	end
	Srv->QL: Discount & aggregate mean
	Srv-->Script: {instrumentId, npv, method}
else NO_LUA
	Srv-->Script: {error: Lua not enabled}
end
```

## 9. Security & Sandbox Considerations

Current minimal sandbox only removes `io` and `os`. For production:
- Use separate restricted Lua environment table; whitelist math functions.
- Enforce CPU / step limits with `lua_sethook`.
- Memory cap via custom allocator.
- Validate script size & disallow bytecode loading.

## 10. Error Handling Flow

| Stage | Example Error | Returned JSON |
|-------|---------------|---------------|
| JSON Parse | malformed payload | `{ "error": "invalid JSON: ..." }` |
| Instrument Lookup | unknown id | `{ "error": "instrument not found" }` |
| Lua Disabled | model ScriptedBarrier w/out Lua | `{ "error": "Lua not enabled ..." }` |
| Lua Load | syntax error | `{ "error": "Lua load error: ..." }` |
| Lua Runtime | exception in on_observation | `{ "error": "Lua runtime error: ..." }` |

## 11. Future Improvements

| Area | Enhancement |
|------|-------------|
| Accuracy | Brownian bridge, adaptive time grid near barriers |
| Performance | Parallel path batching using threads / task queue |
| Variance Reduction | Antithetic, control variates, Sobol sequences |
| Payoff Extensibility | Multi-script (entry, path_end), script caching, precompiled bytecode (if safe) |
| API | Dedicated endpoint for uploading scripted payoff templates with IDs |
| Observations | Calendar-based schedule (monthly dates) instead of uniform times |
| Metrics | Provide stdDev, stderr, CI, KO ratio |
| Testing | Add deterministic test with fixed path sequence + reference value |

## 12. Summary

The implementation integrates a lightweight custom Monte Carlo loop with an embedded Lua interpreter to enable runtime-defined barrier logic while leveraging QuantLib for stochastic evolution, discounting, and core financial constructs. This balances flexibility (user scripts) and reliability (QuantLib processes) and provides a clear path for incremental enhancement around variance reduction, sandbox hardening, and richer statistical outputs.

