// R13 中文错别字、漏字与公文常见语病检查（纯本地确定性规则引擎，无需大模型）
// 设计原则：
//   1. 采用静态单次构建的 Unicode 码点 Aho-Corasick 自动机，单块扫描复杂度 O(N)；
//   2. 严格上下文边界守卫，宁缺毋滥，杜绝正常公文误报；
//   3. 每条检出均给出唯一、确定性的字面替换建议（safeToOfferApply=true），支持一键全部接受与实时预览。
#include "rules/detectors.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace proofreader::rules {

namespace {

enum class GuardKind : uint8_t {
    None = 0,
    RightStopOnly,       // 仅当右侧为句末/标点/虚词（的、了、地、是）时触发（防四字格前缀误报）
    RightNotExpected,    // 仅当右侧不等于 expectedRightCp（且不等于 altRightCp）时触发
};

struct PatternDef {
    const char* wrong;
    const char* right;
    const char* reason;
    const char* severity;  // "error" / "warning"
    GuardKind guard = GuardKind::None;
    uint32_t expectedRightCp = 0;
    uint32_t altRightCp1 = 0;
    uint32_t altRightCp2 = 0;
};

std::vector<uint32_t> toCodePoints(const std::string& utf8) {
    const unicode::TextIndex idx(utf8);
    std::vector<uint32_t> out;
    out.reserve(idx.size());
    for (uint32_t i = 0; i < idx.size(); ++i) out.push_back(idx.at(i));
    return out;
}

bool isStopOrParticle(uint32_t cp) {
    if (cp == UINT32_MAX) return true;
    switch (cp) {
        case ' ':
        case '\t':
        case '\r':
        case '\n':
        case ',':
        case '.':
        case ';':
        case ':':
        case '!':
        case '?':
        case ')':
        case ']':
        case 0xFF0C:  // ，
        case 0x3002:  // 。
        case 0xFF01:  // ！
        case 0xFF1F:  // ？
        case 0xFF1B:  // ；
        case 0xFF1A:  // ：
        case 0x3001:  // 、
        case 0xFF09:  // ）
        case 0x300B:  // 》
        case 0x3011:  // 】
        case 0x201D:  // ”
        case 0x2019:  // ’
        case 0x7684:  // 的
        case 0x4E86:  // 了
            return true;
        default:
            return false;
    }
}

const std::vector<PatternDef>& builtInPatterns() {
    static const std::vector<PatternDef> kPatterns = {
        // ---- 一、公文高频易混词与动宾搭配误用 ----
        {"做出决定", "作出决定", "公文搭配规范：抽象名词“决定”前宜用“作出”", "error"},
        {"做出部署", "作出部署", "公文搭配规范：抽象名词“部署”前宜用“作出”", "error"},
        {"做出贡献", "作出贡献", "公文搭配规范：抽象名词“贡献”前宜用“作出”", "error"},
        {"做出批示", "作出批示", "公文搭配规范：抽象名词“批示”前宜用“作出”", "error"},
        {"做出指示", "作出指示", "公文搭配规范：抽象名词“指示”前宜用“作出”", "error"},
        {"做出说明", "作出说明", "公文搭配规范：抽象名词“说明”前宜用“作出”", "warning"},
        {"做出解释", "作出解释", "公文搭配规范：抽象名词“解释”前宜用“作出”", "warning"},
        {"做出调整", "作出调整", "公文搭配规范：抽象名词“调整”前宜用“作出”", "warning"},
        {"做出表率", "作出表率", "公文搭配规范：“表率”前宜用“作出”", "warning"},
        {"做出判断", "作出判断", "公文搭配规范：“判断”前宜用“作出”", "warning"},
        {"做出承诺", "作出承诺", "公文搭配规范：“承诺”前宜用“作出”", "warning"},
        {"做出规定", "作出规定", "公文搭配规范：“规定”前宜用“作出”", "error"},
        {"做出安排", "作出安排", "公文搭配规范：“安排”前宜用“作出”", "warning"},
        {"做出处分", "作出处分", "公文搭配规范：“处分”前宜用“作出”", "error"},
        {"布署", "部署", "错别字（非规范异形词）：“布署”应写作“部署”", "error"},
        {"截止目前", "截至目前", "词义误用：“截止”不及物，后接时间宾语应使用“截至”", "error"},
        {"截止今日", "截至今日", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止今天", "截至今天", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止昨日", "截至昨日", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止年底", "截至年底", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止月末", "截至月末", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止月底", "截至月底", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止现在", "截至现在", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止今年", "截至今年", "词义误用：后接时间点应使用“截至”", "error"},
        {"截止发稿", "截至发稿", "词义误用：后接时间点应使用“截至”", "error"},
        {"帐号", "账号", "用字不规范：财会、户头类词语应使用贝字旁“账号”", "error"},
        {"帐户", "账户", "用字不规范：财会、户头类词语应使用贝字旁“账户”", "error"},
        {"台帐", "台账", "用字不规范：应写作“台账”", "error"},
        {"报帐", "报账", "用字不规范：应写作“报账”", "error"},
        {"结帐", "结账", "用字不规范：应写作“结账”", "error"},
        {"对帐", "对账", "用字不规范：应写作“对账”", "error"},
        {"总帐", "总账", "用字不规范：应写作“总账”", "error"},
        {"记帐", "记账", "用字不规范：应写作“记账”", "error"},
        {"转帐", "转账", "用字不规范：应写作“转账”", "error"},
        {"查帐", "查账", "用字不规范：应写作“查账”", "error"},
        {"入帐", "入账", "用字不规范：应写作“入账”", "error"},
        {"出帐", "出账", "用字不规范：应写作“出账”", "error"},
        {"欠帐", "欠账", "用字不规范：应写作“欠账”", "error"},
        {"算帐", "算账", "用字不规范：应写作“算账”", "error"},
        {"坏帐", "坏账", "用字不规范：应写作“坏账”", "error"},
        {"流水帐", "流水账", "用字不规范：应写作“流水账”", "error"},
        {"登陆系统", "登录系统", "同音词误用：进入信息系统应使用“登录”而非“登陆”", "error"},
        {"登陆平台", "登录平台", "同音词误用：进入信息平台应使用“登录”", "error"},
        {"登陆网站", "登录网站", "同音词误用：访问网站账号应使用“登录”", "error"},
        {"登陆账号", "登录账号", "同音词误用：应写作“登录账号”", "error"},
        {"登陆账户", "登录账户", "同音词误用：应写作“登录账户”", "error"},
        {"登陆密码", "登录密码", "同音词误用：应写作“登录密码”", "error"},
        {"登陆界面", "登录界面", "同音词误用：应写作“登录界面”", "error"},
        {"扫码登陆", "扫码登录", "同音词误用：应写作“扫码登录”", "error"},
        {"用户登陆", "用户登录", "同音词误用：应写作“用户登录”", "error"},
        {"反应问题", "反映问题", "同音词误用：向上级或部门表达问题应使用“反映”", "error"},
        {"反应情况", "反映情况", "同音词误用：汇报或表达情况应使用“反映”", "error"},
        {"反应诉求", "反映诉求", "同音词误用：表达群众诉求应使用“反映”", "error"},
        {"反应意见", "反映意见", "同音词误用：表达意见建议应使用“反映”", "error"},
        {"群众反应", "群众反映", "同音词误用：群众表达意见情况宜写作“群众反映”", "warning"},
        {"合法权力", "合法权利", "词义误用：公民或法人依法享有的权益应写作“合法权利”", "error"},
        {"公民权力", "公民权利", "词义误用：公民依法享有的权益应写作“公民权利”", "error"},
        {"消费者权力", "消费者权利", "词义误用：应写作“消费者权利”", "error"},
        {"人身权力", "人身权利", "词义误用：应写作“人身权利”", "error"},
        {"剥夺政治权力", "剥夺政治权利", "法律术语误用：应写作“剥夺政治权利”", "error"},
        {"必须品", "必需品", "同音词误用：名词“必需品”应使用“必需”", "error"},
        {"必需要", "必须要", "同音词误用：副词修饰动词应写作“必须要”", "error"},
        {"必需坚持", "必须坚持", "同音词误用：副词修饰动词应写作“必须坚持”", "error"},
        {"必需严格", "必须严格", "同音词误用：副词修饰形容词/动词应写作“必须严格”", "error"},
        {"必需加强", "必须加强", "同音词误用：应写作“必须加强”", "error"},
        {"必需高度", "必须高度", "同音词误用：应写作“必须高度”", "error"},
        {"必需立即", "必须立即", "同音词误用：应写作“必须立即”", "error"},
        {"必需切实", "必须切实", "同音词误用：应写作“必须切实”", "error"},
        {"必需认真", "必须认真", "同音词误用：应写作“必须认真”", "error"},
        {"签定", "签订", "用字不规范：签署合同协议应写作“签订”", "error"},
        {"公章起用", "公章启用", "同音词误用：开始使用印章/系统应使用“启用”（“起用”用于人员任用）", "error"},
        {"起用新印章", "启用新印章", "同音词误用：印章开始使用应写作“启用”", "error"},
        {"起用新系统", "启用新系统", "同音词误用：系统投入运行应写作“启用”", "error"},
        {"加强勾通", "加强沟通", "错别字：“勾通”含贬义（暗中串通），正常交流联络应写作“沟通”", "error"},
        {"工作勾通", "工作沟通", "错别字：正常交流联络应写作“工作沟通”", "error"},
        {"积极勾通", "积极沟通", "错别字：应写作“积极沟通”", "error"},
        {"付予", "赋予", "错别字：交给重大任务或使命应写作“赋予”", "error"},

        // ---- 二、高频同音/形近错别字与成语纠错 ----
        {"以经", "已经", "同音错别字：“以经”应写作“已经”", "error"},
        {"己经", "已经", "形近错别字：“己经”应写作“已经”", "error"},
        {"因该", "应该", "同音错别字：“因该”应写作“应该”", "error"},
        {"即然", "既然", "形近错别字：“即然”应写作“既然”", "error"},
        {"既使", "即使", "形近错别字：“既使”应写作“即使”", "error"},
        {"既便", "即便", "形近错别字：“既便”应写作“即便”", "error"},
        {"好象", "好像", "非规范字形：“好象”应写作“好像”", "error"},
        {"原固", "缘故", "同音错别字：“原固”应写作“缘故”", "error"},
        {"严历", "严厉", "形近错别字：“严历”应写作“严厉”", "error"},
        {"松驰", "松弛", "形近错别字：弓字旁，“松驰”应写作“松弛”", "error"},
        {"震憾", "震撼", "形近错别字：“震憾”应写作“震撼”", "error"},
        {"幅射", "辐射", "形近错别字：车字旁，“幅射”应写作“辐射”", "error"},
        {"装璜", "装潢", "形近错别字：三点水，“装璜”应写作“装潢”", "error"},
        {"渲泄", "宣泄", "形近错别字：“渲泄”应写作“宣泄”", "error"},
        {"脉博", "脉搏", "形近错别字：提手旁，“脉博”应写作“脉搏”", "error"},
        {"报歉", "抱歉", "同音错别字：“报歉”应写作“抱歉”", "error"},
        {"寒喧", "寒暄", "形近错别字：日字旁，“寒喧”应写作“寒暄”", "error"},
        {"暇疵", "瑕疵", "形近错别字：王字旁，“暇疵”应写作“瑕疵”", "error"},
        {"诀择", "抉择", "形近错别字：提手旁，“诀择”应写作“抉择”", "error"},
        {"题纲", "提纲", "同音错别字：“题纲”应写作“提纲”", "error"},
        {"挖墙角", "挖墙脚", "常见错别字：“挖墙角”应写作“挖墙脚”", "error"},
        {"主弦律", "主旋律", "同音错别字：“主弦律”应写作“主旋律”", "error"},
        {"渡假", "度假", "用字错误：时间度过应写作“度假”", "error"},
        {"家俱", "家具", "非规范异形词：“家俱”应写作“家具”", "error"},
        {"重迭", "重叠", "非规范字形：“重迭”应写作“重叠”", "error"},
        {"凑和", "凑合", "同音错别字：“凑和”应写作“凑合”", "error"},
        {"防碍", "妨碍", "同音错别字：“防碍”应写作“妨碍”", "error"},
        {"气慨", "气概", "形近错别字：木字旁，“气慨”应写作“气概”", "error"},
        {"粗旷", "粗犷", "形近错别字：反犬旁，“粗旷”应写作“粗犷”", "error"},
        {"峻工", "竣工", "形近错别字：立字旁，“峻工”应写作“竣工”", "error"},
        {"青昧", "青睐", "形近错别字：“青昧”应写作“青睐”", "error"},
        {"冒然", "贸然", "同音错别字：“冒然”应写作“贸然”", "error"},
        {"湎怀", "缅怀", "形近错别字：绞丝旁，“湎怀”应写作“缅怀”", "error"},
        {"盘石", "磐石", "同音错别字：“盘石”应写作“磐石”", "error"},
        {"座镇", "坐镇", "同音错别字：“座镇”应写作“坐镇”", "error"},
        {"坐谈", "座谈", "同音错别字：“坐谈”应写作“座谈”", "error"},
        {"遵寻", "遵循", "同音错别字：“遵寻”应写作“遵循”", "error"},
        {"追朔", "追溯", "形近错别字：三点水，“追朔”应写作“追溯”", "error"},
        {"姿意", "恣意", "形近错别字：“姿意”应写作“恣意”", "error"},
        {"侯选", "候选", "形近错别字：中间有竖，“侯选”应写作“候选”", "error"},
        {"按排", "安排", "同音错别字：“按排”应写作“安排”", "error"},
        {"部置", "布置", "同音错别字：“部置”应写作“布置”", "error"},
        {"纯碎", "纯粹", "形近错别字：米字旁，“纯碎”应写作“纯粹”", "error"},
        {"凋蔽", "凋敝", "同音错别字：“凋蔽”应写作“凋敝”", "error"},
        {"陷井", "陷阱", "同音错别字：“陷井”应写作“陷阱”", "error"},
        {"幅圆", "幅员", "同音错别字：如幅员辽阔，“幅圆”应写作“幅员”", "error"},
        {"痉孪", "痉挛", "形近错别字：“痉孪”应写作“痉挛”", "error"},
        {"针炙", "针灸", "形近错别字：“针炙”应写作“针灸”", "error"},
        {"水笼头", "水龙头", "常见错别字：“水笼头”应写作“水龙头”", "error"},
        {"名信片", "明信片", "常见错别字：“名信片”应写作“明信片”", "error"},
        {"坐右铭", "座右铭", "常见错别字：“坐右铭”应写作“座右铭”", "error"},
        {"一如即往", "一如既往", "成语错别字：“一如即往”应写作“一如既往”", "error"},
        {"再接再励", "再接再厉", "成语错别字：“再接再励”应写作“再接再厉”", "error"},
        {"迫不急待", "迫不及待", "成语错别字：“迫不急待”应写作“迫不及待”", "error"},
        {"按步就班", "按部就班", "成语错别字：“按步就班”应写作“按部就班”", "error"},
        {"实事求事", "实事求是", "成语错别字：“实事求事”应写作“实事求是”", "error"},
        {"墨守陈规", "墨守成规", "成语错别字：“墨守陈规”应写作“墨守成规”", "error"},
        {"变本加利", "变本加厉", "成语错别字：“变本加利”应写作“变本加厉”", "error"},
        {"走头无路", "走投无路", "成语错别字：“走头无路”应写作“走投无路”", "error"},
        {"名符其实", "名副其实", "成语错别字：“名符其实”应写作“名副其实”", "error"},
        {"穿流不息", "川流不息", "成语错别字：“穿流不息”应写作“川流不息”", "error"},
        {"金榜提名", "金榜题名", "成语错别字：“金榜提名”应写作“金榜题名”", "error"},
        {"甘败下风", "甘拜下风", "成语错别字：“甘败下风”应写作“甘拜下风”", "error"},
        {"自抱自弃", "自暴自弃", "成语错别字：“自抱自弃”应写作“自暴自弃”", "error"},
        {"集思广意", "集思广益", "成语错别字：“集思广意”应写作“集思广益”", "error"},
        {"莫明其妙", "莫名其妙", "成语错别字：“莫明其妙”应写作“莫名其妙”", "error"},
        {"破斧沉舟", "破釜沉舟", "成语错别字：“破斧沉舟”应写作“破釜沉舟”", "error"},
        {"即往不咎", "既往不咎", "成语错别字：“即往不咎”应写作“既往不咎”", "error"},
        {"委屈求全", "委曲求全", "成语错别字：“委屈求全”应写作“委曲求全”", "error"},
        {"脱影而出", "脱颖而出", "成语错别字：“脱影而出”应写作“脱颖而出”", "error"},
        {"无庸置疑", "毋庸置疑", "成语错别字：“无庸置疑”应写作“毋庸置疑”", "error"},
        {"勿庸置疑", "毋庸置疑", "成语错别字：“勿庸置疑”应写作“毋庸置疑”", "error"},
        {"融汇贯通", "融会贯通", "成语错别字：“融汇贯通”应写作“融会贯通”", "error"},
        {"防微杜建", "防微杜渐", "成语错别字：“防微杜建”应写作“防微杜渐”", "error"},
        {"巡序渐进", "循序渐进", "成语错别字：“巡序渐进”应写作“循序渐进”", "error"},
        {"统畴兼顾", "统筹兼顾", "成语错别字：“统畴兼顾”应写作“统筹兼顾”", "error"},
        {"雷励风行", "雷厉风行", "成语错别字：“雷励风行”应写作“雷厉风行”", "error"},
        {"原形必露", "原形毕露", "成语错别字：“原形必露”应写作“原形毕露”", "error"},
        {"原型毕露", "原形毕露", "成语错别字：“原型毕露”应写作“原形毕露”", "error"},
        {"谈笑风声", "谈笑风生", "成语错别字：“谈笑风声”应写作“谈笑风生”", "error"},
        {"世外桃园", "世外桃源", "成语错别字：“世外桃园”应写作“世外桃源”", "error"},
        {"出其制胜", "出奇制胜", "成语错别字：“出其制胜”应写作“出奇制胜”", "error"},
        {"美仑美奂", "美轮美奂", "成语错别字：“美仑美奂”应写作“美轮美奂”", "error"},
        {"雅雀无声", "鸦雀无声", "成语错别字：“雅雀无声”应写作“鸦雀无声”", "error"},
        {"语无论次", "语无伦次", "成语错别字：“语无论次”应写作“语无伦次”", "error"},
        {"不径而走", "不胫而走", "成语错别字：“不径而走”应写作“不胫而走”", "error"},
        {"针贬时弊", "针砭时弊", "成语错别字：“针贬时弊”应写作“针砭时弊”", "error"},
        {"责无旁代", "责无旁贷", "成语错别字：“责无旁代”应写作“责无旁贷”", "error"},
        {"相辅相承", "相辅相成", "成语错别字：“相辅相承”应写作“相辅相成”", "error"},
        {"因地治宜", "因地制宜", "成语错别字：“因地治宜”应写作“因地制宜”", "error"},
        {"未雨绸谬", "未雨绸缪", "成语错别字：“未雨绸谬”应写作“未雨绸缪”", "error"},
        {"直接了当", "直截了当", "成语错别字：“直接了当”应写作“直截了当”", "error"},
        {"不可思义", "不可思议", "成语错别字：“不可思义”应写作“不可思议”", "error"},
        {"不记其数", "不计其数", "成语错别字：“不记其数”应写作“不计其数”", "error"},
        {"拭目以代", "拭目以待", "成语错别字：“拭目以代”应写作“拭目以待”", "error"},
        {"一愁莫展", "一筹莫展", "成语错别字：“一愁莫展”应写作“一筹莫展”", "error"},
        {"全神灌注", "全神贯注", "成语错别字：“全神灌注”应写作“全神贯注”", "error"},
        {"水乳交溶", "水乳交融", "成语错别字：“水乳交溶”应写作“水乳交融”", "error"},
        {"阴谋鬼计", "阴谋诡计", "成语错别字：“阴谋鬼计”应写作“阴谋诡计”", "error"},
        {"推心至腹", "推心置腹", "成语错别字：“推心至腹”应写作“推心置腹”", "error"},
        {"挺而走险", "铤而走险", "成语错别字：“挺而走险”应写作“铤而走险”", "error"},
        {"再所不惜", "在所不惜", "成语错别字：“再所不惜”应写作“在所不惜”", "error"},
        {"沤心沥血", "呕心沥血", "成语错别字：“沤心沥血”应写作“呕心沥血”", "error"},
        {"磬竹难书", "罄竹难书", "成语错别字：“磬竹难书”应写作“罄竹难书”", "error"},
        {"兴高彩烈", "兴高采烈", "成语错别字：“兴高彩烈”应写作“兴高采烈”", "error"},
        {"神彩奕奕", "神采奕奕", "成语错别字：“神彩奕奕”应写作“神采奕奕”", "error"},
        {"于此同时", "与此同时", "固定词组错别字：“于此同时”应写作“与此同时”", "error"},
        {"一落千仗", "一落千丈", "成语错别字：“一落千仗”应写作“一落千丈”", "error"},
        {"事倍工半", "事倍功半", "成语错别字：“事倍工半”应写作“事倍功半”", "error"},
        {"事半工倍", "事半功倍", "成语错别字：“事半工倍”应写作“事半功倍”", "error"},
        {"礼上往来", "礼尚往来", "成语错别字：“礼上往来”应写作“礼尚往来”", "error"},
        {"相形见拙", "相形见绌", "成语错别字：“相形见拙”应写作“相形见绌”", "error"},
        {"甘败下风", "甘拜下风", "成语错别字：“甘败下风”应写作“甘拜下风”", "error"},
        {"穿流不息", "川流不息", "成语错别字：“穿流不息”应写作“川流不息”", "error"},
        {"水泻不通", "水泄不通", "成语错别字：“水泻不通”应写作“水泄不通”", "error"},
        {"一脉相成", "一脉相承", "成语错别字：“一脉相成”应写作“一脉相承”", "error"},
        {"集思广议", "集思广益", "成语错别字：“集思广议”应写作“集思广益”", "error"},
        {"各书己见", "各抒己见", "成语错别字：“各书己见”应写作“各抒己见”", "error"},

        // ---- 三、公文漏字检测（专名/固定词组中字脱落 + 右边界守卫尾字脱落） ----
        {"中华人民国", "中华人民共和国", "疑似漏字：缺少“共和”二字", "error"},
        {"中华人共和国", "中华人民共和国", "疑似漏字：缺少“民”字", "error"},
        {"中华人民共和", "中华人民共和国", "疑似漏字：缺少“国”字", "error", GuardKind::RightNotExpected, 0x56FD},
        {"中国共党", "中国共产党", "疑似漏字：缺少“产”字", "error"},
        {"国务院办厅", "国务院办公厅", "疑似漏字：缺少“公”字", "error"},
        {"全国人大常会", "全国人大常委会", "疑似漏字：缺少“委”字", "error"},
        {"高质量展", "高质量发展", "疑似漏字：缺少“发”字", "error"},
        {"营商境", "营商环境", "疑似漏字：缺少“环”字", "error"},
        {"社会义", "社会主义", "疑似漏字：缺少“主”字", "error"},
        {"中国特色社会主", "中国特色社会主义", "疑似漏字：缺少“义”字", "error", GuardKind::RightNotExpected, 0x4E49},
        {"人民群", "人民群众", "疑似漏字：缺少“众”字", "error", GuardKind::RightNotExpected, 0x4F17, 0x4F53, 0x50CF},
        {"市场监管理局", "市场监督管理局", "疑似漏字：缺少“督”字", "error"},
        {"发展和改委员会", "发展和改革委员会", "疑似漏字：缺少“革”字", "error"},
        {"党风廉建设", "党风廉政建设", "疑似漏字：缺少“政”字", "error"},
        {"安全生责任", "安全生产责任", "疑似漏字：缺少“产”字", "error"},
        {"突发事应急", "突发事件应急", "疑似漏字：缺少“件”字", "error"},
        {"以人民中心", "以人民为中心", "疑似漏字：固定表述缺少“为”字", "error"},
        {"以经济建设中心", "以经济建设为中心", "疑似漏字：固定表述缺少“为”字", "error"},
        {"以高质量发展主题", "以高质量发展为主题", "疑似漏字：固定表述缺少“为”字", "error"},

        // 四字公文高频短语尾字脱落（严格限制右侧为句读标点/句末/虚词，零误报）
        {"贯彻落", "贯彻落实", "疑似漏字：“贯彻落实”漏写末字“实”", "error", GuardKind::RightStopOnly},
        {"高度重", "高度重视", "疑似漏字：“高度重视”漏写末字“视”", "error", GuardKind::RightStopOnly},
        {"全力以", "全力以赴", "疑似漏字：“全力以赴”漏写末字“赴”", "error", GuardKind::RightStopOnly},
        {"当务之", "当务之急", "疑似漏字：“当务之急”漏写末字“急”", "error", GuardKind::RightStopOnly},
        {"显而易", "显而易见", "疑似漏字：“显而易见”漏写末字“见”", "error", GuardKind::RightStopOnly},
        {"不言而", "不言而喻", "疑似漏字：“不言而喻”漏写末字“喻”", "error", GuardKind::RightStopOnly},
        {"毫不动", "毫不动摇", "疑似漏字：“毫不动摇”漏写末字“摇”", "error", GuardKind::RightStopOnly},
        {"坚定不", "坚定不移", "疑似漏字：“坚定不移”漏写末字“移”", "error", GuardKind::RightStopOnly},
        {"一如既", "一如既往", "疑似漏字：“一如既往”漏写末字“往”", "error", GuardKind::RightStopOnly},
        {"不可或", "不可或缺", "疑似漏字：“不可或缺”漏写末字“缺”", "error", GuardKind::RightStopOnly},
        {"实事求", "实事求是", "疑似漏字：“实事求是”漏写末字“是”", "error", GuardKind::RightStopOnly},
        {"持之以", "持之以恒", "疑似漏字：“持之以恒”漏写末字“恒”", "error", GuardKind::RightStopOnly},
        {"行之有", "行之有效", "疑似漏字：“行之有效”漏写末字“效”", "error", GuardKind::RightStopOnly},
        {"齐心协", "齐心协力", "疑似漏字：“齐心协力”漏写末字“力”", "error", GuardKind::RightStopOnly},
        {"真抓实", "真抓实干", "疑似漏字：“真抓实干”漏写末字“干”", "error", GuardKind::RightStopOnly},
        {"弄虚作", "弄虚作假", "疑似漏字：“弄虚作假”漏写末字“假”", "error", GuardKind::RightStopOnly},
        {"循序渐", "循序渐进", "疑似漏字：“循序渐进”漏写末字“进”", "error", GuardKind::RightStopOnly},
        {"统筹兼", "统筹兼顾", "疑似漏字：“统筹兼顾”漏写末字“顾”", "error", GuardKind::RightStopOnly},
        {"因地制", "因地制宜", "疑似漏字：“因地制宜”漏写末字“宜”", "error", GuardKind::RightStopOnly},
        {"未雨绸", "未雨绸缪", "疑似漏字：“未雨绸缪”漏写末字“缪”", "error", GuardKind::RightStopOnly},
        {"毋庸置", "毋庸置疑", "疑似漏字：“毋庸置疑”漏写末字“疑”", "error", GuardKind::RightStopOnly},
        {"按照有关规", "按照有关规定", "疑似漏字：“有关规”后疑似漏写“定”字", "error", GuardKind::RightStopOnly},
        {"根据有关规", "根据有关规定", "疑似漏字：“有关规”后疑似漏写“定”字", "error", GuardKind::RightStopOnly},

        // ---- 四、常见公文语病：语义赘余与否定失当 ----
        {"目前的当务之急", "当务之急", "语义赘余：“当务”已含“当前应办之事”之意，“目前的”多余", "warning"},
        {"当前的当务之急", "当务之急", "语义赘余：“当务”已含当前之意，“当前的”多余", "warning"},
        {"涉及到", "涉及", "语义赘余：“涉及”本身已含关联到之意，“到”字赘余", "warning"},
        {"波及到", "波及", "语义赘余：“波及”本身已含扩散到之意，“到”字赘余", "warning"},
        {"付诸于", "付诸", "语义赘余：“诸”即“之于”，后接“于”字重复", "warning"},
        {"公诸于众", "公之于众", "成分赘余：“诸”即“之于”，宜改为“公之于众”或“公诸众”", "warning"},
        {"凯旋归来", "凯旋", "语义赘余：“凯旋”已含胜利归来之意，“归来”多余", "warning"},
        {"并非是", "并非", "语义赘余：“非”即“不是”，后接“是”字赘余", "warning"},
        {"悬殊很大", "悬殊", "语义赘余：“悬殊”本身即相差很远，“很大”多余", "warning"},
        {"过分溺爱", "溺爱", "语义赘余：“溺爱”本身即过分宠爱，“过分”多余", "warning"},
        {"免费赠送", "赠送", "语义赘余：“赠送”即无偿给予，“免费”多余", "warning"},
        {"防止不再发生", "防止再次发生", "否定失当：“防止”与“不再”构成双重否定导致语义相反", "error"},
        {"杜绝不再发生", "杜绝再次发生", "否定失当：“杜绝”与“不再”构成双重否定导致语义相反", "error"},
        {"避免不再发生", "避免再次发生", "否定失当：“避免”与“不再”构成双重否定导致语义相反", "error"},
        {"防止不再出现", "防止再次出现", "否定失当：“防止”与“不再”双重否定导致语义相反", "error"},
        {"避免不再出现", "避免再次出现", "否定失当：“避免”与“不再”双重否定导致语义相反", "error"},
        {"切忌不要", "切忌", "否定失当：“切忌”已含“千万不要”之意，后接“不要”导致语义相反", "error"},
        {"切忌不可", "切忌", "否定失当：“切忌”已含“不可”之意，双重否定失当", "error"},
    };
    return kPatterns;
}

struct AcHit {
    int patternIdx = 0;
    uint32_t cpLen = 0;
};

struct AcNode {
    std::unordered_map<uint32_t, int> next;
    int fail = 0;
    std::vector<AcHit> out;
};

class TypoAutomaton {
public:
    TypoAutomaton() {
        nodes_.resize(1);
        const auto& pats = builtInPatterns();
        for (int idx = 0; idx < static_cast<int>(pats.size()); ++idx) {
            const auto cps = toCodePoints(pats[idx].wrong);
            if (cps.empty()) continue;
            int state = 0;
            for (uint32_t ch : cps) {
                auto it = nodes_[state].next.find(ch);
                if (it == nodes_[state].next.end()) {
                    nodes_.emplace_back();
                    const int ns = static_cast<int>(nodes_.size()) - 1;
                    nodes_[state].next[ch] = ns;
                    state = ns;
                } else {
                    state = it->second;
                }
            }
            nodes_[state].out.push_back(AcHit{idx, static_cast<uint32_t>(cps.size())});
        }
        std::vector<int> q;
        q.reserve(nodes_.size());
        for (const auto& kv : nodes_[0].next) q.push_back(kv.second);
        size_t head = 0;
        while (head < q.size()) {
            const int u = q[head++];
            for (const auto& kv : nodes_[u].next) {
                const uint32_t ch = kv.first;
                const int v = kv.second;
                int f = nodes_[u].fail;
                while (f != 0 && nodes_[f].next.find(ch) == nodes_[f].next.end()) {
                    f = nodes_[f].fail;
                }
                auto fit = nodes_[f].next.find(ch);
                if (fit != nodes_[f].next.end() && fit->second != v) {
                    nodes_[v].fail = fit->second;
                }
                const auto& failOut = nodes_[nodes_[v].fail].out;
                nodes_[v].out.insert(nodes_[v].out.end(), failOut.begin(), failOut.end());
                q.push_back(v);
            }
        }
    }

    const std::vector<AcNode>& nodes() const { return nodes_; }

private:
    std::vector<AcNode> nodes_;
};

const TypoAutomaton& sharedAutomaton() {
    static const TypoAutomaton kInst;
    return kInst;
}

bool isNumeralPrefix(uint32_t cp) {
    switch (cp) {
        case 0x7B2C:  // 第
        case 0x4E00:  // 一
        case 0x4E8C:  // 二
        case 0x4E09:  // 三
        case 0x56DB:  // 四
        case 0x4E94:  // 五
        case 0x516D:  // 六
        case 0x4E03:  // 七
        case 0x516B:  // 八
        case 0x4E5D:  // 九
        case 0x5341:  // 十
        case 0x767E:  // 百
        case 0x5343:  // 千
        case 0x4E07:  // 万
        case 0x96F6:  // 零
        case 0x3007:  // 〇
        case 0x70B9:  // 点
        case 0x3001:  // 、
        case '.':
        case 0xFF0E:  // ．
            return true;
        default:
            return (cp >= '0' && cp <= '9');
    }
}

bool isGeneralClassifierForLiang(uint32_t cp) {
    switch (cp) {
        case 0x4E2A:  // 个
        case 0x540D:  // 名
        case 0x4F4D:  // 位
        case 0x9879:  // 项
        case 0x6761:  // 条
        case 0x4EFD:  // 份
        case 0x5BB6:  // 家
        case 0x79CD:  // 种
        case 0x6B21:  // 次
        case 0x6279:  // 批
        case 0x5957:  // 套
        case 0x7C7B:  // 类
            return true;
        default:
            return false;
    }
}

bool isApproxNumberChar(uint32_t cp) {
    if (cp >= '0' && cp <= '9') return true;
    if (cp == '.' || cp == '%' || cp == 0xFF05) return true;
    switch (cp) {
        case 0x4E00: case 0x4E8C: case 0x4E09: case 0x56DB: case 0x4E94:
        case 0x516D: case 0x4E03: case 0x516B: case 0x4E5D: case 0x5341:
        case 0x767E: case 0x5343: case 0x4E07: case 0x4ebf: case 0x96F6:
        case 0x4E24: case 0x51E0: case 0x591A: case 0x4F59: case 0x70B9:
            return true;
        default:
            return false;
    }
}

struct CandidateIssue {
    uint32_t startCp = 0;
    uint32_t endCp = 0;
    std::string original;
    std::string suggestion;
    std::string explanation;
    std::string severity;
};

}  // namespace

std::vector<Issue> R13ChineseTypo::check(const TextBlock& block,
                                         const std::vector<TextBlock>&) const {
    const unicode::TextIndex idx(block.textUtf8);
    const uint32_t n = idx.size();
    if (n < 2) return {};

    const auto& nodes = sharedAutomaton().nodes();
    const auto& pats = builtInPatterns();
    std::vector<CandidateIssue> cands;

    // 1) Aho-Corasick 词条与漏字模式扫描
    int state = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t ch = idx.at(i);
        auto it = nodes[state].next.find(ch);
        while (state != 0 && it == nodes[state].next.end()) {
            state = nodes[state].fail;
            it = nodes[state].next.find(ch);
        }
        state = (it != nodes[state].next.end()) ? it->second : 0;

        for (const AcHit& h : nodes[state].out) {
            if (h.cpLen > i + 1) continue;
            const uint32_t s = i + 1 - h.cpLen;
            const uint32_t e = i + 1;
            const PatternDef& pd = pats[h.patternIdx];
            const uint32_t nextCp = idx.at(e);

            if (pd.guard == GuardKind::RightStopOnly) {
                if (!isStopOrParticle(nextCp)) continue;
            } else if (pd.guard == GuardKind::RightNotExpected) {
                if (nextCp == pd.expectedRightCp ||
                    (pd.altRightCp1 != 0 && nextCp == pd.altRightCp1) ||
                    (pd.altRightCp2 != 0 && nextCp == pd.altRightCp2)) {
                    continue;
                }
            }

            cands.push_back(CandidateIssue{
                s, e, idx.slice(s, e), pd.right, pd.reason, pd.severity});
        }
    }

    // 2) 上下文句法规则扫描（“截止+数字时间”、“二+通用量词”、“大约…左右”约数赘余）
    for (uint32_t i = 0; i + 1 < n; ++i) {
        const uint32_t c0 = idx.at(i);
        const uint32_t c1 = idx.at(i + 1);

        // (2a) “截止”后直接跟阿拉伯数字年份/日期（如“截止2026年5月” → “截至”）
        if (c0 == 0x622A && c1 == 0x6B62 && i + 2 < n) {  // 截止
            const uint32_t c2 = idx.at(i + 2);
            if (c2 >= '0' && c2 <= '9') {
                cands.push_back(CandidateIssue{
                    i, i + 2, "截止", "截至",
                    "词义误用：“截止”后直接接具体时间点时应使用“截至”", "error"});
            }
        }

        // (2b) 数词“二”与通用个体量词搭配误用（如“二个方面/二名同志/二份材料” → “两个/两名/两份”）
        // 严格排除序数“第二个”及多位数“十二个、二十二个、一、二个”等合法形式。
        if (c0 == 0x4E8C && isGeneralClassifierForLiang(c1)) {
            const uint32_t prev = (i > 0) ? idx.at(i - 1) : UINT32_MAX;
            if (!isNumeralPrefix(prev)) {
                const std::string unitStr = idx.slice(i + 1, i + 2);
                cands.push_back(CandidateIssue{
                    i, i + 2, idx.slice(i, i + 2), "两" + unitStr,
                    "数词用法不规范：单独作数量定语修饰量词“" + unitStr + "”时宜用“两”而非“二”",
                    "warning"});
            }
        }

        // (2c) “大约 + 数量词 + 左右” 约数前后重复赘余（如“大约50人左右” → “大约50人”）
        if (c0 == 0x5927 && c1 == 0x7EA6 && i + 4 < n) {  // 大约
            uint32_t k = i + 2;
            uint32_t numCount = 0;
            while (k < n && numCount < 8 && isApproxNumberChar(idx.at(k))) {
                ++k;
                ++numCount;
            }
            if (numCount >= 1) {
                // 允许紧跟 0..2 个汉字单位（如“人”“万元”“个工作日”取短单位）后接“左右”
                uint32_t u = k;
                uint32_t unitCount = 0;
                while (u < n && unitCount < 3 && isHan(idx.at(u)) &&
                       !(u + 1 < n && idx.at(u) == 0x5DE6 && idx.at(u + 1) == 0x53F3)) {
                    ++u;
                    ++unitCount;
                }
                if (u + 1 < n && idx.at(u) == 0x5DE6 && idx.at(u + 1) == 0x53F3) {  // 左右
                    cands.push_back(CandidateIssue{
                        i, u + 2, idx.slice(i, u + 2), idx.slice(i, u),
                        "约数赘余：“大约”与“左右”均表概数，前后并用语义重复，建议删去“左右”",
                        "warning"});
                }
            }
        }
    }

    if (cands.empty()) return {};

    // 3) 区间去重与最长匹配优先（同起点取更长跨度，跳过已被覆盖的短子串）
    std::stable_sort(cands.begin(), cands.end(), [](const CandidateIssue& a, const CandidateIssue& b) {
        if (a.startCp != b.startCp) return a.startCp < b.startCp;
        return (a.endCp - a.startCp) > (b.endCp - b.startCp);
    });

    std::vector<Issue> out;
    uint32_t coveredUntil = 0;
    for (auto& c : cands) {
        if (c.startCp < coveredUntil) continue;
        coveredUntil = c.endCp;
        Issue iss;
        iss.category = "typo";
        iss.severity = c.severity;
        iss.anchor.blockId = block.id;
        iss.anchor.span = {c.startCp, c.endCp};
        iss.original = std::move(c.original);
        iss.suggestion = std::move(c.suggestion);
        iss.explanation = std::move(c.explanation);
        out.push_back(std::move(iss));
    }
    return out;
}

}  // namespace proofreader::rules
