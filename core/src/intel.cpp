// intel.cpp — 情报系统：评估的生成、采信、核实、证伪，以及 Ultra、双面间谍、SOE。
//
// 设计要点（对应玩家该有的情绪）：
//   迷茫：同一件事会有互相矛盾的评估，你必须选一个相信。
//   焦虑：评估有期限，是真的却没采信会错失窗口。
//   决策：采信要花小时，核实也要花小时——而你一天只有那么多小时。
//   后果：按假情报下训令，战区会吃亏；信任错了来源，以后还会被骗。
#include "sim.hpp"

#include <cmath>
#include <cstdio>

namespace dh {

namespace {

// 主题表：每个主题有两种互斥的断言，采信任何一种都会改变战区准备度。
// truth_bias 是"历史上"的先验：真相以这个概率是 A。玩家不该能背历史背出答案，
// 所以每次开局都会重新掷一次。
struct Topic {
    const char* id;
    const char* question;
    const char* from, *to;          // 生效日期窗口
    double truth_bias;              // 真相是 A 的概率
    const char* claim_a;
    const char* claim_b;
    const char* act_a;              // 采信 A 的效果（无论真假）
    const char* act_b;
    const char* false_a;            // A 是假的时候额外付出的代价
    const char* false_b;
    const char* missed_a;           // A 是真的却没采信：错失
    const char* missed_b;
    const char* verdict_true_a, *verdict_true_b;
    const char* verdict_false_a, *verdict_false_b;
    const char* outcome;                 // 到了揭晓日，写给玩家看的历史结局
};

const Topic TOPICS[] = {
    {
        "sealion", "德国会不会渡海进攻英国？", "1940-05-20", "1940-11-30", 0.18,
        "德国正在英吉利海峡沿岸集结船队，渡海在即。",
        "德国没有足够的船队和制空权，半年内不会渡海。",
        "war.theater.home.readiness += 0.12\nwar.theater.home.morale += 0.04\nwar.theater.mediterranean.readiness -= 0.05\ndiary.add \"按情报加强了本土防御：德国要渡海。\"",
        "war.theater.mediterranean.readiness += 0.08\nwar.theater.home.readiness -= 0.03\ndiary.add \"按情报把重心转向地中海：德国不会渡海。\"",
        "war.theater.home.morale -= 0.06\nstat.political_capital -= 3\ntoast \"情报错了：德军根本没有渡海的船队。本土的防御白白加厚，别的战区却薄了。\"\ndiary.add \"海狮行动的情报是错的。\"",
        "war.theater.mediterranean.morale -= 0.06\nstat.political_capital -= 3\ntoast \"情报错了：德军正在海峡沿岸集结船队，而地中海被抽空了。\"\ndiary.add \"海狮行动的情报是错的。\"",
        "war.theater.home.readiness -= 0.06\ntoast \"你错过的情报是真的：德军确实在集结船队。\"\ndiary.add \"有人提醒过德国要渡海，我没有听。\"",
        "war.theater.mediterranean.readiness -= 0.05\ntoast \"你错过的情报是真的：德国当时确实没有渡海能力。\"\ndiary.add \"有人提醒过德国不会渡海，我没有听。\"",
        "核实结果：德军确实在集结船队。海峡沿岸的船台上每天都有新船下水。",
        "核实结果：德军确实没有渡海能力。海峡里只有渔船。",
        "核实结果：船队是德军摆出来的假象——他们在等别处的战争结束。",
        "核实结果：德军当时确实在集结船队，只是后来被英国皇家空军炸散了。",
        "海狮行动没有发生：希特勒在九月把船队调走了。",
    },
    {
        "barbarossa", "德国会不会进攻苏联？", "1941-03-01", "1941-07-31", 0.82,
        "德军主力正在东调，半年内会进攻苏联。",
        "德国仍在准备对英作战，东线只是防御。",
        "war.theater.mediterranean.readiness += 0.10\nwar.theater.middle_east.readiness += 0.05\ndiary.add \"按情报把兵力压向地中海：德国要打苏联。\"",
        "war.theater.home.readiness += 0.06\nwar.theater.mediterranean.readiness -= 0.04\ndiary.add \"按情报加强了本土：德国还要打我们。\"",
        "war.theater.mediterranean.morale -= 0.06\nstat.political_capital -= 3\ntoast \"情报错了：德军没有东调，地中海的兵力被抽走后顶不住。\"\ndiary.add \"巴巴罗萨的情报是错的。\"",
        "war.theater.home.morale -= 0.05\nstat.political_capital -= 3\ntoast \"情报错了：德军主力已经东调，而本土还在等一场不会来的进攻。\"\ndiary.add \"巴巴罗萨的情报是错的。\"",
        "war.theater.mediterranean.readiness -= 0.06\ntoast \"你错过的情报是真的：德军正在东调。\"\ndiary.add \"有人提醒过德国要打苏联，我没有听。\"",
        "war.theater.home.readiness -= 0.05\ntoast \"你错过的情报是真的：德军当时确实还在准备对英作战。\"\ndiary.add \"有人提醒过德国还要打我们，我没有听。\"",
        "核实结果：东线德军已经进入出发阵地。铁路运兵列车一列接一列。",
        "核实结果：东线德军确实没有进攻准备，坦克还停在仓库里。",
        "核实结果：德军没有东调——那些列车运的是弹药，坦克一辆也没有。",
        "核实结果：德军主力确实已经东调，英国可以趁虚经营地中海。",
        "六月二十二日，德国进攻苏联。",
    },
    {
        "rommel", "隆美尔的补给线撑不撑得住？", "1942-01-01", "1942-11-30", 0.72,
        "补给线拉得太长，隆美尔撑不过秋天。",
        "德国正在补油料，隆美尔还能再打半年。",
        "war.theater.middle_east.readiness += 0.10\ndiary.add \"按情报准备在北非进攻：隆美尔的补给撑不住。\"",
        "war.theater.middle_east.readiness -= 0.05\nwar.theater.home.readiness += 0.04\ndiary.add \"按情报在北非取守势：隆美尔还能打。\"",
        "war.theater.middle_east.morale -= 0.08\nstat.political_capital -= 3\ntoast \"情报错了：德国人把油料补上了，我们在北非的进攻撞上了补给充足的两个装甲师。\"\ndiary.add \"北非补给的情报是错的。\"",
        "war.theater.middle_east.morale -= 0.05\nstat.political_capital -= 2\ntoast \"情报错了：隆美尔的油罐车早就空了，我们却在他最弱的时候按兵不动。\"\ndiary.add \"北非补给的情报是错的。\"",
        "war.theater.middle_east.readiness -= 0.05\ntoast \"你错过的情报是真的：隆美尔的补给线当时确实快断了。\"\ndiary.add \"有人提醒过隆美尔撑不住，我没有听。\"",
        "war.theater.middle_east.readiness -= 0.04\ntoast \"你错过的情报是真的：德国当时确实在给隆美尔补油。\"\ndiary.add \"有人提醒过隆美尔还能打，我没有听。\"",
        "核实结果：的黎波里的油库见底了，德军的运输船一艘也没到。",
        "核实结果：德国人确实在给隆美尔补油，运输船队刚过西西里。",
        "核实结果：德军的油料补给并没有断——他们在用缴获的英国油罐车。",
        "核实结果：隆美尔的补给线确实拉得太长，运输船被英国潜艇打掉了一半。",
        "隆美尔的补给线断了：阿拉曼之后，他再没有补上过油料。",
    },
    {
        "uboats", "U 艇主力会不会转向大西洋中部？", "1941-01-01", "1943-12-31", 0.5,
        "U 艇主力将离开英国近海，转向大西洋中部打商船。",
        "U 艇仍会留在英国近海，袭击海峡船队。",
        "war.theater.atlantic.readiness += 0.06\nwar.escorts += 10\ndiary.add \"按情报把护航舰调去大西洋中部。\"",
        "war.theater.atlantic.readiness += 0.03\ndiary.add \"按情报把护航舰留在近海。\"",
        "war.tonnage -= 0.6\nstat.political_capital -= 2\ntoast \"情报错了：U 艇还在近海，商船队白白挨打。\"\ndiary.add \"U 艇去向的情报是错的。\"",
        "war.tonnage -= 0.5\nstat.political_capital -= 2\ntoast \"情报错了：U 艇已经去了大西洋中部，近海的护航舰无事可做。\"\ndiary.add \"U 艇去向的情报是错的。\"",
        "war.tonnage -= 0.4\ntoast \"你错过的情报是真的：U 艇当时确实转向了大西洋中部。\"\ndiary.add \"有人提醒过 U 艇要转向，我没有听。\"",
        "war.tonnage -= 0.3\ntoast \"你错过的情报是真的：U 艇当时确实还留在近海。\"\ndiary.add \"有人提醒过 U 艇还在近海，我没有听。\"",
        "核实结果：U 艇确实在向大西洋中部转移，侦察机拍到了它们的补给船。",
        "核实结果：U 艇确实还留在英国近海，海峡里的潜望镜比上个月多。",
        "核实结果：U 艇没有转移——那些潜望镜是德国人故意露出来的。",
        "核实结果：U 艇确实已经转向大西洋中部，近海干净得出奇。",
        "U 艇在大西洋中部的狼群战术被护航体系破解了。",
    },
    {
        "japan", "日本会南进还是北进？", "1941-06-01", "1941-12-31", 0.84,
        "日本将南进，与英美开战。",
        "日本会北进，配合德国进攻苏联。",
        "war.theater.far_east.readiness += 0.10\ndiary.add \"按情报加强了远东：日本人要南进。\"",
        "war.theater.far_east.readiness -= 0.05\nwar.theater.russia.readiness += 0.03\ndiary.add \"按情报把远东的兵力抽走：日本人要打苏联。\"",
        "war.theater.far_east.morale -= 0.08\nstat.political_capital -= 3\ntoast \"情报错了：日本人没有南进，远东的兵力白调了。\"\ndiary.add \"日本去向的情报是错的。\"",
        "war.theater.far_east.morale -= 0.10\nstat.political_capital -= 4\ntoast \"情报错了：日本人南进了，而远东是空的。\"\ndiary.add \"日本去向的情报是错的。\"",
        "war.theater.far_east.readiness -= 0.06\ntoast \"你错过的情报是真的：日本人确实在准备南进。\"\ndiary.add \"有人提醒过日本要南进，我没有听。\"",
        "war.theater.far_east.readiness -= 0.04\ntoast \"你错过的情报是真的：日本人当时确实在准备北进。\"\ndiary.add \"有人提醒过日本要北进，我没有听。\"",
        "核实结果：日本的运兵船正在南下，目的地是法属印度支那。",
        "核实结果：日本的关东军确实在集结，方向是北。",
        "核实结果：那些南下的船队是空的——日本人在等德国人在莫斯科的消息。",
        "核实结果：关东军的集结是例行演习，日本人的船队其实在往南走。",
        "十二月七日，日本偷袭珍珠港，随后南进。",
    },
    {
        "vweapon", "德国的秘密武器是什么？", "1943-06-01", "1944-07-31", 0.8,
        "佩内明德正在造远程火箭，目标是伦敦。",
        "德国的秘密武器是喷气式飞机，火箭只是障眼法。",
        "war.theater.home.readiness += 0.08\ndiary.add \"按情报加强了本土防空：德国在造火箭。\"",
        "war.theater.home.readiness -= 0.03\ndiary.add \"按情报把防空重心放在喷气机上。\"",
        "war.theater.home.morale -= 0.07\nstat.political_capital -= 3\ntoast \"情报错了：佩内明德造的不是火箭，我们的防空阵地白修了。\"\ndiary.add \"德国秘密武器的情报是错的。\"",
        "war.theater.home.morale -= 0.08\nstat.political_capital -= 3\ntoast \"情报错了：火箭已经上了发射台，而我们的高炮对着喷气机。\"\ndiary.add \"德国秘密武器的情报是错的。\"",
        "war.theater.home.readiness -= 0.05\ntoast \"你错过的情报是真的：佩内明德确实在造火箭。\"\ndiary.add \"有人提醒过德国在造火箭，我没有听。\"",
        "war.theater.home.readiness -= 0.03\ntoast \"你错过的情报是真的：德国当时确实在集中力量造喷气机。\"\ndiary.add \"有人提醒过德国在造喷气机，我没有听。\"",
        "核实结果：佩内明德的试验场上有火箭在试射，射程够得到伦敦。",
        "核实结果：德国人的喷气机已经试飞成功，工厂在加班。",
        "核实结果：佩内明德造的是靶弹——真正的东西还没开始造。",
        "核实结果：德国人的重心确实在喷气机上，火箭只是副产品。",
        "一九四四年六月起，V-1 与 V-2 落在伦敦。",
    },
    {
        "italy", "意大利还会跟着德国打多久？", "1942-06-01", "1943-10-31", 0.78,
        "意大利士气崩溃，半年内会求和。",
        "意大利还会跟着德国打下去。",
        "war.theater.mediterranean.readiness += 0.08\ndiary.add \"按情报准备在意大利登陆：意大利人要倒了。\"",
        "war.theater.mediterranean.readiness -= 0.04\ndiary.add \"按情报在地中海取守势：意大利人还会打。\"",
        "war.theater.mediterranean.morale -= 0.06\nstat.political_capital -= 3\ntoast \"情报错了：意大利人没有倒，我们的登陆准备被抽走了。\"\ndiary.add \"意大利去向的情报是错的。\"",
        "war.theater.mediterranean.morale -= 0.07\nstat.political_capital -= 3\ntoast \"情报错了：意大利人早就在等我们上岸，我们却按兵不动。\"\ndiary.add \"意大利去向的情报是错的。\"",
        "war.theater.mediterranean.readiness -= 0.05\ntoast \"你错过的情报是真的：意大利当时确实已经在求和。\"\ndiary.add \"有人提醒过意大利要倒，我没有听。\"",
        "war.theater.mediterranean.readiness -= 0.03\ntoast \"你错过的情报是真的：意大利当时确实还要打。\"\ndiary.add \"有人提醒过意大利不会倒，我没有听。\"",
        "核实结果：意大利的外交官已经在里斯本接触英国人了。",
        "核实结果：意大利的部队还在北非作战，没有求和的迹象。",
        "核实结果：那些接触是德国人安排的试探，求和的诚意一点也没有。",
        "核实结果：意大利人确实还在打，只是没人愿意告诉他们为谁打。",
        "一九四三年九月，意大利停战。",
    },
    {
        "spain", "西班牙会不会参战？", "1940-06-01", "1941-12-31", 0.82,
        "西班牙会保持中立，佛朗哥不会出兵。",
        "西班牙准备参战，德军会借道直布罗陀。",
        "war.theater.mediterranean.readiness += 0.07\nwar.theater.home.readiness += 0.03\ndiary.add \"按情报把地中海的兵力抽回一部分：西班牙不会参战。\"",
        "war.theater.mediterranean.readiness += 0.10\nwar.theater.home.readiness -= 0.04\ndiary.add \"按情报加强了直布罗陀：西班牙要参战。\"",
        "war.theater.mediterranean.morale -= 0.06\nstat.political_capital -= 2\ntoast \"情报错了：西班牙人已经在边境集结，直布罗陀的守军却刚被抽走。\"\ndiary.add \"西班牙的情报是错的。\"",
        "war.theater.home.morale -= 0.05\nstat.political_capital -= 2\ntoast \"情报错了：西班牙始终没有参战，我们为一场不会来的进攻占了直布罗陀。\"\ndiary.add \"西班牙的情报是错的。\"",
        "war.theater.mediterranean.readiness -= 0.05\ntoast \"你错过的情报是真的：西班牙当时确实在准备参战。\"\ndiary.add \"有人提醒过西班牙要参战，我没有听。\"",
        "war.theater.home.readiness -= 0.04\ntoast \"你错过的情报是真的：西班牙当时确实保持中立。\"\ndiary.add \"有人提醒过西班牙不会参战，我没有听。\"",
        "核实结果：马德里的电台里全是德军顾问的呼号，西班牙军队正在换装。",
        "核实结果：佛朗哥把德军顾问请出了参谋部，西班牙军队按兵不动。",
        "核实结果：那些集结是佛朗哥做给德国人看的——他图的是粮食和石油，战争他不想沾。",
        "核实结果：西班牙确实在准备参战，只是希特勒没答应给他直布罗陀。",
        "西班牙始终没有参战。",
    },
    {
        "vichy", "维希法国会倒向哪一边？", "1940-09-01", "1942-12-31", 0.7,
        "维希法国会在北非倒向盟国。",
        "维希法国会跟着德国抵抗到底。",
        "war.theater.mediterranean.readiness += 0.08\nwar.theater.middle_east.readiness += 0.04\ndiary.add \"按情报准备在北非与维希军队合作。\"",
        "war.theater.mediterranean.readiness += 0.05\ndiary.add \"按情报准备在北非强攻维希军队。\"",
        "war.theater.mediterranean.morale -= 0.07\nstat.political_capital -= 3\ntoast \"情报错了：维希的舰队向我们的运输船开火了。\"\ndiary.add \"维希的情报是错的。\"",
        "war.theater.mediterranean.morale -= 0.05\nstat.political_capital -= 2\ntoast \"情报错了：维希的军官早就在等我们上岸，我们却把他们当敌人打。\"\ndiary.add \"维希的情报是错的。\"",
        "war.theater.mediterranean.readiness -= 0.05\ntoast \"你错过的情报是真的：维希当时确实在等我们。\"\ndiary.add \"有人提醒过维希会倒戈，我没有听。\"",
        "war.theater.mediterranean.readiness -= 0.04\ntoast \"你错过的情报是真的：维希当时确实还要打。\"\ndiary.add \"有人提醒过维希不会倒戈，我没有听。\"",
        "核实结果：阿尔及尔的法国军官已经在偷偷收听伦敦的广播。",
        "核实结果：维希的军官在酒会上祝希特勒健康，舰队还在土伦。",
        "核实结果：那些示好是给德国人看的——维希在等谁赢。",
        "核实结果：维希确实没有倒戈的意思，他们在等德国人打赢。",
        "一九四二年十一月，达尔朗在北非转向盟军。",
    },
    {
        "turkey", "土耳其会不会加入盟国？", "1941-01-01", "1943-12-31", 0.55,
        "土耳其会加入盟国，开放海峡。",
        "土耳其会保持中立，两边不得罪。",
        "war.theater.middle_east.readiness += 0.08\nwar.theater.balkans.readiness += 0.05\ndiary.add \"按情报把兵力往土耳其方向靠：土耳其人要参战。\"",
        "war.theater.middle_east.readiness -= 0.03\nwar.theater.home.readiness += 0.04\ndiary.add \"按情报不指望土耳其：他们会中立。\"",
        "war.theater.middle_east.morale -= 0.06\nstat.political_capital -= 2\ntoast \"情报错了：土耳其人收了我们的坦克，却按兵不动。\"\ndiary.add \"土耳其的情报是错的。\"",
        "war.theater.home.morale -= 0.04\nstat.political_capital -= 2\ntoast \"情报错了：土耳其人早就签了盟国协议，我们却在别处浪费了兵力。\"\ndiary.add \"土耳其的情报是错的。\"",
        "war.theater.middle_east.readiness -= 0.05\ntoast \"你错过的情报是真的：土耳其当时确实准备参战。\"\ndiary.add \"有人提醒过土耳其要参战，我没有听。\"",
        "war.theater.home.readiness -= 0.03\ntoast \"你错过的情报是真的：土耳其当时确实保持中立。\"\ndiary.add \"有人提醒过土耳其会中立，我没有听。\"",
        "核实结果：安卡拉的英国军事代表团已经拿到了海峡的通行权。",
        "核实结果：土耳其的报纸同时刊登英德两国的贺电。",
        "核实结果：土耳其人参战的条件是战后立刻得到海峡——他们要的是价码。",
        "核实结果：土耳其确实保持中立，他们在等斯大林格勒的消息。",
        "土耳其在一九四五年二月才对德宣战。",
    },
    {
        "ardennes", "德军会在哪里反扑？", "1944-10-01", "1945-02-28", 0.84,
        "德军将在阿登发动反扑。",
        "德军会在阿尔萨斯发动反扑。",
        "war.theater.france.readiness += 0.10\ndiary.add \"按情报加强了阿登的防御。\"",
        "war.theater.france.readiness -= 0.04\ndiary.add \"按情报把重心放在阿尔萨斯。\"",
        "war.theater.france.morale -= 0.08\nstat.political_capital -= 3\ntoast \"情报错了：德军没有走阿登，我们的防线修错了地方。\"\ndiary.add \"阿登的情报是错的。\"",
        "war.theater.france.morale -= 0.10\nstat.political_capital -= 4\ntoast \"情报错了：德军从阿登冲了出来，而我们的主力在阿尔萨斯。\"\ndiary.add \"阿登的情报是错的。\"",
        "war.theater.france.readiness -= 0.06\ntoast \"你错过的情报是真的：德军确实在阿登集结。\"\ndiary.add \"有人提醒过阿登，我没有听。\"",
        "war.theater.france.readiness -= 0.04\ntoast \"你错过的情报是真的：德军当时确实在阿尔萨斯。\"\ndiary.add \"有人提醒过阿尔萨斯，我没有听。\"",
        "核实结果：阿登的雪地里停满了德军坦克，发动机一直没熄火。",
        "核实结果：阿尔萨斯的德军确实在增兵。",
        "核实结果：阿登的坦克是假的——那是用木头和帆布搭的。",
        "核实结果：阿尔萨斯的增兵是真的，但德军主力在阿登。",
        "十二月十六日，德军从阿登冲了出来。",
    },
};

const int N_TOPICS = (int)(sizeof(TOPICS) / sizeof(TOPICS[0]));

const Topic* topic_by_id(const std::string& id) {
    for (int i = 0; i < N_TOPICS; ++i)
        if (id == TOPICS[i].id) return &TOPICS[i];
    return nullptr;
}

// 从一段后果里找出它落在哪个战区、写了哪句日记（余波要挂在战区上，给地图看）。
std::string effect_theater(const std::string& effect) {
    const size_t at = effect.find("war.theater.");
    if (at == std::string::npos) return "";
    const size_t start = at + 12;
    const size_t dot = effect.find('.', start);
    return effect.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
}

std::string effect_diary(const std::string& effect) {
    const size_t at = effect.find("diary.add \"");
    if (at == std::string::npos) return "";
    const size_t start = at + 11;
    const size_t end = effect.find('"', start);
    return effect.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

}  // namespace

IntelSource* Intel::source(const std::string& id) {
    for (auto& s : sources)
        if (s.id == id) return &s;
    return nullptr;
}
const IntelSource* Intel::source(const std::string& id) const {
    for (auto& s : sources)
        if (s.id == id) return &s;
    return nullptr;
}
Assessment* Intel::find(const std::string& id) {
    for (auto& a : assessments)
        if (a.id == id) return &a;
    return nullptr;
}

// 自检：把每个主题的六段后果逐行试跑一遍，确认 DSL 路径都能落地。
// （历史上这些行曾经整片静默失效——路径写错，apply_effect 返回 false 被吞掉，
//   玩家只看到一段文字，战区数值一动不动。lint 与测试都跑这个。）
int Sim::intel_selfcheck(std::vector<std::string>* bad) {
    World t = w;
    int n = 0;
    for (int i = 0; i < N_TOPICS; ++i) {
        const Topic& tp = TOPICS[i];
        const char* blocks[] = {tp.act_a, tp.act_b, tp.false_a, tp.false_b, tp.missed_a, tp.missed_b};
        for (const char* b : blocks)
            for (auto& line : split(b, '\n')) {
                std::string l = trim(line);
                if (l.empty()) continue;
                std::string e;
                if (!Narrative::apply_effect(t, l, &e)) {
                    ++n;
                    if (bad) bad->push_back(std::string(tp.id) + " → " + l + "（" + e + "）");
                }
            }
    }
    return n;
}

void Sim::intel_init() {
    Intel& in = w.intel;
    if (!in.sources.empty()) return;
    in.sources = {
        {"ultra", "布莱切利园（Ultra）", "sigint", "破译德军密码。极准，但用得越多越容易暴露。", 0.88, 0.6, 0.6, true},
        {"recon", "航空侦察与照片判读", "recon", "看得多，但只能看见已经发生的事。", 0.68, 0.5, 0.5, true},
        {"jic", "联合情报委员会", "assessment", "综合各家之言。稳，但常常两头下注。", 0.62, 0.5, 0.5, true},
        {"mi6", "军情六处（孟席斯）", "humint", "中立国与敌占区的人脉。消息灵通，也容易被人喂假情报。", 0.58, 0.45, 0.4, true},
        {"diplo", "外交部电报", "diplo", "外交官听来的风声。慢，但通常有来处。", 0.55, 0.5, 0.4, true},
        {"pow", "战俘口供", "humint", "战俘说的未必是假话，但也未必是他知道的全部。", 0.45, 0.35, 0.3, true},
    };
    in.ultra_enabled = true;
    in.ultra_leak = 0.1;
    in.soe_funding = 0.3;
    in.double_agents = 0;
}

// 每天一次：生成评估、过期、结算双面间谍与 SOE、Ultra 恢复
void Sim::change_ultra_leak(double amount) {
    auto& intel = w.intel;
    intel.ultra_leak = clampd(intel.ultra_leak + amount, 0, 1);
    if (intel.ultra_leak < 1 || intel.ultra_down_days > 0) return;
    intel.ultra_down_days = 90;
    intel.ultra_leak = 0.3;
    const std::string text = "德军察觉密码被破译，换了新的转子。布莱切利园要瞎三个月。";
    w.toast(text);
    w.diary_add(text);
    w.phase_fact("intel", text);
    for (auto& front : w.war.theaters)
        if (!front.foreign) front.readiness = clampd(front.readiness + 0.03, 0, 1);
}

void Sim::intel_mark(const std::string& effect, bool good, const std::string& topic) {
    const std::string theater = effect_theater(effect);
    if (theater.empty()) return;
    IntelMark m;
    m.theater = theater;
    m.topic = topic;
    m.good = good;
    m.until = w.day + 12;
    m.note = effect_diary(effect);
    if (m.note.empty()) m.note = good ? "情报的余利还在。" : "情报的亏空还没补上。";
    for (auto& x : w.intel.marks)
        if (x.topic == topic) { x = m; return; }
    w.intel.marks.push_back(m);
}

// 调试 / 冒烟用：按主题塞一份待判评估，字段与正常生成的完全一致（truth 可指定）。
bool Sim::intel_seed(const std::string& topic, bool truth, double confidence, std::string* err) {
    const Topic* t = topic_by_id(topic);
    if (!t) { if (err) *err = "没有这个情报主题"; return false; }
    Assessment a;
    a.id = "asm_dbg_" + std::to_string(++w.intel.seq);
    a.topic = t->id;
    a.question = t->question;
    a.claim = t->claim_a;
    a.source = "mi6";
    a.source_name = "军情六处（孟席斯）";
    a.confidence = confidence;
    a.day = w.day;
    a.expires = w.day + 5;
    a.truth = truth;
    a.state = "pending";
    a.if_true = t->act_a;
    a.if_false = t->false_a;
    a.if_missed = t->missed_a;
    w.intel.assessments.push_back(a);
    w.intel.topic_truth[a.topic] = truth;
    w.bump();
    return true;
}

// 情报操作现在不能做的原因（空串 = 可以）。核实要等处里开门，经费要等财政部，间谍案要等二十委员会。
std::string Sim::intel_action_reason(const std::string& key) const {
    static const std::map<std::string, std::pair<const char*, int>> kNeed = {
        {"verify", {"核实", 2}}, {"act", {"下训令", 1}}, {"doubt", {"压下", 1}},
        {"fund", {"追加经费", 1}}, {"spy", {"处置间谍", 1}}, {"ultra", {"切换密码破译", 1}},
    };
    const auto it = kNeed.find(key);
    if (it == kNeed.end()) return "未知的处理方式: " + key;
    if (const std::string off = window_block(w, key, it->second.first); !off.empty()) return off;
    if (key == "verify" && w.stat("political_capital") < 2) return "核实要花 2 点政权资本";
    if (key == "fund" && w.stat("political_capital") < 3) return "追加经费要花 3 点政权资本";
    if (key == "spy" && w.intel.spies_caught <= w.intel.spies_executed + w.intel.spies_held + w.intel.double_agents)
        return "手里没有待处理的间谍";
    if (key == "ultra" && w.intel.ultra_down_days > 0) return "布莱切利园现在读不通德军的密码";
    if (w.hours_left < it->second.second) return "这一段剩余时间不足（要 " + std::to_string(it->second.second) + " 小时）";
    return {};
}

void Sim::intel_daily() {
    Intel& in = w.intel;
    if (in.sources.empty()) intel_init();

    // ---- 情报的余波：采信对了的战区还在受益，采信错了或错过的战区还在还账 ----
    for (size_t i = 0; i < in.marks.size();) {
        IntelMark& m = in.marks[i];
        if (w.day > m.until) { in.marks.erase(in.marks.begin() + i); continue; }
        if (Theater* t = w.war.theater(m.theater)) {
            if (m.good) {
                t->readiness = clampd(t->readiness + 0.0015, 0, 1);
                t->morale = clampd(t->morale + 0.001, 0, 1);
            } else {
                t->readiness = clampd(t->readiness - 0.001, 0, 1);
                t->morale = clampd(t->morale - 0.002, 0, 1);
            }
        }
        ++i;
    }

    // ---- Ultra 失效倒计时 ----
    if (in.ultra_down_days > 0) {
        if (--in.ultra_down_days == 0) {
            w.toast("布莱切利园重新读通了德军的密码。");
            w.diary_add("布莱切利园重新读通了德军的密码。");
        }
    }
    // 泄露风险自然回落（不用 Ultra 的日子它在下降）
    if (!in.ultra_enabled || in.ultra_down_days > 0) in.ultra_leak = std::max(0.0, in.ultra_leak - 0.01);

    // ---- 过期：没处理的评估到期限自动作废；是真的却没采信 = 错失 ----
    for (size_t i = 0; i < in.assessments.size();) {
        Assessment& a = in.assessments[i];
        // 核实过但没下训令的，同样有期限：知道了却不用，等于没用
        if ((a.state == "pending" || a.state == "verified") && w.day > a.expires) {
            bool was_verified = (a.state == "verified");
            a.state = "expired";
            if (a.truth) w.set_flag("intel_missed_" + a.topic);   // 是真的，你没听
            if (a.truth) {
                in.missed++;
                std::string e2;
                for (auto& line : split(a.if_missed, '\n'))
                    if (!Narrative::apply_effect(w, trim(line), &e2)) {}
                intel_mark(a.if_missed, false, a.topic);
                a.verdict = was_verified
                    ? "你核实过它是真的，却没有下训令：窗口关上了。"
                    : "过期了才查出是真的：这份情报你没有采信。";
                if (was_verified) w.mind.day_loss += 0.5;
            } else {
                a.verdict = was_verified
                    ? "过期了才查出是假的：核实是对的，只是没来得及用它。"
                    : "过期了才查出是假的：没有采信是对的。";
            }
            // 存疑但没核实：来源信任小幅下降（你没信它）
            IntelSource* s = in.source(a.source);
            if (s) s->trust = clampd(s->trust - 0.02, 0, 1);
            ++i;
        } else if ((a.state == "expired" || a.state == "acted" || a.state == "doubted") && w.day > a.expires + 12) {
            in.assessments.erase(in.assessments.begin() + i);   // 终态放一阵子就归档（面板只留最近的处理记录）
        } else {
            ++i;
        }
    }

    // ---- 揭晓：主题到了历史上见分晓的那天，告诉玩家他当时信对了没有 ----
    for (int i = 0; i < N_TOPICS; ++i) {
        const Topic& t = TOPICS[i];
        if (w.day != parse_date(t.to)) continue;
        if (w.flag(std::string("intel_settled_") + t.id)) continue;
        w.set_flag(std::string("intel_settled_") + t.id);
        // 玩家在这个主题上做过什么：看留痕（评估会归档，flag 不会）；旧存档再扫一遍评估
        bool acted_true = w.flag(std::string("intel_true_") + t.id);
        bool acted_false = w.flag(std::string("intel_false_") + t.id);
        bool missed_true = w.flag(std::string("intel_missed_") + t.id);
        bool verified = w.flag(std::string("intel_verified_") + t.id);
        bool touched = w.flag(std::string("intel_acted_") + t.id) || verified || missed_true
                       || w.flag(std::string("intel_doubted_") + t.id) || in.topic_asked[t.id] > 0;
        for (auto& a : in.assessments) {
            if (a.topic != t.id) continue;
            touched = true;
            if (a.state == "verified") verified = true;
            if (a.state == "acted") (a.truth ? acted_true : acted_false) = true;
            if (a.state == "expired" && a.truth) missed_true = true;
        }
        std::string line = t.outcome;
        if (acted_true) line += " 你当时采信的那份情报是对的。";
        else if (acted_false) line += " 你当时采信的那份情报是错的。";
        else if (missed_true) line += " 有人提醒过你，你没有听。";
        else if (verified) line += " 你核实过，心里有数。";
        else if (!touched) line += " 没有人给你递过这份情报。";
        w.diary_add(line);
        w.toast(line);
        if (acted_true) { w.add_stat("national_will", 1.5); w.mind.day_positive += 4; }
        else if (acted_false) { w.mind.day_loss += 1.0; }
        else if (missed_true) { w.mind.day_loss += 0.8; }
    }

    // ---- 生成：每 3 天最多一份，且当前主题里没有待处理的 ----
    if (w.day - in.last_gen_day >= 2) {
        bool has_pending = false;
        for (auto& a : in.assessments)
            if (a.state == "pending") has_pending = true;
        if (!has_pending) {
            std::vector<const Topic*> live;
            for (int i = 0; i < N_TOPICS; ++i) {
                const Topic& t = TOPICS[i];
                if (w.day < parse_date(t.from) || w.day > parse_date(t.to)) continue;
                if (in.topic_asked[t.id] >= 10) continue;   // 同一件事问十次就够了
                live.push_back(&t);
            }
            if (!live.empty()) {
                const Topic* t = live[(int)w.rng.uniform() * (int)live.size()];
                if (t) {
                    in.last_gen_day = w.day;
                    in.topic_asked[t->id]++;
                    // 真相：第一次问到时掷骰子（先验 + 一点随机）
                    bool truth_is_a;
                    auto it = in.topic_truth.find(t->id);
                    if (it == in.topic_truth.end()) {
                        truth_is_a = w.rng.uniform() < t->truth_bias;
                        in.topic_truth[t->id] = truth_is_a;
                    } else {
                        truth_is_a = it->second;
                    }
                    // 来源：按投入加权挑一个
                    const IntelSource* pick = nullptr;
                    double total = 0;
                    // 停用或已失效的 Ultra 不会递评估（否则会一边"关着"一边泄密）
                    auto usable = [&](const IntelSource& s) {
                        if (!s.enabled) return false;
                        if (s.id == "ultra" && (!in.ultra_enabled || in.ultra_down_days > 0)) return false;
                        return true;
                    };
                    for (auto& s : in.sources)
                        if (usable(s)) total += 0.3 + s.funding + 0.4 * s.trust;   // 经费足、你又信得过的来源递得更勤
                    double r = w.rng.uniform() * total;
                    for (auto& s : in.sources) {
                        if (!usable(s)) continue;
                        r -= 0.3 + s.funding + 0.4 * s.trust;
                        if (r <= 0) { pick = &s; break; }
                    }
                    if (!pick) {
                        for (auto& s : in.sources)
                            if (usable(s)) { pick = &s; break; }
                    }
                    if (!pick) return;   // 一个可用来源都没有：不生成
                    // 断言为真的概率 = 来源可靠度（Ultra 开着且没失效时加成）
                    double rel = pick->reliability;
                    if (in.ultra_enabled && in.ultra_down_days == 0) rel += 0.08;
                    // 破译与密码分析的水平：炸弹机、巨人机这些课题做成了会抬高它（科研 → 情报）
                    rel += 0.10 * clampd((w.stat("ultra") - 20.0) / 60.0, -0.5, 1.0);
                    // 经费足的情报处更准（资本 → 情报）
                    rel += 0.12 * (pick->funding - 0.5);
                    if (pick->id == "ultra" && (!in.ultra_enabled || in.ultra_down_days > 0)) rel = 0.4;
                    bool claim_is_a = w.rng.uniform() < rel ? truth_is_a : !truth_is_a;
                    Assessment a;
                    in.seq++;
                    a.id = "asm_" + std::to_string(in.seq);
                    a.topic = t->id;
                    a.question = t->question;
                    a.claim = claim_is_a ? t->claim_a : t->claim_b;
                    a.source = pick->id;
                    a.source_name = pick->name;
                    a.truth = (claim_is_a == truth_is_a);
                    a.confidence = clampd(rel * (0.75 + 0.5 * w.rng.uniform()), 0.2, 0.95);
                    a.day = w.day;
                    a.expires = w.day + 6;
                    a.state = "pending";
                    a.if_true = claim_is_a ? t->act_a : t->act_b;
                    // 采信但为假：代价是"你信的那一方的代价"
                    a.if_false = claim_is_a ? t->false_a : t->false_b;
                    a.if_missed = claim_is_a ? t->missed_a : t->missed_b;
                    in.assessments.push_back(a);
                    // 用 Ultra 递一次情报，泄露风险上升（停用或已失效时不泄密）
                    if (in.ultra_enabled && in.ultra_down_days == 0) change_ultra_leak(0.06);
                    w.toast("新情报：" + std::string(t->question));
                    w.bump();
                }
            }
        }
    }

    // ---- 双面间谍：每个月有机会喂一次假情报，偶尔被识破 ----
    if (in.double_agents > 0 && w.day % 30 == 15) {
        for (int i = 0; i < in.double_agents; ++i) {
            if (w.rng.uniform() < 0.25) {
                // 成功：德军某战区准备度下降
                for (auto& th : w.war.theaters)
                    if (!th.foreign && w.rng.uniform() < 0.35) th.readiness = clampd(th.readiness - 0.015, 0, 1);
            } else if (w.rng.uniform() < 0.04) {
                in.double_agents--;
                in.double_agents_lost++;
                w.toast("一名双面间谍被德军识破。");
                w.diary_add("一名双面间谍被德军识破。");
                break;
            }
        }
    }

    // ---- SOE：每月一次破坏行动，经费越多效果越大 ----
    if (w.day % 30 == 20 && in.soe_funding > 0.05) {
        double eff = in.soe_funding * (0.5 + w.rng.uniform());
        bool any = false;
        for (auto& th : w.war.theaters) {
            if (th.foreign || th.id == "home" || th.id == "atlantic") continue;
            if (w.rng.uniform() < 0.4 + in.soe_funding * 0.5) {
                th.readiness = clampd(th.readiness - 0.02 * eff * 2, 0, 1);
                th.morale = clampd(th.morale - 0.01 * eff * 2, 0, 1);
                any = true;
            }
        }
        if (any && w.rng.uniform() < 0.5) {
            w.toast("特别行动处在敌占区炸了一条铁路。");
            w.diary_add("特别行动处在敌占区炸了一条铁路。");
        }
    }
}

// 玩家对一份评估的处理：act（采信并下训令）/ doubt（存疑）/ verify（花小时核实）
bool Sim::intel_decide(const std::string& id, const std::string& action, std::string* err) {
    Intel& in = w.intel;
    Assessment* a = in.find(id);
    if (!a) { if (err) *err = "没有这份评估"; return false; }
    // 核实之后还可以采信（或放弃）；已经采信/压下/过期的不能再动
    if (action == "act") {
        if (a->state != "pending" && a->state != "verified") { if (err) *err = "这份评估已经处理过了"; return false; }
    } else if (a->state != "pending") {
        if (err) *err = "这份评估已经处理过了";
        return false;
    }
    if (const std::string reason = intel_action_reason(action); !reason.empty()) { if (err) *err = reason; return false; }
    if (action == "verify") {
        if (!spend_hours(2, err)) return false;
        w.add_stat("political_capital", -2);
        // 核实本身也可能出错（15%）
        const double accuracy = std::min(1.0, 0.85 * (!a->truth && w.mind.is_low() ? 1.25 : 1.0));
        bool shown = w.rng.uniform() < accuracy ? a->truth : !a->truth;
        a->state = "verified";
        w.set_flag("intel_verified_" + a->topic);   // 剧本场景会引用：你核实过这件事
        w.mind.hubris = clampd(w.mind.hubris - 0.012, 0, 1);   // 你先去核对了：没那么确信自己
        const Topic* t = topic_by_id(a->topic);
        if (t) {
            bool claim_is_a = (a->claim == t->claim_a);
            if (shown) a->verdict = claim_is_a ? t->verdict_true_a : t->verdict_true_b;
            else a->verdict = claim_is_a ? t->verdict_false_a : t->verdict_false_b;
        }
        if (a->verdict.empty()) a->verdict = shown ? "核实结果：这份情报是真的。" : "核实结果：这份情报是假的。";
        w.toast(a->verdict);
        w.diary_add(a->verdict);
        // 核实之后来源信任按结果调整（按"核实看到的"调整——玩家也被骗）
        IntelSource* s = in.source(a->source);
        if (s) s->trust = clampd(s->trust + (shown ? 0.06 : -0.08), 0, 1);
        w.bump();
        return true;
    }
    if (action == "doubt") {
        if (!spend_hours(1, err)) return false;
        a->state = "doubted";
        w.set_flag("intel_doubted_" + a->topic);
        w.mind.hubris = clampd(w.mind.hubris - 0.006, 0, 1);
        w.toast("这份情报先压下：等别的来源印证。");
        w.diary_add("一份情报我压下了：等别的来源印证。");
        w.bump();
        return true;
    }
    if (action == "act") {
        if (!spend_hours(1, err)) return false;
        a->state = "acted";
        // 留痕给剧本场景：这份情报你采信了，后来是对是错
        w.set_flag("intel_acted_" + a->topic);
        w.set_flag(a->truth ? "intel_true_" + a->topic : "intel_false_" + a->topic);
        std::string e2;
        const std::string& eff = a->truth ? a->if_true : a->if_false;
        for (auto& line : split(eff, '\n'))
            if (!Narrative::apply_effect(w, trim(line), &e2)) {}
        intel_mark(eff, a->truth, a->topic);   // 余波挂在战区上：地图上看得见
        if (a->truth) {
            in.correct_acted++;
            a->verdict = "按这份情报下了训令。";
            w.mind.hubris = clampd(w.mind.hubris + 0.03, 0, 1);   // 赌对了：更相信自己
            w.mind.day_positive += 2;
        } else {
            in.wrong_acted++;
            a->verdict = "按这份情报下了训令——事后证明是假的。";
            w.mind.hubris = clampd(w.mind.hubris - 0.06, 0, 1);    // 赌错了：收敛一点
            w.mind.day_loss += 1.0;
            IntelSource* s = in.source(a->source);
            if (s) s->trust = clampd(s->trust - 0.1, 0, 1);
        }
        w.bump();
        return true;
    }
    if (err) *err = "未知的处理方式: " + action;
    return false;
}

// Ultra 开关：关掉就少用密码破译（泄露风险下降），但所有情报都更不可靠
bool Sim::intel_set_ultra(bool on, std::string* err) {
    Intel& in = w.intel;
    if (in.ultra_down_days > 0) { if (err) *err = "布莱切利园现在读不通德军的密码"; return false; }
    if (in.ultra_enabled == on) return true;
    if (const std::string reason = intel_action_reason("ultra"); !reason.empty()) { if (err) *err = reason; return false; }
    if (!spend_hours(1, err)) return false;
    in.ultra_enabled = on;
    w.toast(on ? "重新启用 Ultra：情报会更准，但泄露风险会涨。" : "停用 Ultra：密码破译先收起来，情报会变糙。");
    w.diary_add(on ? "重新启用了 Ultra。" : "停用了 Ultra。");
    w.bump();
    return true;
}

// 追加经费：soe / mi6 / bletchley
bool Sim::intel_fund(const std::string& target, std::string* err) {
    Intel& in = w.intel;
    if (const std::string reason = intel_action_reason("fund"); !reason.empty()) { if (err) *err = reason; return false; }
    if (target != "soe" && !in.source(target)) { if (err) *err = "没有这个情报来源"; return false; }
    if (!spend_hours(1, err)) return false;
    w.add_stat("political_capital", -3);
    if (target == "soe") {
        in.soe_funding = clampd(in.soe_funding + 0.15, 0, 1);
        w.toast("给特别行动处追加了经费。");
        w.diary_add("给特别行动处追加了经费。");
    } else {
        IntelSource* s = in.source(target);
        s->funding = clampd(s->funding + 0.15, 0, 1);
        w.toast("给" + s->name + "追加了经费。");
        w.diary_add("给" + s->name + "追加了经费。");
    }
    w.bump();
    return true;
}

// 抓住德国间谍：处决 / 关押 / 策反成双面间谍
bool Sim::intel_spy(const std::string& action, std::string* err) {
    Intel& in = w.intel;
    if (const std::string reason = intel_action_reason("spy"); !reason.empty()) { if (err) *err = reason; return false; }
    if (action != "execute" && action != "hold" && action != "turn") { if (err) *err = "未知处置: " + action; return false; }
    if (action == "turn") {
        if (in.double_agents >= 12) { if (err) *err = "二十委员会手里的双面间谍已经够多了：再多就管不住"; return false; }
        if (w.stat("political_capital") < 2) { if (err) *err = "策反要花 2 点政权资本"; return false; }
    }
    if (!spend_hours(1, err)) return false;
    if (action == "execute") {
        in.spies_executed++;
        w.toast("间谍被处决。德国人知道这条线断了。");
        w.diary_add("一名德国间谍被处决。");
    } else if (action == "hold") {
        in.spies_held++;
        w.toast("间谍关进了监狱。");
        w.diary_add("一名德国间谍关进了监狱。");
    } else {
        w.add_stat("political_capital", -2);
        in.double_agents++;
        w.toast("间谍被策反：他现在替我们给德国人喂假情报。");
        w.diary_add("一名德国间谍被策反了。");
    }
    w.bump();
    return true;
}

}  // namespace dh
