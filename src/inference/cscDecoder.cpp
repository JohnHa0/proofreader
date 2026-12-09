#include "inference/cscDecoder.h"
#include "common/unicode.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace proofreader::inference {

namespace {
bool isStructuralParticle(uint32_t cp) {
    // 的、地、得、了、着、过：现代汉语最高频结构助词，误改代价高，须提高独立替换门限
    return cp == 0x7684 || cp == 0x5730 || cp == 0x5F97 ||
           cp == 0x4E86 || cp == 0x7740 || cp == 0x8FC7;
}
}  // namespace

ConfusionSet::ConfusionSet() {
    // 1) 核心同音字簇（按现代汉语标准拼音音节分组，同音节互通，精准覆盖输入法同音选词错误）
    static const char* kCoreSyllableClusters[] = {
        // A
        "阿啊腌锕", "哀挨埃唉哎癌皑蔼矮霭艾爱隘碍暧",
        "安氨庵谙鞍俺岸按案胺暗黯", "肮昂盎", "凹熬敖翱袄傲奥懊澳",
        // B
        "八巴叭扒芭疤捌笆拔跋把靶坝爸罢霸", "白百佰柏摆败拜稗",
        "班斑搬瘢般颁板版扮拌伴瓣半办绊", "邦帮梆榜膀绑棒傍谤磅镑",
        "包胞苞褒剥薄雹保堡饱宝抱报暴豹爆曝光", "杯悲碑卑背贝备倍狈被辈悖焙蓓",
        "奔锛本苯笨", "崩绷甭泵迸蹦", "逼鼻比鄙笔彼币必毕闭庇毖陛毙敝痹碧蔽弊壁璧避臂",
        "边编砭鞭扁匾便变遍辨辩辫", "标彪膘表婊鳔", "憋鳖别瘪",
        "宾彬斌滨濒摈鬓", "冰兵丙秉柄饼屏并病摒", "拨波玻剥钵脖菠播伯驳帛泊勃博搏箔膊薄簸",
        "补捕哺不布步怖部簿埠",
        // C / CH
        "擦拆钗差插叉茬茶查察搽槎岔刹诧姹", "猜才材财裁采彩睬踩菜蔡",
        "参餐残蚕惭惨灿掺搀禅馋缠蝉产铲阐颤", "仓沧苍舱藏操糙曹槽草",
        "册侧厕测策层蹭曾", "柴豺侪", "昌猖娼长肠尝常偿裳厂场敞畅倡唱",
        "抄钞超巢朝嘲潮吵炒车扯彻掣撤澈", "郴臣辰尘晨忱沉陈趁衬称撑成呈承诚城乘惩程澄橙逞骋秤",
        "吃痴嗤池驰迟持匙尺齿耻斥赤炽翅充冲忡舂憧崇宠抽瘳仇绸畴愁稠筹酬踌丑瞅臭",
        "出初除厨锄躇础储楚处搐触矗揣搋啜踹川穿传船椽喘串疮窗床闯创吹炊垂捶锤春椿纯唇淳醇蠢戳绰辍",
        "疵词祠茨瓷慈辞磁雌此次刺赐匆葱囱聪丛凑粗醋簇促蹿篡窜摧崔催脆萃瘁粹翠村皴存蹲寸搓磋撮挫措错",
        // D
        "搭达答瘩打大呆歹傣代带殆贷待怠袋戴逮丹担单眈耽胆旦但诞淡弹惮氮",
        "当挡党荡档刀叨导岛倒捣祷蹈到悼盗道稻", "得德的灯登蹬等邓凳瞪低堤滴狄迪敌涤笛嫡底抵地弟帝递第缔蒂",
        "掂颠巅典点碘电佃店垫惦奠殿靛叼雕凋刁掉吊钓调跌爹碟蝶迭谍叠丁叮盯钉顶鼎订定锭丢东冬董懂动冻栋洞兜抖陡斗豆逗痘督都毒读犊牍独堵赌睹妒杜肚度渡镀端短段断缎锻堆队对兑吨敦墩囤盾钝顿多哆夺踱朵躲剁堕舵惰跺",
        // E / F
        "讹俄娥峨鹅蛾额恶厄扼遏鄂饿恩而儿尔耳饵洱二贰发乏伐罚阀筏法砝帆番幡翻凡矾烦繁反返犯泛饭范贩方坊芳防妨房肪仿访纺放飞非啡菲肥匪诽吠废沸肺费分吩纷芬氛酚坟焚粉份奋忿愤粪丰风枫封疯峰烽锋蜂逢缝讽凤奉佛否夫肤孵敷弗伏扶拂服俘浮符幅福辐抚甫斧俯釜辅腐父讣付妇负附咐阜复赴副傅富赋缚腹覆",
        // G
        "该改概钙盖溉干甘杆肝柑竿尴秆赶敢感橄擀刚纲肛缸钢港杠皋高膏羔糕搞稿镐告哥歌搁戈鸽胳疙割革葛格阁隔个各给根跟更耕羹埂耿梗工弓公功攻供宫恭躬龚巩汞拱共贡勾沟苟狗垢构购够估沽孤姑辜箍古谷股骨蛊鼓固故顾雇刮瓜剐寡挂褂乖拐怪棺关官冠观管馆罐惯灌贯光广逛归圭龟规闺瑰轨诡癸鬼柜贵桂跪辊滚棍锅郭国果裹过",
        // H
        "哈骸海亥骇害氦酣憨含函涵韩寒罕喊汉汗旱悍捍焊憾翰撼瀚夯杭航毫豪嚎壕好号浩耗呵喝禾合何和河劾核盒荷涸阂颌壑褐赫鹤黑嘿痕很狠恨哼亨横衡轰哄烘虹鸿洪宏弘红喉侯猴吼后厚候乎呼忽狐弧胡壶斛糊蝴狐胡核户互护沪花华哗滑猾化划画话槐徊怀淮坏欢还环桓缓幻宦唤换涣患焕痪豢荒慌皇凰隍黄潢煌蝗簧恍晃谎灰恢挥辉徽回蛔悔卉汇会讳绘诲荟烩贿彗晦秽惠喙慧昏荤婚浑魂混豁活火伙或货获祸惑霍",
        // J
        "讥击饥圾机肌鸡迹姬积基绩缉畸箕稽激及吉级即极急疾集籍几己挤脊计记纪伎技际妓季剂济既继寄寂绩加夹佳迦枷家嘉荚颊甲钾假价驾架嫁稼奸尖坚歼间肩艰兼监笺缄煎拣俭柬茧捡减剪检趼睑碱简见件建饯剑荐贱健涧舰渐谏溅践鉴键箭江姜将浆僵疆讲奖桨匠降酱交郊娇浇骄胶椒焦蕉礁角侥狡绞饺矫脚铰搅剿缴叫轿较教窖酵阶皆接揭街节劫杰洁结捷睫竭姐解介戒芥届界疥诫借巾今斤金津矜筋襟仅紧锦谨尽劲近进晋浸烬禁觐京经茎荆惊晶睛粳兢精鲸井阱颈景儆警净径竞竟敬靖境痉镜迥炯窘纠究鸠赳九久灸玖韭酒旧臼咎疚厩救就舅居拘狙驹俱鞠局菊橘咀沮举矩句巨拒具炬俱剧惧据距锯聚捐鹃娟倦眷绢撅攫抉掘倔爵觉决诀绝均菌钧军君俊峻浚骏竣",
        // K / L
        "咖卡咯开揩凯慨楷刊勘堪坎砍看康慷糠扛亢抗炕考拷烤靠苛柯棵磕颗壳咳可渴克刻客课肯啃垦恳坑吭空孔恐控抠口扣寇枯哭窟苦库裤酷夸垮挎跨胯块筷宽款匡筐狂框矿眶旷况亏盔岿窥葵魁傀馈愧溃坤昆捆困括扩廓阔拉啦喇腊蜡辣来莱崃睐赖蓝婪栏拦篮澜兰岚览揽缆懒烂滥郎狼廊琅榔朗浪捞劳牢老佬姥涝烙酪勒雷累儡垒泪类擂棱冷愣厘梨狸离莉犁鹂黎篱礼李里哩理鲤力历厉立吏丽利励沥例隶俪栎粒笠俐栗连帘怜涟莲联廉镰敛脸练炼恋链良凉梁粮粱两亮谅辆量撩辽僚寥撩嘹缭燎了料列劣烈猎裂邻林临淋琳霖磷鳞凛吝赁拎玲凌铃陵羚绫零龄领岭令另溜刘流留琉硫馏榴瘤柳六龙笼聋隆垄拢陇楼娄搂篓漏陋芦卢颅庐炉掳卤虏鲁陆录赂鹿禄碌路戮驴吕铝侣旅履屡缕虑律率绿氯孪峦挛滦卵乱掠略抡轮伦沦纶论罗萝逻锣箩骡螺裸洛络骆落",
        // M / N
        "妈麻马玛码蚂骂吗嘛埋买迈麦卖脉蛮馒瞒满慢漫谩芒忙盲氓茫猫毛矛茅锚卯铆茂冒贸帽貌么没枚玫眉梅媒煤酶霉每美镁妹昧媚寐魅门闷们萌盟檬猛蒙锰孟梦眯弥迷谜醚糜靡米靡密泌觅秘密幂蜜眠绵棉免勉娩冕缅面苗描瞄秒渺藐妙庙灭蔑民抿皿敏悯闽明鸣冥铭螟命谬摸摹蘑模膜摩磨魔抹末沫陌莫寞漠墨默牟谋眸某母亩牡姆拇木目沐牧穆拿哪内那纳娜钠乃奶奈耐男南难囊挠脑恼闹淖呢馁嫩能妮泥尼拟你匿腻逆溺蔫拈年粘捻撵碾念娘酿鸟尿捏聂孽啮镊镍涅您柠狞凝宁拧泞牛扭钮纽农浓脓弄奴努怒女暖虐疟挪诺懦糯",
        // P / Q
        "趴啪爬帕怕琶拍排徘牌迫派湃潘攀盘磐判叛畔庞旁耪胖抛咆刨炮袍跑泡呸胚陪培赔裴佩配喷盆砰抨烹澎朋棚蓬硼鹏膨捧碰批纰坯披砒劈霹皮毗疲啤琵脾匹痞僻譬片偏篇骗漂飘瓢票撇瞥拼频贫品聘乒平评凭坪苹屏瓶萍坡泼颇婆迫魄粕剖扑铺仆匍菩葡蒲朴圃浦普谱曝七沏妻柒凄栖戚期欺漆齐祈其奇歧祈脐崎畦骑棋旗乞企岂启起气讫迄弃汽泣契砌器恰洽牵扦钎铅千迁签仟谦乾黔钱钳前潜遣浅谴欠芡茜堑歉枪呛腔羌墙蔷强抢悄锹敲跷乔侨桥瞧巧俏峭窍翘撬鞘切茄且怯窃钦侵亲秦琴禽勤擒寝沁青氢轻倾卿清情晴氰请庆罄磬穷穹琼秋丘邱球囚求泅酋趋区躯驱屈蛆崎渠取娶龋去趣圈颧权全泉拳痊醛诠犬劝券炔缺瘸却雀确鹊榷裙群",
        // R / S / SH
        "然燃冉染瓤壤攘嚷让饶扰绕惹热人仁壬忍刃认任纫妊扔仍日戎茸荣容溶蓉熔融冗柔揉蹂肉如茹儒孺蠕汝乳辱入褥软阮蕊锐瑞闰润若弱撒洒萨腮鳃塞赛三叁伞散桑嗓丧搔骚扫嫂瑟色涩森僧杀沙纱刹砂杀煞啥筛晒山删衫珊煽闪陕汕善膳擅赡伤商觞晌赏上尚捎梢烧稍勺芍韶少哨邵绍奢赊舌蛇舍设社射涉赦慑伸身深娠绅呻神审婶肾甚渗慎升生声牲胜甥绳省圣盛剩尸失师诗虱狮施湿十什石时识实拾蚀食史矢使始驶屎士氏世市示式事侍势视试饰室恃拭是柿适逝释嗜誓噬收手守首寿受授售兽瘦书殳抒叔枢殊梳淑疏舒输蔬熟赎暑黍署鼠蜀薯曙术戍束述树竖恕庶数漱刷耍衰摔甩帅拴栓双霜爽谁水税睡吮顺舜说烁朔硕嗽丝司私思斯嘶撕死巳四寺似饲肆松怂耸讼宋诵送颂搜艘擞嗽苏酥俗夙诉肃素速宿粟溯塑酸蒜算虽绥随髓岁祟遂碎隧穗孙损笋蓑梭唆缩所索锁琐",
        // T / W
        "他它她塌塔獭挞踏胎台抬苔太态汰坍摊贪瘫坛昙谈痰谭潭檀坦袒毯叹炭探碳汤唐堂棠塘搪膛糖倘淌躺烫趟涛绦掏滔逃桃陶淘萄讨套特疼腾誊梯剔踢锑提题蹄啼体替嚏惕屉天添田恬甜填腆舔挑条迢笤跳贴铁帖厅听烃廷亭庭停蜓霆挺艇通同彤桐铜童酮瞳统捅桶筒痛偷头投骰透凸秃突图徒涂途屠土吐兔湍团推颓腿退蜕褪吞屯臀托拖脱驼陀驮妥椭拓唾挖哇蛙洼娲瓦袜歪外弯湾丸完玩顽烷宛挽晚婉惋皖碗万腕汪亡王网往枉妄忘旺望危威微煨为韦围违唯惟维伟伪尾纬苇委萎卫未位味畏胃尉谓喂渭蔚慰魏温瘟文纹闻蚊吻紊稳问嗡翁瓮挝蜗涡窝我沃卧握斡巫呜钨乌污诬屋无毋芜吾吴梧五午伍坞武侮捂舞勿务戊物误悟雾",
        // X / Y / Z / ZH
        "夕汐西吸希昔析矽息牺悉惜烯硒晰犀稀溪锡熄熙膝嬉熹习席袭媳檄洗玺徙喜戏系细隙虾匣侠狎峡狭暇辖霞下吓夏厦仙先纤掀鲜闲弦贤咸涎舷衔嫌显险县现线限宪陷馅羡献腺乡相香厢湘箱襄镶详祥翔享响想向巷项象像橡削宵消霄逍萧硝销潇箫小晓孝肖哮效校笑啸些楔歇蝎协邪胁挟谐携鞋写泄泻卸屑械谢懈蟹心辛欣新忻薪馨芯锌衅兴星惺猩腥刑行形型醒杏姓幸性凶兄匈汹胸雄熊休修羞朽秀绣袖嗅墟戌需虚嘘须徐许蓄酗叙旭序恤絮婿绪续轩宣喧暄玄悬旋选癣绚眩靴薛穴学雪血勋熏寻巡旬驯询循训讯汛迅压押鸦鸭牙芽蚜崖涯衙哑雅亚讶焉咽阉烟淹盐严研蜒岩延言颜阎炎沿奄掩眼衍演艳堰燕厌砚雁唁彦焰宴谚验殃央鸯秧扬羊阳杨佯疡洋仰养氧痒样漾邀腰妖瑶摇尧遥窑谣姚咬舀药要耀椰噎爷耶也冶野业叶页掖夜液一壹医揖铱依伊衣颐夷遗移仪胰疑沂宜姨彝椅蚁倚已乙矣以艺抑易邑屹亿役臆逸肄疫亦裔意毅忆义益溢诣议谊译异翼翌绎茵荫因殷音阴姻吟银淫寅饮尹引隐印英樱婴鹰应缨莹萤营荧蝇迎赢盈影颖硬映哟拥佣臃痈庸雍踊蛹咏泳涌永恿勇用幽优悠忧尤由邮铀犹油游酉有友右佑釉诱又幼迂淤于盂榆虞愚舆余俞逾鱼愉渝渔隅予娱雨与屿禹宇语羽玉域芋郁吁遇喻峪御愈欲狱育誉浴寓裕预豫驭鸳渊冤元垣袁原援辕园员圆猿源缘远苑愿怨院曰约越跃钥岳粤月悦阅耘云郧匀陨允运蕴酝晕韵孕匝砸杂栽灾宰载再在咱攒暂赞赃脏葬遭糟凿早枣蚤澡藻灶皂造噪燥躁则择泽责贼怎增憎曾赠扎喳渣札轧铡眨栅榨咋乍炸诈摘斋宅窄债寨瞻毡詹粘沾盏斩辗崭展蘸栈占战站湛绽樟章彰漳张掌涨杖丈帐账仗胀瘴障招昭找沼赵照罩兆肇召遮折哲蛰辙者锗蔗这浙珍斟真甄砧臻贞针侦枕疹诊震振镇阵蒸挣睁征狰争怔整拯正政帧症郑证芝枝支吱蜘蛛知肢脂汁之织职直植殖执值侄址指止趾只旨纸志挚掷至致置帜峙制智秩稚质炙痔滞治窒中盅忠钟衷终种肿仲众舟周州洲诌粥轴肘帚咒皱宙昼骤朱诛株珠诸猪蛛竹烛逐主拄煮嘱瞩住助注贮驻柱祝著蛀筑铸抓爪拽专砖转撰赚篆桩庄装妆撞壮状椎锥追赘坠缀谆准捉拙卓桌琢茁酌啄着灼浊兹咨资姿滋淄孜紫仔籽滓子自渍字鬃棕踪宗综总纵邹走奏揍租足卒族祖诅阻组钻纂嘴醉最罪尊遵昨左佐柞做作坐座"
    };
    // 注：上方长串仅作字符覆盖基底参考不直接全串互通，下方按精确音节簇逐组建立 Core 级同音与高频近音关系！
    (void)kCoreSyllableClusters;

    // 精确音节级同音簇（Core 级：每个字符串内部严格同音或高频通用错别字簇）
    static const char* kExactHomophoneClusters[] = {
        "的地得德", "在再载", "已以矣", "己已巳", "作做坐座柞",
        "他她它踏塌塔", "那哪呐纳钠捺", "呢哩呐", "阿啊呵吖",
        "丈仗账帐胀障瘴杖", "张章彰璋樟漳涨掌",
        "理礼里李鲤哩俚", "力立利历厉励例粒丽隶俪栗沥俐",
        "先仙掀鲜纤", "现限线宪县献陷腺羡", "险显嫌贤弦舷咸闲衔",
        "感敢赶杆秆橄擀", "刚纲钢岗港杠肛缸", "干甘杆肝柑竿尴",
        "时识实食蚀拾石十什", "事是式势世市示视室士氏仕试饰拭誓逝嗜恃适释",
        "施师狮湿失诗尸", "迟持池驰弛匙", "尺齿耻斥赤炽翅",
        "到道倒导岛捣祷蹈悼盗稻", "刀叨导到",
        "与于予余俞逾鱼愉渝渔隅娱舆愚", "誉预域育郁裕狱浴欲愈御寓遇喻语雨宇羽禹玉",
        "因音茵姻殷阴", "应英鹰缨樱鹦映硬印影颖迎盈营蝇赢",
        "即既及急级极集籍吉疾", "计记纪技际继寄忌绩迹积激季剂济寂",
        "须需虚嘘墟", "署暑属蜀数黍曙", "制治致至置质秩帜炽滞智志挚",
        "形型刑行陉", "录陆碌赂鹿露路戮禄", "权全泉拳诠痊醛颧",
        "功攻工公供恭宫弓躬龚", "渡度镀踱妒杜肚", "决诀抉绝倔掘撅爵觉",
        "题提蹄啼醍", "洲州舟周诌粥轴", "圆员缘原源园援元垣袁辕猿冤渊",
        "查察茬茶搽槎叉插差", "采彩睬踩菜蔡", "练炼链恋敛脸连联廉镰帘怜莲",
        "振震赈镇阵帧", "贯灌惯冠罐观棺官关", "川穿传船椽串",
        "副符幅福伏服浮扶弗拂袱附付负赴富赋缚腹覆父辅腐抚斧釜",
        "成陈承城诚呈程乘惩澄橙称臣辰尘晨沉", "部步布簿怖埠不补捕哺",
        "义议意益异译毅忆艺抑溢谊肄亦易疫役亿邑", "尤犹由邮油游忧优幽悠诱佑右友有",
        "惟唯维违围伟伪苇纬委萎尾卫未位味畏胃谓慰魏", "戴带代待贷殆怠袋逮大呆歹",
        "竞竟境镜敬静净径劲痉胫靖精晶惊京经兢睛", "辨辩辫瓣遍便变边编砭鞭扁匾贬",
        "燥躁噪澡藻造皂灶遭糟早枣", "合和河何核盒禾荷涸阂褐赫鹤",
        "妨防坊芳肪访仿纺放方房", "竣峻骏俊郡菌均钧军君", "搏博薄膊勃驳泊箔波播拨剥",
        "暄喧宣轩渲炫眩悬玄选绚", "瑕暇霞辖狭匣侠峡下夏厦吓",
        "诵颂讼送宋松耸怂", "详祥翔降享响想向像象相项巷厢湘箱镶香乡",
        "倍备背辈碑悲杯狈焙被贝卑", "梁粱良凉量粮晾谅辆两亮僚辽寥撩燎料",
        "蓬篷捧碰朋鹏膨棚硼烹", "壁璧避臂弊敝币必碧庇毖泌毕闭陛毙痹蔽",
        "剑箭健建见件间渐践鉴键舰谏检捡俭碱减简艰兼监肩坚尖",
        "雀鹊确却缺榷炔", "新心辛薪欣馨芯忻锌信衅兴星腥惺",
        "清青轻情晴请倾氢卿顷庆罄磬", "生声升胜牲甥深身申伸审慎渗神甚肾",
        "民名明鸣铭冥茗溟命敏皿悯", "政正证症郑挣睁铮帧整征争怔蒸拯",
        "保报抱暴刨鲍爆豹堡褒包胞苞剥薄雹饱宝", "进近尽劲禁晋浸烬觐紧仅锦谨巾今斤金津筋襟",
        "汇会绘诲晦秽惠慧卉讳荟烩贿悔毁灰恢挥辉徽回", "筹畴踌稠绸酬愁仇丑瞅臭抽",
        "概慨溉钙改该盖", "犷旷框眶况矿匡筐狂旷扩括阔廓",
        "睐赖来莱", "昧寐魅妹美每媒梅眉煤霉枚玫没", "贸冒帽貌茂袤猫毛矛茅锚卯铆",
        "缅湎腼面棉绵眠免勉冕娩", "磐盘蟠判畔叛攀潘盼畔旁庞胖",
        "遵尊樽", "溯朔塑宿粟俗肃素速诉夙苏酥", "恣姿资咨滋籽紫字自渍兹孜淄子仔",
        "候侯喉猴瘊后厚吼", "纯醇淳蠢春椿唇", "阱井颈景警憬净境敬静镜竞竟",
        "灸炙久九酒韭咎旧救就舅纠究鸠", "笼拢聋珑咙龙隆垄陇楼搂篓漏陋",
        "曲屈趋驱躯区岖渠取娶趣去", "毋无勿巫诬屋吾梧吴五午伍武侮捂舞务物误悟雾",
        "奇其期欺戚漆凄栖崎骑棋旗祈企岂启起气弃汽契砌器泣迄",
        "轮伦沦抡论仑", "鸦雅哑亚讶押鸭芽涯衙牙压押",
        "缪谬谋眸牟某", "截接捷竭洁结劫杰睫阶皆揭街节姐解介戒届界借",
        "诡鬼轨癸晷跪柜贵桂归圭龟规闺瑰", "铤挺艇廷庭亭停婷霆听厅烃",
        "督都睹赌毒读独牍犊堵肚妒度渡", "销消霄宵逍硝削孝效校笑啸小晓肖啸",
        "沟勾苟狗垢构购够", "马吗嘛码玛骂妈麻抹", "流留榴琉硫馏瘤刘柳六陆",
        "办半伴拌绊扮班般搬斑板版瓣", "门们闷焖扪", "完玩顽丸湾弯碗晚挽万腕",
        "蛋但担诞弹淡氮旦当挡档党荡", "为喂位未味畏胃谓慰围违唯维伟伪委尾",
        "旅履缕屡吕侣铝律率绿虑驴", "拖托脱驼陀妥拓唾", "儿而尔耳饵二贰",
        "看刊堪勘坎砍侃", "他她它踏塌塔", "把爸罢霸拔跋靶", "去取趣趋区渠屈驱",
        "好号浩耗毫豪壕", "可克刻客课渴壳咳苛棵颗磕", "发法罚阀筏乏伐",
        "发化话画划华滑", "交教较轿叫觉脚角缴剿骄浇胶焦蕉",
        "用佣拥庸永泳涌勇踊优忧悠由邮油游有友右佑诱",
        "高搞稿镐告膏羔糕", "大打达答搭塔", "家加佳嘉假价架驾嫁稼夹颊甲钾",
        "话化划画花华滑哗", "说硕朔烁数恕述树束术署熟属暑",
        "定订顶盯钉锭鼎", "分份纷芬氛坟焚粉奋愤粪", "重中忠钟终种肿仲众",
        "主住注驻柱祝著筑铸助贮嘱煮属", "全权泉拳痊诠犬劝券",
        "同童铜桐彤瞳统桶筒痛通", "长常偿尝肠场厂畅倡唱昌猖",
        "经精京惊晶睛兢径净敬静境镜竞竟劲近进禁晋浸尽紧仅锦谨",
        "平评凭坪苹屏瓶萍乒聘品贫频拼"
    };
    for (const char* cl : kExactHomophoneClusters) {
        addClusterUtf8(cl, ConfusionTier::Core);
    }

    // 2) 高频平翘舌 / 前后鼻音 / 形近字对（Core 级定向互通，专治拼音模糊音与高频形似错字）
    static const char* kHighFreqNearPairs[] = {
        "感刚", "现先", "持迟", "事时", "间件", "应因", "挡蛋", "办半", "他她", "做作",
        "法治", "法制", "报到", "报道", "考察", "考查", "启用", "起用", "沟通", "勾通",
        "权利", "权力", "反映", "反应", "截至", "截止", "必须", "必需", "制定", "制订",
        "检查", "检察", "界限", "界线", "度过", "渡过", "肤浅", "浮浅", "抚养", "扶养",
        "盈利", "营利", "终止", "中止", "窜改", "篡改", "树立", "竖立", "退化", "蜕化",
        "收集", "搜集", "熟悉", "熟习", "题纲", "提纲", "松驰", "松弛", "寒喧", "寒暄",
        "暇疵", "瑕疵", "布署", "部署", "烦燥", "烦躁", "幅射", "辐射", "震撼", "震憾",
        "凑合", "凑和", "妨碍", "防碍", "脉搏", "脉博", "松弛", "松驰", "峻工", "竣工",
        "喝彩", "喝采", "精粹", "精萃", "荟萃", "烩萃", "青睐", "青昧", "冒然", "贸然",
        "缅怀", "湎怀", "磐石", "盘石", "追溯", "追朔", "装帧", "装祯", "针砭", "针贬",
        "绸缪", "绸谬", "诡计", "鬼计", "铤而", "挺而", "磬竹", "罄竹", "呕心", "沤心",
        "决择", "抉择", "汇集", "惠及", "公事", "公示", "实拖", "实施", "放便", "方便",
        "流酒", "流量", "酒量", "己已", "已以", "末未", "戌戍戊", "辩辨辫瓣", "燥躁噪澡",
        "蓝篮兰拦栏", "幕暮慕募墓", "赔陪培倍", "博搏膊薄", "籍藉", "赢嬴羸", "炙灸"
    };
    for (const char* cl : kHighFreqNearPairs) {
        addClusterUtf8(cl, ConfusionTier::Core);
    }
}

void ConfusionSet::addClusterUtf8(const std::string& charsUtf8, ConfusionTier tier) {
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
            if (cps[i] == cps[j]) continue;
            auto& cur = dst[cps[j]];
            if (static_cast<uint8_t>(tier) > static_cast<uint8_t>(cur)) cur = tier;
        }
    }
}

void ConfusionSet::addDirectedPair(uint32_t wrongCp, uint32_t rightCp, ConfusionTier tier) {
    if (wrongCp != rightCp && wrongCp >= 0x4E00 && wrongCp <= 0x9FFF &&
        rightCp >= 0x4E00 && rightCp <= 0x9FFF) {
        auto& cur = table_[wrongCp][rightCp];
        if (static_cast<uint8_t>(tier) > static_cast<uint8_t>(cur)) cur = tier;
    }
}

bool ConfusionSet::loadExtraFile(const std::string& path) {
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray raw = f.readAll();
    if (raw.isEmpty()) return false;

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
                    const auto candidates = it.value().toString().toStdString();
                    const unicode::TextIndex ti(candidates);
                    for (uint32_t k = 0; k < ti.size(); ++k)
                        addDirectedPair(srcCp, ti.at(k), ConfusionTier::Extended);
                } else if (it.value().isArray()) {
                    for (const QJsonValue& v : it.value().toArray()) {
                        const std::string s = v.toString().toStdString();
                        if (unicode::countCodePoints(s) == 1)
                            addDirectedPair(srcCp, unicode::codePointAt(s, 0), ConfusionTier::Extended);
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
                addDirectedPair(srcCp, ti.at(k), ConfusionTier::Extended);
            }
        } else {
            addClusterUtf8(line, ConfusionTier::Extended);
        }
    }
    return true;
}

ConfusionTier ConfusionSet::tierOf(uint32_t origCp, uint32_t candCp) const {
    if (origCp == candCp) return ConfusionTier::None;
    const auto it = table_.find(origCp);
    if (it == table_.end()) return ConfusionTier::None;
    const auto cit = it->second.find(candCp);
    return (cit == it->second.end()) ? ConfusionTier::None : cit->second;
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

    const bool strictGuard = (cfg.accuracyProfile == "precision_guard");
    const bool recallExplore = (cfg.accuracyProfile == "recall_explore");
    const double effMinConf = strictGuard ? std::max(cfg.minConfidence, 0.89)
                            : recallExplore ? std::max(0.76, cfg.minConfidence - 0.06)
                            : cfg.minConfidence;
    const double effRatio = strictGuard ? std::max(cfg.minProbRatio, 38.0)
                          : recallExplore ? std::max(14.0, cfg.minProbRatio * 0.65)
                          : cfg.minProbRatio;

    struct PosAnalysis {
        bool valid = false;
        uint32_t origCp = 0;
        double origProb = 1.0;
        int64_t bestCoreId = -1;
        double bestCoreProb = 0.0;
        int64_t bestAnyConfId = -1;
        double bestAnyConfProb = 0.0;
        ConfusionTier bestAnyTier = ConfusionTier::None;
        int64_t top1Id = -1;
        double top1Prob = 0.0;
    };

    std::vector<PosAnalysis> posStats(nTok);
    const double scanFloorProb = cfg.allowContextRescue ? 0.38 : std::min(0.45, effMinConf * 0.55);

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

        double sumExp = 0.0;
        for (size_t v = 0; v < vocabSize; ++v) {
            sumExp += std::exp(static_cast<double>(row[v] - maxLogit));
        }
        if (sumExp <= 0.0) continue;

        PosAnalysis pa;
        pa.valid = true;
        pa.origCp = unicode::codePointAt(tok.surface, 0);
        pa.origProb = std::exp(static_cast<double>(row[tok.id] - maxLogit)) / sumExp;
        pa.top1Id = bestId;
        pa.top1Prob = std::exp(static_cast<double>(row[bestId] - maxLogit)) / sumExp;

        if (pa.origProb < 0.35) {
            const double minCandLogit = maxLogit + std::log(sumExp * scanFloorProb);
            float bestCoreL = -1e30f;
            float bestAnyL = -1e30f;
            for (size_t v = 0; v < vocabSize; ++v) {
                if (row[v] < minCandLogit || static_cast<int64_t>(v) == tok.id) continue;
                if (!tokenizer.isSingleHanTokenId(static_cast<int64_t>(v))) continue;
                const std::string candStr = tokenizer.idToToken(static_cast<int64_t>(v));
                const uint32_t candCp = unicode::codePointAt(candStr, 0);
                const ConfusionTier tier = confusion.tierOf(pa.origCp, candCp);
                if (tier == ConfusionTier::None) continue;
                if (row[v] > bestAnyL) {
                    bestAnyL = row[v];
                    pa.bestAnyConfId = static_cast<int64_t>(v);
                    pa.bestAnyTier = tier;
                }
                if (tier == ConfusionTier::Core && row[v] > bestCoreL) {
                    bestCoreL = row[v];
                    pa.bestCoreId = static_cast<int64_t>(v);
                }
            }
            if (pa.bestCoreId >= 0) {
                pa.bestCoreProb = std::exp(static_cast<double>(bestCoreL - maxLogit)) / sumExp;
            }
            if (pa.bestAnyConfId >= 0) {
                pa.bestAnyConfProb = std::exp(static_cast<double>(bestAnyL - maxLogit)) / sumExp;
            }
        }
        posStats[pos] = pa;
    }

    std::vector<bool> consumed(nTok, false);
    const std::string resolvedModelId = modelId.empty() ? "onnx-csc" : modelId;
    const std::string resolvedVer = modelVersion.empty() ? "1.0.0" : modelVersion;

    // 第一趟：相邻双字词联动聚合解码（如“持刀→迟到”“事件→时间”整词合并，防止单字阈值拆碎双字词）
    for (size_t pos = 1; pos + 2 < nTok; ++pos) {
        if (consumed[pos] || consumed[pos + 1]) continue;
        const auto& a = posStats[pos];
        const auto& b = posStats[pos + 1];
        if (!a.valid || !b.valid) continue;
        const auto& tokA = encoded.tokens[pos];
        const auto& tokB = encoded.tokens[pos + 1];
        if (tokA.endCp != tokB.startCp) continue;
        if (isStructuralParticle(a.origCp) || isStructuralParticle(b.origCp)) continue;

        const int64_t candA = (a.bestCoreId >= 0 && a.bestCoreProb >= a.bestAnyConfProb * 0.85) ? a.bestCoreId : a.bestAnyConfId;
        const double probA = (candA == a.bestCoreId && candA >= 0) ? a.bestCoreProb : a.bestAnyConfProb;
        const ConfusionTier tierA = (candA == a.bestCoreId && candA >= 0) ? ConfusionTier::Core : a.bestAnyTier;

        const int64_t candB = (b.bestCoreId >= 0 && b.bestCoreProb >= b.bestAnyConfProb * 0.85) ? b.bestCoreId : b.bestAnyConfId;
        const double probB = (candB == b.bestCoreId && candB >= 0) ? b.bestCoreProb : b.bestAnyConfProb;
        const ConfusionTier tierB = (candB == b.bestCoreId && candB >= 0) ? ConfusionTier::Core : b.bestAnyTier;

        if (candA < 0 || candB < 0) continue;
        if (tierA == ConfusionTier::None || tierB == ConfusionTier::None) continue;
        if (tierA != ConfusionTier::Core && tierB != ConfusionTier::Core) continue;
        if (a.origProb >= 0.24 || b.origProb >= 0.24) continue;

        const double maxP = std::max(probA, probB);
        const double minP = std::min(probA, probB);
        const double geomP = std::sqrt(probA * probB);
        const double jointRatio = (probA * probB) / std::max(a.origProb * b.origProb, 1e-12);

        const bool strongPair = (geomP >= effMinConf * 0.92 && minP >= 0.68 && jointRatio >= effRatio * effRatio * 0.5);
        const bool rescuePair = cfg.allowContextRescue &&
                                (maxP >= 0.72 && minP >= 0.46 && geomP >= 0.62 && jointRatio >= 120.0);
        if (!strongPair && !rescuePair) continue;

        const std::string sugA = tokenizer.idToToken(candA);
        const std::string sugB = tokenizer.idToToken(candB);
        const std::string origPair = tokA.surface + tokB.surface;
        const std::string sugPair = sugA + sugB;
        if (sugA.empty() || sugB.empty() || origPair == sugPair) continue;

        Issue iss;
        iss.category = "typo";
        iss.severity = (geomP >= 0.93) ? "error" : "warning";
        iss.fixKind = FixKind::Replace;
        iss.anchor.blockId = blockId;
        iss.anchor.span = {tokA.startCp, tokB.endCp};
        iss.original = origPair;
        iss.suggestion = sugPair;
        char buf[224];
        std::snprintf(buf, sizeof(buf),
                      "轻量模型检出疑似双字别词“%s”→“%s”（联合置信度 %.1f%%）",
                      origPair.c_str(), sugPair.c_str(), geomP * 100.0);
        iss.explanation = buf;
        iss.sourceKind = "model";
        iss.sourceId = resolvedModelId;
        iss.sourceVersion = resolvedVer;
        char evBuf[160];
        std::snprintf(evBuf, sizeof(evBuf),
                      "local-csc-pair (%s); csc_prob=%.4f; tier=core%s",
                      resolvedModelId.c_str(), geomP,
                      (!strongPair && rescuePair) ? "; needs_mlm_confirm=1" : "");
        iss.evidence = evBuf;
        iss.safeToOfferApply = false;
        iss.id = iss.sourceId + "#" + blockId + "#" + std::to_string(tokA.startCp);
        out.push_back(std::move(iss));
        consumed[pos] = true;
        consumed[pos + 1] = true;
    }

    // 第二趟：单字分级约束解码
    for (size_t pos = 1; pos + 1 < nTok; ++pos) {
        if (consumed[pos]) continue;
        const auto& pa = posStats[pos];
        if (!pa.valid) continue;
        const EncodedToken& tok = encoded.tokens[pos];

        const bool isParticle = isStructuralParticle(pa.origCp);
        const double maxKeep = cfg.allowContextRescue ? std::max(cfg.maxOrigKeepProb, 0.20) : cfg.maxOrigKeepProb;
        if (pa.origProb >= maxKeep) continue;

        int64_t chosenId = -1;
        double chosenProb = 0.0;
        ConfusionTier chosenTier = ConfusionTier::None;
        bool needsMlmConfirm = false;

        // 优先考察 Core 核心音形候选
        if (pa.bestCoreId >= 0) {
            const double reqConf = isParticle ? std::max(effMinConf, 0.86) : effMinConf;
            const double reqRatio = isParticle ? std::max(effRatio, 30.0) : effRatio;
            const double ratio = pa.bestCoreProb / std::max(pa.origProb, 1e-9);
            if (pa.origProb < cfg.maxOrigKeepProb && pa.bestCoreProb >= reqConf && ratio >= reqRatio) {
                chosenId = pa.bestCoreId;
                chosenProb = pa.bestCoreProb;
                chosenTier = ConfusionTier::Core;
                if (isParticle && cfg.allowContextRescue && pa.bestCoreProb < 0.94) {
                    needsMlmConfirm = true;
                }
            } else if (cfg.allowContextRescue &&
                       pa.bestCoreProb >= (isParticle ? 0.76 : (strictGuard ? 0.70 : 0.60)) &&
                       ratio >= (isParticle ? 14.0 : 7.0)) {
                chosenId = pa.bestCoreId;
                chosenProb = pa.bestCoreProb;
                chosenTier = ConfusionTier::Core;
                needsMlmConfirm = true;
            }
        }

        // 次考察 Extended 外部统计混淆对（有 Context-MLM 时交双向复核把关，无 Context-MLM 时适度收紧）
        if (chosenId < 0 && pa.bestAnyConfId >= 0 && pa.bestAnyTier == ConfusionTier::Extended) {
            const double extConf = cfg.allowContextRescue
                                       ? effMinConf
                                       : std::min(0.96, effMinConf + (strictGuard ? 0.05 : 0.03));
            const double extRatio = cfg.allowContextRescue ? effRatio : (effRatio * 1.4);
            const double ratio = pa.bestAnyConfProb / std::max(pa.origProb, 1e-9);
            if (pa.origProb < cfg.maxOrigKeepProb && pa.bestAnyConfProb >= extConf && ratio >= extRatio) {
                chosenId = pa.bestAnyConfId;
                chosenProb = pa.bestAnyConfProb;
                chosenTier = ConfusionTier::Extended;
                if (cfg.allowContextRescue && pa.bestAnyConfProb < 0.94) {
                    needsMlmConfirm = true;
                }
            }
        }

        // 消融模式（显式关闭混淆集约束时）
        if (chosenId < 0 && !cfg.requireConfusionSet &&
            pa.top1Id != tok.id && tokenizer.isSingleHanTokenId(pa.top1Id)) {
            if (pa.origProb < cfg.maxOrigKeepProb &&
                pa.top1Prob >= effMinConf &&
                pa.top1Prob / std::max(pa.origProb, 1e-9) >= effRatio) {
                chosenId = pa.top1Id;
                chosenProb = pa.top1Prob;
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
        char buf[200];
        std::snprintf(buf, sizeof(buf),
                      "轻量模型检出疑似别字“%s”→“%s”（置信度 %.1f%%，原字概率 %.2f%%）",
                      tok.surface.c_str(), sugUtf8.c_str(),
                      chosenProb * 100.0, pa.origProb * 100.0);
        iss.explanation = buf;
        iss.sourceKind = "model";
        iss.sourceId = resolvedModelId;
        iss.sourceVersion = resolvedVer;
        char evBuf[160];
        std::snprintf(evBuf, sizeof(evBuf),
                      "local-csc-model (%s); csc_prob=%.4f; tier=%s%s",
                      resolvedModelId.c_str(), chosenProb,
                      chosenTier == ConfusionTier::Core ? "core"
                          : (chosenTier == ConfusionTier::Extended ? "ext" : "free"),
                      needsMlmConfirm ? "; needs_mlm_confirm=1" : "");
        iss.evidence = evBuf;
        iss.safeToOfferApply = false;
        iss.id = iss.sourceId + "#" + blockId + "#" + std::to_string(tok.startCp);
        out.push_back(std::move(iss));
    }

    std::stable_sort(out.begin(), out.end(), [](const Issue& x, const Issue& y) {
        return x.anchor.span.startCp < y.anchor.span.startCp;
    });
    return out;
}

}  // namespace proofreader::inference
