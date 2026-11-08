// 检测器工厂
#include "detectors.h"

namespace proofreader::rules {

std::vector<std::unique_ptr<IRuleChecker>> makeBuiltInDetectors() {
    std::vector<std::unique_ptr<IRuleChecker>> v;
    v.push_back(std::make_unique<R01DuplicatePunct>());
    v.push_back(std::make_unique<R02PairedSymbols>());
    v.push_back(std::make_unique<R03RepeatedWords>());
    v.push_back(std::make_unique<R04SpaceWidth>());
    v.push_back(std::make_unique<R05DateExpression>());
    v.push_back(std::make_unique<R06HeadingNumber>());
    return v;
}

}  // namespace proofreader::rules
