# High-Level Design: QuantLib RESTful Application with Abstracted Pricing Engine

## Introduction

Modern quantitative finance platforms require flexible, extensible, and high-performance pricing engines. This design outlines a C++ application that exposes QuantLib functionalities via RESTful APIs, while introducing a generic abstraction layer. The abstraction enables modularity, configurability, and integration of market data, models, calendars, and pricing kernels, facilitating both standard and custom pricing workflows.

## Architecture Overview

## High-Level Pricer Architecture


```mermaid
flowchart TD
	A[Instrument Definition & Info]
	A --> A1[Event Types]
	A --> A2[Indices & Static Data]
	A --> A3[Payoff Logic]
	A --> B{Pricer Type}
	B -- Analytic --> C[Analytic Pricer]
	B -- Lattice/Tree, PDE --> D[Lattice/Tree, PDE Pricer]
	B -- Monte Carlo + Scripting --> E[MC Pricer + Custom Scripting]
	C --> F[Market Data]
	D --> F
	E --> F
	F[Market Data] --> F1[Yield Curve]
	F --> F2[Basis Curve]
	F --> F3[Swaption Vols]
	F --> F4[Cap Vols]
	F --> F5[Credit Curves]
	F --> F6[Dividend Curves]
	C & D & E --> J[Model/Method Selection]
	C & D & E --> K[Outputs: Price, Risk/Sensi, Cashflows]
	E --> L[Instrument-Defined Data]
	L --> A1
	L --> A2
	L --> A3
```

**Diagram Explanation:**
- **Instrument Definition & Info:** Centralizes all static and dynamic information about the instrument, including event types, indices/static data, and payoff logic.
- **Event Types, Indices, Payoff Logic:** Defined within the instrument and referenced by pricers as needed for pricing and simulation.
- **Pricer Type:** The system selects the appropriate pricer (Analytic, Lattice/Tree/PDE, or Monte Carlo with scripting) based on instrument complexity.
- **Market Data:** All pricers refer to market data (yield curves, basis curves, swaption/cap vols, credit/dividend curves, etc.).
- **Model/Method Selection:** Pricers use the selected model or method for valuation.
- **Outputs:** All pricers generate price, risk/sensitivity reports, and cashflows.
- **MC Pricer:** Refers to instrument-defined event types, indices, and payoff logic for advanced simulation, including static/index data and custom event handling.

The system is composed of several key components:

- **Market Data Index**: Abstraction for market data sources (rates, volatilities, curves, etc.)
- **Calendar**: Handles business day conventions and holiday calendars
- **Model**: Abstracts financial models (e.g., Black-Scholes, Hull-White, Heston)
- **Numeric Pricer Kernel**: Core pricing logic, pluggable for different asset classes and models
- **RESTful API Layer**: Exposes endpoints for pricing, calibration, and configuration
- **Configuration Layer**: JSON-based configuration for all components
- **QuantLib Bridge**: Connects abstracted components to QuantLib implementations

### Component Diagram

```mermaid
graph TD
	A[RESTful API Layer] --> B[Configuration Layer]
	B --> C[Instrument Definition]
	C --> C1[Event Types]
	C --> C2[Indices & Static Data]
	C --> C3[Payoff Logic]
	B --> E[Calendar]
	B --> F[Model]
	C --> G1[Analytic Pricer]
	C --> G2[Lattice/Tree/PDE Pricer]
	C --> G3[MC Pricer + Scripting]
	G1 --> F
	G1 --> C1
	G1 --> C2
	G1 --> C3
	G2 --> F
	G2 --> C1
	G2 --> C2
	G2 --> C3
	G3 --> F
	G3 --> C1
	G3 --> C2
	G3 --> C3
	G1 --> H[QuantLib Bridge]
	G2 --> H
	G3 --> H
	H --> I[QuantLib Library]
```
**Diagram Explanation:**
- **Instrument Definition:** Centralizes instrument structure, event types, indices/static data, and payoff logic.
- **Pricer Types (Analytic, Lattice/Tree/PDE, MC):** All pricer types refer to instrument definition, indices/static data, and models, and all interact with QuantLib Bridge for pricing and analytics.
- **QuantLib Bridge:** All pricer types call QuantLib Bridge, which maps requests to QuantLib objects and methods.
## Component Abstraction

### 1. Market Data Index
- Abstracts access to market data (e.g., yield curves, FX rates, vol surfaces)
- Supports multiple sources (live feeds, static files, databases)
- Exposed as configurable objects in JSON

### 2. Calendar
- Encapsulates business day conventions, holidays, and custom calendars
- Configurable via JSON (region, custom holidays)

### 3. Model
- Abstracts financial models (e.g., Black-Scholes, Hull-White, SABR)
- Model parameters and types are specified in JSON
- Supports model calibration endpoints

### 4. Numeric Pricer Kernel
- Central pricing logic, pluggable for different asset types (e.g., option, swap, bond)
- Selects model, market data, and calendar at runtime
- Exposes pricing and risk analytics via REST

### 5. RESTful API Layer
- Provides endpoints for:
		- Pricing requests
		- Model calibration
		- Market data upload/query
		- Configuration management
- Stateless, scalable, and language-agnostic

### 6. Configuration Layer
- All components are described in JSON (see example below)
- Enables dynamic reconfiguration without recompilation

### 7. QuantLib Bridge
- Maps abstracted components to QuantLib objects
- Handles data conversion, object lifecycle, and error translation

## Example: JSON Configuration

```json
{
	"marketData": {
		"yieldCurve": "USD_LIBOR",
		"volSurface": "USD_SWAPTION_VOL"
	},
	"calendar": {
		"region": "US",
		"customHolidays": ["2025-12-25"]
	},
	"model": {
		"type": "BlackScholes",
		"parameters": {
			"volatility": 0.2,
			"riskFreeRate": 0.01
		}
	},
	"pricer": {
		"instrument": "EuropeanOption",
		"payoff": {
			"type": "Call",
			"strike": 100
		},
		"maturity": "2026-12-31"
	}
}
```

## Workflow: From Request to Pricing

1. **Client** sends a pricing request with JSON configuration to the REST API.
2. **API Layer** parses the request and loads configuration.
3. **Abstracted Components** are instantiated (market data, calendar, model, pricer).
4. **QuantLib Bridge** creates corresponding QuantLib objects.
5. **Numeric Pricer Kernel** executes pricing logic using QuantLib.
6. **Result** is returned to the client as JSON.

## Extensibility & Customization

- New models, pricers, and market data sources can be added by extending the abstraction layer and updating the bridge.
- JSON configuration allows for rapid prototyping and integration with external systems.

## Summary
## Supported Models and Quantitative Methods in QuantLib

## Instrument Scope and Applicable Pricing Methods

The following diagram illustrates the scope of instruments and the corresponding pricing methods supported:

```mermaid
flowchart TD
	A[Vanilla Instruments] -- Analytic Methods --> B[Closed-form Pricing]
	A -- Lattice/Tree, PDE --> C[Backward Induction, PDE]
	D[Semi-Exotics - Payment Streams, Path-Dependent] -- Monte Carlo + Custom Payoff Script --> E[Simulation-based Pricing]
	F[Exotics - Highly Path-Dependent, Complex Features] -- Monte Carlo + Custom Scripting --> G[Advanced Simulation]
	A -.-> D
	D -.-> F
```

**Legend:**
- **Vanilla Instruments:** Standard options, bonds, swaps, etc. (e.g., European options, fixed-rate bonds)
- **Semi-Exotics:** Instruments defined by payment streams or moderate path-dependence (e.g., Asian options, callable bonds)
- **Exotics:** Highly path-dependent or structurally complex instruments (e.g., autocallables, range accruals, target redemption forwards)

**Pricing Methods:**
- **Analytic:** Closed-form solutions where available
- **Lattice/Tree, PDE:** Backward induction or PDE for early exercise or path-dependence
- **Monte Carlo + Custom Payoff Script:** Simulation with user-defined payoff logic for semi-exotics and exotics

### Fixed Income Models and Supported Pricing Methods

| Model                  | Analytic | Lattice/Tree | Finite Difference (PDE) | Monte Carlo (MC) | Other Methods         |
|------------------------|----------|--------------|------------------------|------------------|----------------------|
| Hull-White             | Yes      | Yes (Trinomial, Binomial) | Yes                    | Yes (Pathwise, Least Squares) | Jamshidian Decomposition |
| Black-Karasinski       | Yes      | Yes (Trinomial)           | Yes                    | Yes                 |                      |
| Cox-Ingersoll-Ross (CIR) | Yes    | Yes (Trinomial)           | Yes                    | Yes                 |                      |
| Vasicek                | Yes      | Yes (Trinomial)           | Yes                    | Yes                 |                      |
| G2++                   | Yes      | Yes (Trinomial)           | Yes                    | Yes                 |                      |
| LMM (Libor Market Model)| No      | No                       | No                     | Yes                 |                      |
| Jarrow-Yildirim        | No       | Yes (Tree)                | Yes                    | Yes                 |                      |
| Bond Pricing (Discounted Cashflow) | Yes | No         | No                     | No                  | Bootstrapping        |

> **Legend:**
> - **Analytic:** Closed-form or semi-closed-form solution available
> - **Lattice/Tree:** Pricing via binomial/trinomial or other tree methods (backward induction)
> - **Finite Difference (PDE):** Pricing via solving partial differential equations
> - **Monte Carlo (MC):** Pricing via forward or backward Monte Carlo simulation
> - **Other Methods:** Special techniques or decompositions

The following table summarizes the main models and quantitative methods available in QuantLib, organized by asset class:

| Asset Type     | Models / Methods                                                                                 |
|---------------|--------------------------------------------------------------------------------------------------|
| **Fixed Income** | Hull-White, Black-Karasinski, Cox-Ingersoll-Ross (CIR), Vasicek, G2++, LMM, Jarrow-Yildirim, Tree/Lattice, Finite Difference, Monte Carlo, Bond Pricing, Yield Curve Bootstrapping |
| **Equity**      | Black-Scholes(-Merton), Generalized Black-Scholes, Heston, Bates, Variance Gamma, Local Volatility (Dupire), Stochastic Volatility, Finite Difference, Monte Carlo, Binomial/Trinomial Trees |
| **FX**          | Garman-Kohlhagen, Local Volatility, Stochastic Volatility, Quanto Models, Monte Carlo, Finite Difference |
| **Credit**      | Reduced-form (Jarrow-Turnbull, Black-Cox, Merton), Structural Models, Credit Default Swap (CDS) Pricing, Copula Models, Hazard Rate Models |
| **Hybrid**      | Cross-Asset Models (Interest Rate + FX, Interest Rate + Equity), LMM with Stochastic Vol, Hybrid Heston-Hull-White, Multi-factor Models |
| **Inflation**   | Jarrow-Yildirim, Year-on-Year Inflation, Zero-Coupon Inflation, Market Models for Inflation, Monte Carlo, Finite Difference |
| **Commodities** | Schwartz-Smith, One/Two-Factor Models, Black Model for Commodities, Mean-Reverting Models, Monte Carlo, Finite Difference |

> **Note:** QuantLib supports a wide range of pricing engines and numerical methods (analytic, tree, finite difference, Monte Carlo) for each model, depending on the instrument and asset class.

This architecture enables a robust, modular, and extensible quantitative pricing platform, leveraging QuantLib's power while providing modern RESTful access and high-level abstraction for enterprise integration and rapid development.
