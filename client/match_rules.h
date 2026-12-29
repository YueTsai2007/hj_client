#pragma once

#include <QJsonObject>
#include <QString>

namespace match_rules {

// RMUC V1.0.0 表 5-8、5-9。参数是发数，不能按兑换次数发送。
inline int ammoStep(bool small, bool remote) {
    return (small ? 10 : 1) * (remote ? 10 : 1);
}

// 切换模式时优先向下对齐，不足一个兑换单位时取最小单位。
inline int alignedAmmoQuantity(int quantity, bool small, bool remote) {
    const int step = ammoStep(small, remote);
    return quantity < step ? step : quantity - quantity % step;
}

inline bool validQuantity(int quantity, bool small, bool remote) {
    return quantity > 0 && quantity % ammoStep(small, remote) == 0;
}

// 表 5-7：17mm 全队上限 1000 发，42mm 全队上限 100 发。
inline int ammoCap(bool small) { return small ? 1000 : 100; }

// 表 5-7：非远程 10 金币/单位，远程 150 金币/单位。
inline int ammoGoldCost(int quantity, bool small, bool remote) {
    if (!validQuantity(quantity, small, remote)) return -1;
    return (quantity / ammoStep(small, remote)) * (remote ? 150 : 10);
}

inline bool remoteAmmoAllowed(const QJsonObject &dynamic) {
    return dynamic.value("canRemoteAmmo").toBool() && dynamic.value("isOutOfCombat").toBool();
}

// 通信协议 V1.0.0 §2.2.14。增益值带符号，只有部分类型使用百分比。
inline QString buffName(int type, int level) {
    switch (type) {
    case 1: return QStringLiteral("攻击增益");
    case 2: return level < 0 ? QStringLiteral("易伤") : QStringLiteral("防御增益");
    case 3: return QStringLiteral("热量冷却");
    case 4: return QStringLiteral("底盘功率");
    case 5: return QStringLiteral("回血增益");
    case 6: return QStringLiteral("可兑换弹量");
    case 7: return QStringLiteral("跨越预备");
    default: return QStringLiteral("增益 #%1").arg(type);
    }
}

inline QString buffValue(int type, int level) {
    switch (type) {
    case 1: case 2: case 4: case 5: return QString::number(level) + "%";
    case 3: return QString::number(level) + "/s";
    case 6: return QStringLiteral("%1发").arg(level);
    default: return QString::number(level);
    }
}

} // namespace match_rules
