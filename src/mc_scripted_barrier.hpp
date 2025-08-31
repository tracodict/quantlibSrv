#pragma once
#include <memory>
#include <string>
#include <ql/types.hpp>
#include <ql/option.hpp>

namespace QuantLib { class BlackScholesMertonProcess; class Date; }

namespace qlscript {

struct ScriptedBarrierConfig {
    QuantLib::Real strike_;
    QuantLib::Real upMult_;
    QuantLib::Real downMult_;
    QuantLib::Size paths_;
    QuantLib::Size observations_;
    std::string script_;
    ScriptedBarrierConfig(QuantLib::Real strike, QuantLib::Real upMult, QuantLib::Real downMult,
                          QuantLib::Size paths, QuantLib::Size obs, std::string script);
};

class BarrierEvaluator {
public:
    virtual ~BarrierEvaluator() = default;
    virtual bool apply(QuantLib::Real spot, const ScriptedBarrierConfig& cfg) = 0;
};

std::unique_ptr<BarrierEvaluator> makeEvaluator(const ScriptedBarrierConfig& cfg);

QuantLib::Real priceScriptedBarrier(const QuantLib::BlackScholesMertonProcess& process,
                                    const QuantLib::Date& maturity,
                                    const ScriptedBarrierConfig& cfg,
                                    QuantLib::Option::Type type);

} // namespace qlscript
