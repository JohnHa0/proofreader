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
    v.push_back(std::make_unique<R07Attachment>());
    v.push_back(std::make_unique<R08OfficialStructure>());
    v.push_back(std::make_unique<R11NumericUnit>());
    v.push_back(std::make_unique<R12NameConsistency>());
    v.push_back(std::make_unique<R13ChineseTypo>());
    v.push_back(std::make_unique<R14DocNoFormat>());
    v.push_back(std::make_unique<R15NumRangePercent>());
    v.push_back(std::make_unique<R16PunctStandard>());
    v.push_back(std::make_unique<R17OfficialWording>());
    v.push_back(std::make_unique<R18UnitSymbolNorm>());
    v.push_back(std::make_unique<R19Expression>());
    v.push_back(std::make_unique<R20NumericArithmetic>());
    v.push_back(std::make_unique<R21TraditionalRedline>());
    return v;
}

}  // namespace proofreader::rules
