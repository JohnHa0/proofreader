#include "inference/cscDecoder.h"
#include "common/unicode.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace proofreader::inference {

ConfusionSet::ConfusionSet() {
    // 内置高频公文与现代汉语同音/近音/形近混淆簇（双向互通）
    static const char* kClusters[] = {
        "的地得", "在再", "已以己矣", "作做坐座", "账帐胀杖", "像象相向项巷",
        "即既及急级极集籍计记纪技际继寄忌绩迹积激", "须需虚嘘",
        "厉励历利立力例粒丽隶俪栗", "署暑属蜀数黍", "制治致至置质秩帜炽滞",
        "形型刑行陉", "映应硬印", "录陆碌赂鹿露路戮", "权全泉拳诠痊醛",
        "功攻工公供恭宫弓躬", "渡度镀踱妒杜肚", "决诀抉绝倔掘撅",
        "题提蹄啼醍", "洲州舟周诌粥", "圆员缘原源园援元垣袁辕猿",
        "查察茬茶搽槎", "采彩睬踩菜", "练炼链恋敛", "振震赈镇阵",
        "贯灌惯冠罐观", "川穿传船椽", "副符幅福伏服浮扶弗拂袱",
        "成陈承城诚呈程乘惩澄橙", "部步布簿怖埠", "义议意益异译毅忆艺抑溢谊肄",
        "尤犹由邮油游忧优幽悠", "惟唯维违围伟伪苇纬委萎尾",
        "戴带代待贷殆怠袋逮", "竞竟境镜敬静净径劲痉胫",
        "辨辩辫瓣遍便变", "燥躁噪澡藻造皂灶", "合和河何核盒禾荷涸",
        "妨防坊芳肪访仿纺放", "竣峻骏俊郡菌", "弛驰池迟持匙尺齿耻",
        "搏博薄膊勃驳泊箔", "暄喧宣轩渲染炫眩", "瑕暇霞辖狭匣侠峡",
        "诵颂讼送宋松耸怂", "详祥翔降享响想向", "倍备背辈碑悲杯狈焙",
        "梁粱良凉量粮晾谅辆", "蓬篷捧碰朋鹏膨", "壁璧避臂弊敝币必碧庇毖泌",
        "剑箭健建见件间渐践鉴键舰谏", "雀鹊确却缺榷", "新心辛薪欣馨芯忻锌",
        "清青轻情晴请倾氢卿顷", "生声升胜牲甥深身申伸审慎渗",
        "事是式势世市示视室士氏仕试饰拭誓逝嗜恃", "民名明鸣铭冥茗溟",
        "政正证症郑挣睁铮帧", "保报抱暴刨鲍爆豹堡褒", "进近尽劲禁晋浸烬觐",
        "汇会绘诲晦秽惠慧卉", "检捡俭剑渐谏碱减鉴", "反映反应",
        "筹畴踌稠绸酬愁仇", "厉励", "概慨溉钙", "犷旷框眶况矿",
        "荟烩绘会", "青睐昧寐魅妹", "贸冒帽貌茂袤", "缅湎腼面棉绵",
        "磐盘蟠判畔叛", "遵尊樽", "溯朔塑宿粟俗肃素速", "恣姿资咨滋籽紫字自",
        "候侯喉猴瘊", "按安案暗岸黯", "纯醇淳蠢", "陷阱井颈景警憬",
        "灸炙久九酒韭咎旧救就舅", "笼拢聋珑咙龙隆垄", "厉历励利",
        "釜斧抚辅府腐俯付负附赴副富赋缚腹覆", "委曲屈趋驱躯区岖",
        "颖影映硬迎盈营蝇赢", "毋无勿巫诬屋吾梧吴", "统筹畴", "毕必毖庇碧壁",
        "源园员圆缘原援", "奇其期欺戚漆凄栖崎骑棋旗祈企岂启起气弃汽契砌器",
        "轮伦沦抡论仑", "鸦雅哑亚讶押鸭芽涯衙", "砭贬扁遍编蝙鞭边",
        "缪谬谋眸牟绸稠愁", "截接捷竭洁结劫杰睫", "筹愁仇绸稠酬畴",
        "诡鬼轨癸晷跪柜贵桂", "铤挺艇廷庭亭停婷霆", "罄磬庆清轻倾请情",
        "督都睹赌覩毒读独牍犊", "察查差插叉茶", "纲刚钢岗港杠肛缸",
        "销消霄宵逍硝削孝效校笑啸", "销账报账结账台账账号账户",
        "法治法制", "报到报道", "考察考查", "权利权力", "启用起用", "沟通勾通",
        "截至截止", "必须必需", "赋予付予予与誉预域育郁裕狱浴欲愈御寓遇喻"
    };
    for (const char* cl : kClusters) {
        addClusterUtf8(cl);
    }
}

void ConfusionSet::addClusterUtf8(const std::string& charsUtf8) {
    const unicode::TextIndex idx(charsUtf8);
    const uint32_t n = idx.size();
    std::vector<uint32_t> cps;
    cps.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t cp = idx.at(i);
        if (cp >= 0x4E00 && cp <= 0x9FFF) cps.push_back(cp);
    }
    for (size_t i = 0; i < cps.size(); ++i) {
        auto& dst = table_[cps[i]];
        for (size_t j = 0; j < cps.size(); ++j) {
            if (cps[i] != cps[j]) dst.insert(cps[j]);
        }
    }
}

void ConfusionSet::addDirectedPair(uint32_t wrongCp, uint32_t rightCp) {
    if (wrongCp != rightCp && wrongCp >= 0x4E00 && wrongCp <= 0x9FFF &&
        rightCp >= 0x4E00 && rightCp <= 0x9FFF) {
        table_[wrongCp].insert(rightCp);
    }
}

bool ConfusionSet::loadExtraFile(const std::string& path) {
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray raw = f.readAll();
    if (raw.isEmpty()) return false;

    // 支持 JSON 格式 {"原": "候选串" 或 ["候","选"]} 或纯文本行格式 "原 候选串" / "原\t候选串"
    if (path.size() >= 5 && path.substr(path.size() - 5) == ".json") {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject obj = doc.object();
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                const std::string keyUtf8 = it.key().toStdString();
                if (unicode::countCodePoints(keyUtf8) != 1) continue;
                const uint32_t srcCp = unicode::codePointAt(keyUtf8, 0);
                if (it.value().isString()) {
                    const unicode::TextIndex ti(it.value().toString().toStdString());
                    for (uint32_t k = 0; k < ti.size(); ++k) addDirectedPair(srcCp, ti.at(k));
                } else if (it.value().isArray()) {
                    for (const QJsonValue& v : it.value().toArray()) {
                        const std::string s = v.toString().toStdString();
                        if (unicode::countCodePoints(s) == 1)
                            addDirectedPair(srcCp, unicode::codePointAt(s, 0));
                    }
                }
            }
            return true;
        }
    }

    std::istringstream iss(std::string(raw.constData(), static_cast<size_t>(raw.size())));
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        // 若包含空白/冒号/制表符则首字符为错字，后续汉字为候选；否则整行视作互通簇
        const unicode::TextIndex ti(line);
        if (ti.size() < 2) continue;
        bool hasSep = false;
        for (uint32_t k = 1; k < ti.size(); ++k) {
            const uint32_t c = ti.at(k);
            if (c == ' ' || c == '\t' || c == ':' || c == 0xFF1A) {
                hasSep = true;
                break;
            }
        }
        if (hasSep) {
            const uint32_t srcCp = ti.at(0);
            for (uint32_t k = 1; k < ti.size(); ++k) {
                addDirectedPair(srcCp, ti.at(k));
            }
        } else {
            addClusterUtf8(line);
        }
    }
    return true;
}

bool ConfusionSet::areConfusable(uint32_t origCp, uint32_t candCp) const {
    if (origCp == candCp) return false;
    const auto it = table_.find(origCp);
    if (it == table_.end()) return false;
    return it->second.count(candCp) != 0;
}

std::vector<Issue> decodeCscWindowLogits(const EncodedSequence& encoded,
                                         const float* logits,
                                         size_t seqLen,
                                         size_t vocabSize,
                                         const WordPieceTokenizer& tokenizer,
                                         const ConfusionSet& confusion,
                                         const CscDecodeConfig& cfg,
                                         const std::string& blockId,
                                         const std::string& modelId,
                                         const std::string& modelVersion) {
    std::vector<Issue> out;
    if (!logits || vocabSize == 0 || seqLen == 0) return out;
    const size_t nTok = std::min(seqLen, encoded.tokens.size());
    if (nTok <= 2) return out;

    for (size_t pos = 1; pos + 1 < nTok; ++pos) {
        const EncodedToken& tok = encoded.tokens[pos];
        if (!tok.isSingleHan || tok.endCp <= tok.startCp) continue;
        if (tok.id < 0 || static_cast<size_t>(tok.id) >= vocabSize) continue;

        const float* row = logits + pos * vocabSize;
        float maxLogit = row[0];
        int64_t bestId = 0;
        for (size_t v = 1; v < vocabSize; ++v) {
            if (row[v] > maxLogit) {
                maxLogit = row[v];
                bestId = static_cast<int64_t>(v);
            }
        }

        // 计算数值稳定 Softmax 分母，同时跟踪混淆集内的最佳候选
        const uint32_t origCp = unicode::codePointAt(tok.surface, 0);
        double sumExp = 0.0;
        int64_t bestConfusableId = -1;
        float bestConfusableLogit = -1e30f;

        for (size_t v = 0; v < vocabSize; ++v) {
            const double e = std::exp(static_cast<double>(row[v] - maxLogit));
            sumExp += e;
            if (static_cast<int64_t>(v) != tok.id && tokenizer.isSingleHanTokenId(static_cast<int64_t>(v))) {
                if (row[v] > bestConfusableLogit) {
                    const std::string candStr = tokenizer.idToToken(static_cast<int64_t>(v));
                    const uint32_t candCp = unicode::codePointAt(candStr, 0);
                    if (confusion.areConfusable(origCp, candCp)) {
                        bestConfusableLogit = row[v];
                        bestConfusableId = static_cast<int64_t>(v);
                    }
                }
            }
        }
        if (sumExp <= 0.0) continue;

        const double origProb = std::exp(static_cast<double>(row[tok.id] - maxLogit)) / sumExp;
        if (origProb >= cfg.maxOrigKeepProb) continue;

        int64_t chosenId = -1;
        double chosenProb = 0.0;

        if (bestConfusableId >= 0) {
            const double confProb = std::exp(static_cast<double>(bestConfusableLogit - maxLogit)) / sumExp;
            if (confProb >= cfg.minConfidence &&
                confProb / std::max(origProb, 1e-9) >= cfg.minProbRatio) {
                chosenId = bestConfusableId;
                chosenProb = confProb;
            }
        }

        if (chosenId < 0 && bestId != tok.id && tokenizer.isSingleHanTokenId(bestId)) {
            const double topProb = std::exp(static_cast<double>(row[bestId] - maxLogit)) / sumExp;
            const std::string topStr = tokenizer.idToToken(bestId);
            const uint32_t topCp = unicode::codePointAt(topStr, 0);
            const bool inConf = confusion.areConfusable(origCp, topCp);
            if (!cfg.requireConfusionSet) {
                if (topProb >= cfg.minConfidence &&
                    topProb / std::max(origProb, 1e-9) >= cfg.minProbRatio) {
                    chosenId = bestId;
                    chosenProb = topProb;
                }
            } else if (!inConf && topProb >= cfg.ultraHighBypassProb && origProb < 5e-4) {
                chosenId = bestId;
                chosenProb = topProb;
            }
        }

        if (chosenId < 0) continue;
        const std::string sugUtf8 = tokenizer.idToToken(chosenId);
        if (sugUtf8.empty() || sugUtf8 == tok.surface) continue;

        Issue iss;
        iss.category = "typo";
        iss.severity = (chosenProb >= 0.95) ? "error" : "warning";
        iss.fixKind = FixKind::Replace;
        iss.anchor.blockId = blockId;
        iss.anchor.span = {tok.startCp, tok.endCp};
        iss.original = tok.surface;
        iss.suggestion = sugUtf8;
        char buf[192];
        std::snprintf(buf, sizeof(buf),
                      "轻量模型检出疑似别字“%s”→“%s”（置信度 %.1f%%，原字概率 %.2f%%）",
                      tok.surface.c_str(), sugUtf8.c_str(),
                      chosenProb * 100.0, origProb * 100.0);
        iss.explanation = buf;
        iss.sourceKind = "model";
        iss.sourceId = modelId.empty() ? "onnx-csc" : modelId;
        iss.sourceVersion = modelVersion.empty() ? "1.0.0" : modelVersion;
        iss.evidence = "local-csc-model (" + iss.sourceId + ")";
        iss.safeToOfferApply = false;
        iss.id = iss.sourceId + "#" + blockId + "#" + std::to_string(tok.startCp);
        out.push_back(std::move(iss));
    }
    return out;
}

}  // namespace proofreader::inference
