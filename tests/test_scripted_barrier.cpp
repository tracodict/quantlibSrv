#ifdef HAVE_LUA
#include "mc_scripted_barrier.hpp"
#include <ql/quantlib.hpp>
#include <iostream>

using namespace QuantLib;
using namespace qlscript;

int main(){
    try {
        Calendar cal = TARGET();
        Date today = Date::todaysDate();
        Date maturity = today + Period(6, Months);
        Settings::instance().evaluationDate() = today;

        Handle<Quote> spot(ext::make_shared<SimpleQuote>(100.0));
        Handle<YieldTermStructure> r(ext::make_shared<FlatForward>(today, 0.01, Actual365Fixed()));
        Handle<YieldTermStructure> q(ext::make_shared<FlatForward>(today, 0.00, Actual365Fixed()));
        Handle<BlackVolTermStructure> vol(ext::make_shared<BlackConstantVol>(today, cal, 0.20, Actual365Fixed()));
        BlackScholesMertonProcess process(spot, q, r, vol);

        std::string script = R"(state = { KO=false }
function on_observation(spot,strike,upMult,downMult,state)
  if state.KO then return true end
  if spot > strike*upMult then state.KO=true; return true end
  if spot < strike*downMult then state.KO=true; return true end
  return false
end)";
        ScriptedBarrierConfig cfg(100.0, 1.10, 0.90, 2000, 7, script);
        Real v = priceScriptedBarrier(process, maturity, cfg, Option::Call);
        std::cout << "Scripted barrier MC price: " << v << std::endl;
        // Sanity: should be <= vanilla call price
        auto payoff = ext::make_shared<PlainVanillaPayoff>(Option::Call, 100.0);
        auto exercise = ext::make_shared<EuropeanExercise>(maturity);
        VanillaOption vanilla(payoff, exercise);
        vanilla.setPricingEngine(ext::make_shared<AnalyticEuropeanEngine>(ext::make_shared<BlackScholesMertonProcess>(spot,q,r,vol)));
        Real vanillaPrice = vanilla.NPV();
        if (v > vanillaPrice + 1e-6) {
            std::cerr << "Price sanity failure: barrier price > vanilla ("<<v<<" vs "<<vanillaPrice<<")" << std::endl; return 1;
        }
        std::cout << "Vanilla price: " << vanillaPrice << std::endl;
    } catch(std::exception& e) {
        std::cerr << "Exception: "<<e.what()<<std::endl; return 1;
    }
    return 0;
}
#else
int main(){ return 0; }
#endif
