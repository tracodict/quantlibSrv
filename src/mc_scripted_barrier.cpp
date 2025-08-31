#include "mc_scripted_barrier.hpp"
#ifdef HAVE_LUA
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#endif
#include <ql/quantlib.hpp>
#include <sstream>

using namespace QuantLib;

namespace qlscript {

#ifdef HAVE_LUA
struct LuaStateDeleter { void operator()(lua_State* L) const { if(L) lua_close(L); } };
#endif

ScriptedBarrierConfig::ScriptedBarrierConfig(Real strike, Real upMult, Real downMult,
                                             Size paths, Size obs, std::string script)
: strike_(strike), upMult_(upMult), downMult_(downMult), paths_(paths), observations_(obs), script_(std::move(script)) {}

#ifdef HAVE_LUA
class LuaBarrierEvaluator : public BarrierEvaluator {
    std::unique_ptr<lua_State, LuaStateDeleter> L_;
public:
    explicit LuaBarrierEvaluator(const ScriptedBarrierConfig& cfg) {
        L_.reset(luaL_newstate());
        luaL_openlibs(L_.get());
        // remove unsafe libs (io, os)
        lua_pushnil(L_.get()); lua_setglobal(L_.get(), "io");
        lua_pushnil(L_.get()); lua_setglobal(L_.get(), "os");
        std::string wrapped = cfg.script_;
        if(luaL_loadstring(L_.get(), wrapped.c_str()) || lua_pcall(L_.get(),0,0,0)) {
            std::ostringstream oss; oss << "Lua load error: " << lua_tostring(L_.get(), -1); throw std::runtime_error(oss.str()); }
        // Create state table if script didn't
        lua_getglobal(L_.get(), "state");
        if(lua_isnil(L_.get(), -1)) { lua_pop(L_.get(),1); lua_newtable(L_.get()); lua_pushboolean(L_.get(),0); lua_setfield(L_.get(), -2, "KO"); lua_setglobal(L_.get(), "state"); }
    }
    bool apply(Real spot, const ScriptedBarrierConfig& cfg) override {
        lua_getglobal(L_.get(), "on_observation");
        if(!lua_isfunction(L_.get(), -1)) throw std::runtime_error("Lua: on_observation not found");
        lua_pushnumber(L_.get(), spot);
        lua_pushnumber(L_.get(), cfg.strike_);
        lua_pushnumber(L_.get(), cfg.upMult_);
        lua_pushnumber(L_.get(), cfg.downMult_);
        lua_getglobal(L_.get(), "state");
        if(lua_pcall(L_.get(),5,1,0)!=0) {
            std::ostringstream oss; oss << "Lua runtime error: " << lua_tostring(L_.get(), -1); throw std::runtime_error(oss.str()); }
        bool ko = lua_toboolean(L_.get(), -1);
        lua_pop(L_.get(),1);
        return ko;
    }
};
#endif

std::unique_ptr<BarrierEvaluator> makeEvaluator(const ScriptedBarrierConfig& cfg) {
#ifdef HAVE_LUA
    return std::unique_ptr<BarrierEvaluator>(new LuaBarrierEvaluator(cfg));
#else
    QL_FAIL("Lua not available - scripted barrier feature disabled");
#endif
}

Real priceScriptedBarrier(const BlackScholesMertonProcess& process,
                          const Date& maturity,
                          const ScriptedBarrierConfig& cfg,
                          Option::Type type) {
    Time T = process.time(maturity);
    Size obs = cfg.observations_;
    TimeGrid grid(T, obs-1);
    DiscountFactor df = process.riskFreeRate()->discount(maturity);

    auto evaluator = makeEvaluator(cfg);

    Statistics stats;
    // Use a multi-dimensional low discrepancy generator, draw one dimension per step
    PseudoRandom::rsg_type rsg = PseudoRandom::make_sequence_generator(grid.size()-1, 42);

    InverseCumulativeNormal icn;
    for(Size p=0; p<cfg.paths_; ++p) {
        std::vector<Real> path(grid.size());
        path[0] = process.stateVariable()->value();
        Time tPrev = 0.0;
        for(Size i=1;i<grid.size();++i) {
            Time t = grid[i];
            Time dt = t - tPrev;
            Real u = rsg.nextSequence().value[0];
            if(u<=0.0) u = 1e-12; else if(u>=1.0) u = 1.0-1e-12; // clamp to open interval (0,1)
            Real z = icn(u);
            Real dw = z * std::sqrt(dt);
            path[i] = process.evolve(tPrev, path[i-1], dt, dw);
            tPrev = t;
        }
        bool ko=false;
        for(Size i=0;i<path.size() && !ko;++i) {
            ko = evaluator->apply(path[i], cfg);
        }
        if(!ko) {
            Real ST = path.back();
            Real intrinsic = (type==Option::Call)? std::max(ST-cfg.strike_,0.0): std::max(cfg.strike_-ST,0.0);
            stats.add(df*intrinsic);
        } else {
            stats.add(0.0);
        }
    }
    return stats.mean();
}

} // namespace qlscript
