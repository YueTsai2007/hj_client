#pragma once
#include <cstring>

// 下行消息的频率与“过期”阈值集中定义，避免散落在各处。
// 频率依据：2027 通信协议 V1.0.0 表 2-1 中对应数据的发送频率。
// 实时显示按下表的 timeoutMs 判断；本地演示模式对周期消息至少保留 3 秒。
// 1 Hz 主题使用 2500 ms，容忍单包丢失或约 1 秒抖动，避免血量/经济闪成 `--`。
namespace topics {

struct Spec {
    const char *topic;
    const char *label;
    int hz;          // 官方发送频率（Hz），0 表示触发式
    int timeoutMs;   // 超过该时长视为过期
};

inline constexpr Spec kSpecs[] = {
    {"GameStatus", "比赛状态", 5, 3000},
    {"GlobalUnitStatus", "机器人血量", 1, 2500},
    {"GlobalLogisticsStatus", "经济", 1, 2500},
    {"RobotDynamicStatus", "本机状态", 10, 800},
    {"RobotStaticStatus", "本机上限", 1, 2500},
    {"RobotRespawnStatus", "复活状态", 1, 2500},
    {"RobotModuleStatus", "模块状态", 1, 2500},
    {"RobotPosition", "机器人位置", 1, 3000},
    {"RadarInfoToClient", "雷达", 0, 1200},
    {"Buff", "增益", 1, 2500},
    {"GlobalSpecialMechanism", "特殊机制", 1, 3000},
    {"Event", "事件", 0, 3000},
    {"PenaltyInfo", "判罚", 0, 3000},
    {"RobotInjuryStat", "受伤统计", 1, 3000},
    {"TechCoreMotionStateSync", "科技核心", 1, 3000},
    {"RuneStatusSync", "能量机关", 1, 3000},
    {"SentryStatusSync", "哨兵状态", 1, 3000},
    {"DartSelectTargetStatusSync", "飞镖目标", 1, 3000},
    {"SentryCtrlResult", "哨兵控制结果", 0, 3000},
    {"RobotPathPlanInfo", "路径规划", 0, 3000},
    {"MapClickInfo", "地图点击", 0, 3000},
    {"CustomByteBlock", "自定义数据", 50, 800},
    {"RobotPerformanceSelectionSync", "性能选择", 1, 3000},
};

inline int timeoutMs(const char *topic, int fallback = 3000) {
    for (const auto &spec : kSpecs) {
        if (std::strcmp(spec.topic, topic) == 0) return spec.timeoutMs;
    }
    return fallback;
}

inline int hz(const char *topic) {
    for (const auto &spec : kSpecs) {
        if (std::strcmp(spec.topic, topic) == 0) return spec.hz;
    }
    return 0;
}

} // namespace topics
