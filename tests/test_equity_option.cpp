// Simple unit test validating consistency between analytic and integral engines for a European option
#include <ql/quantlib.hpp>
#include <iostream>
#include <cmath>

using namespace QuantLib;

int main() {
    try {
        Calendar calendar = TARGET();
        Date todaysDate(15, May, 1998);
        Date settlementDate(17, May, 1998);
        Settings::instance().evaluationDate() = todaysDate;

        Option::Type type(Option::Put);
        Real underlying = 36;
        Real strike = 40;
        Spread dividendYield = 0.00;
        Rate riskFreeRate = 0.06;
        Volatility volatility = 0.20;
        Date maturity(17, May, 1999);
        DayCounter dayCounter = Actual365Fixed();

        Handle<Quote> underlyingH(ext::make_shared<SimpleQuote>(underlying));
        Handle<YieldTermStructure> flatTermStructure(ext::make_shared<FlatForward>(settlementDate, riskFreeRate, dayCounter));
        Handle<YieldTermStructure> flatDividendTS(ext::make_shared<FlatForward>(settlementDate, dividendYield, dayCounter));
        Handle<BlackVolTermStructure> flatVolTS(ext::make_shared<BlackConstantVol>(settlementDate, calendar, volatility, dayCounter));
        auto payoff = ext::make_shared<PlainVanillaPayoff>(type, strike);
        auto exercise = ext::make_shared<EuropeanExercise>(maturity);
        auto bsmProcess = ext::make_shared<BlackScholesMertonProcess>(underlyingH, flatDividendTS, flatTermStructure, flatVolTS);

        VanillaOption europeanOption(payoff, exercise);
        europeanOption.setPricingEngine(ext::make_shared<AnalyticEuropeanEngine>(bsmProcess));
        Real analytic = europeanOption.NPV();

        VanillaOption europeanOption2(payoff, exercise);
        europeanOption2.setPricingEngine(ext::make_shared<IntegralEngine>(bsmProcess));
        Real integral = europeanOption2.NPV();

        Real diff = std::fabs(analytic - integral);
        Real tol = 1e-4; // integral slower convergence but should be close
        if (diff > tol) {
            std::cerr << "Test FAILED: analytic=" << analytic << " integral=" << integral << " diff=" << diff << std::endl;
            return 1;
        }
        std::cout << "Test PASSED: analytic=" << analytic << " integral=" << integral << " diff=" << diff << std::endl;
    } catch (std::exception& e) {
        std::cerr << "Exception: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
