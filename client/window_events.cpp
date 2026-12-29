#include "window.h"
#include "combat_view.h"
#include "ui_theme.h"
#include <QDateTime>
#include <QListWidget>

QString Window::formatRobotId(uint32_t robotId, int ownSide) {
    if (robotId == 0) return QStringLiteral("未知目标");
    const int side = robotId >= 100 ? 1 : 0;
    const uint32_t num = side ? robotId - 100 : robotId;
    QString kind;
    switch (num) {
    case 1: kind = QStringLiteral("重装"); break;
    case 2: kind = QStringLiteral("工程"); break;
    case 3: case 4: case 5: kind = QStringLiteral("步兵"); break;
    case 6: kind = QStringLiteral("空中"); break;
    case 7: kind = QStringLiteral("哨兵"); break;
    default: kind = QStringLiteral("单位"); break;
    }
    const QString sideTag = ownSide >= 0
        ? (side == ownSide ? QStringLiteral("己") : QStringLiteral("敌"))
        : (side == 0 ? QStringLiteral("红") : QStringLiteral("蓝"));
    return QStringLiteral("%1%2(%3)").arg(sideTag, kind).arg(num);
}

QString Window::zoneName(bool blueZone, const QString &zone, int ownSide) {
    const QString side = ownSide < 0
        ? (blueZone ? QStringLiteral("蓝方") : QStringLiteral("红方"))
        : (blueZone == (ownSide == 1) ? QStringLiteral("己方") : QStringLiteral("敌方"));
    return side + zone;
}

QString Window::formatEventText(int eventId, const QString &param, int ownSide, bool *showBanner, QString *tag, QColor *accent) {
    bool banner = false;
    QString bannerTag = QStringLiteral("事件");
    QColor col = ui_theme::kGoldLight;
    const QString cleanParam = param.trimmed();
    QString text;

    auto ctrlLabel = [ownSide](const QString &p, bool baseMode) -> QString {
        const int v = p.toInt();
        if (!baseMode) {
            switch (v) {
            case 1: return zoneName(false, QStringLiteral("临时控制"), ownSide);
            case 2: return zoneName(false, QStringLiteral("完全控制"), ownSide);
            case 3: return zoneName(true, QStringLiteral("临时控制"), ownSide);
            case 4: return zoneName(true, QStringLiteral("完全控制"), ownSide);
            default: break;
            }
        } else {
            return p;
        }
        return p.isEmpty() ? QStringLiteral("状态变更") : p;
    };

    switch (eventId) {
    case 1: {
        banner = true;
        bannerTag = QStringLiteral("击杀");
        // §2.2.7 的顺序是被击杀者、击杀者。
        const QStringList parts = cleanParam.split(QLatin1Char(','));
        if (parts.size() == 2) {
            bool okK = false, okV = false;
            const uint32_t victim = parts.at(0).trimmed().toUInt(&okV);
            const uint32_t killer = parts.at(1).trimmed().toUInt(&okK);
            if (!okV || !okK) {
                text = QStringLiteral("击杀事件（%1）").arg(cleanParam);
                break;
            }
            const int victimSide = victim >= 100 ? 1 : 0;
            if (ownSide >= 0) col = victimSide == ownSide ? ui_theme::kWarn : ui_theme::kGreen;
            text = QStringLiteral("%1 击毁了 %2")
                .arg(formatRobotId(killer, ownSide), formatRobotId(victim, ownSide));
        } else {
            bool ok = false;
            const uint32_t v = cleanParam.toUInt(&ok);
            text = QStringLiteral("单位被击毁：%1").arg(ok ? formatRobotId(v, ownSide) : cleanParam);
            col = ui_theme::kGoldLight;
        }
        break;
    }
    case 2: {
        banner = true;
        bannerTag = QStringLiteral("前哨");
        col = ui_theme::kGoldLight;
        bool ok = false;
        const uint32_t target = cleanParam.toUInt(&ok);
        QString name;
        if (ok) {
            // 2027 附录二：11 / 111 为 R / B 前哨；兼容旧编号 10 / 110。
            if (target == 11 || target == 10) name = zoneName(false, QStringLiteral("前哨站"), ownSide);
            else if (target == 111 || target == 110) name = zoneName(true, QStringLiteral("前哨站"), ownSide);
        }
        text = name.isEmpty()
            ? (cleanParam.isEmpty() ? QStringLiteral("前哨站已被摧毁")
                                    : QStringLiteral("前哨站已被摧毁（%1）").arg(cleanParam))
            : QStringLiteral("%1已被摧毁").arg(name);
        break;
    }
    case 3: {
        banner = false;
        bannerTag = QStringLiteral("机关");
        col = ui_theme::kCyan;
        const QStringList parts = cleanParam.split(QLatin1Char(','));
        bool okArms = false, okRings = false;
        const int arms = parts.value(0).trimmed().toInt(&okArms);
        const double rings = parts.value(1).trimmed().toDouble(&okRings);
        text = (parts.size() == 2 && okArms && okRings)
            ? QStringLiteral("大能量机关激活 %1 臂，平均 %2 环").arg(arms).arg(rings, 0, 'f', 1)
            : QStringLiteral("能量机关灯臂点亮（参数 %1）").arg(cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        break;
    }
    case 4: {
        banner = true;
        bannerTag = QStringLiteral("机关");
        col = ui_theme::kGreen;
        bool ok = false;
        const int kind = cleanParam.toInt(&ok);
        text = ok && kind == 1 ? QStringLiteral("小能量机关已激活")
             : ok && kind == 2 ? QStringLiteral("大能量机关已激活")
             : QStringLiteral("能量机关已激活（参数 %1）").arg(cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        break;
    }
    // 阵地控制变更仅保留在底部消息流，不触发顶部横幅
    case 5:
        banner = false;
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(false, QStringLiteral("前哨阵地"), ownSide), ctrlLabel(cleanParam, false));
        break;
    case 6:
        banner = false;
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(true, QStringLiteral("前哨阵地"), ownSide), ctrlLabel(cleanParam, false));
        break;
    case 7: {
        banner = false;
        const int v = cleanParam.toInt();
        QString ctrl = cleanParam.isEmpty() ? QStringLiteral("状态变更") : cleanParam;
        if (v == 1) ctrl = zoneName(false, QStringLiteral("完全控制"), ownSide);
        else if (v == 2) ctrl = zoneName(true, QStringLiteral("临时控制"), ownSide);
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(false, QStringLiteral("基地阵地"), ownSide), ctrl);
        break;
    }
    case 8: {
        banner = false;
        const int v = cleanParam.toInt();
        QString ctrl = cleanParam.isEmpty() ? QStringLiteral("状态变更") : cleanParam;
        if (v == 1) ctrl = zoneName(true, QStringLiteral("完全控制"), ownSide);
        else if (v == 2) ctrl = zoneName(false, QStringLiteral("临时控制"), ownSide);
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(true, QStringLiteral("基地阵地"), ownSide), ctrl);
        break;
    }
    case 9: {
        banner = true;
        bannerTag = QStringLiteral("飞镖");
        col = ui_theme::kGoldLight;
        const QStringList parts = cleanParam.split(QLatin1Char(','));
        bool okSide = false, okTarget = false;
        const int side = parts.value(0).trimmed().toInt(&okSide);
        const int target = parts.value(1).trimmed().toInt(&okTarget);
        static const QStringList targets = {
            QString(), QStringLiteral("前哨站"), QStringLiteral("基地固定目标"),
            QStringLiteral("基地随机固定目标"), QStringLiteral("基地随机移动目标"),
            QStringLiteral("基地末端移动目标")
        };
        if (parts.size() == 2 && okSide && okTarget && (side == 1 || side == 2) && target >= 1 && target <= 5) {
            const bool blueHit = side == 2;
            const QString who = ownSide < 0
                ? (blueHit ? QStringLiteral("蓝方") : QStringLiteral("红方"))
                : (blueHit == (ownSide == 1) ? QStringLiteral("己方") : QStringLiteral("对方"));
            text = QStringLiteral("%1飞镖命中%2").arg(who, targets.at(target));
        } else {
            text = QStringLiteral("飞镖命中目标（%1）").arg(cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        }
        break;
    }
    case 10:
        banner = true;
        bannerTag = QStringLiteral("飞镖");
        col = ui_theme::kCyan;
        text = QStringLiteral("对方飞镖闸门已开启");
        break;
    case 11:
        banner = true;
        bannerTag = QStringLiteral("警报");
        col = ui_theme::kWarn;
        text = QStringLiteral("基地正在遭受攻击");
        break;
    case 12:
        banner = false;
        bannerTag = QStringLiteral("前哨");
        col = ui_theme::kGold;
        text = QStringLiteral("对方前哨站停转");
        break;
    case 13:
        banner = true;
        bannerTag = QStringLiteral("基地");
        col = ui_theme::kWarn;
        text = QStringLiteral("对方基地护甲已展开");
        break;
    case 14:
        banner = true;
        bannerTag = QStringLiteral("重装");
        col = ui_theme::kGoldLight;
        text = QStringLiteral("重装战亡临时激活（进入强制退出缓冲）");
        break;
    case 15: {
        static const QStringList results = {
            QStringLiteral("成功"), QStringLiteral("拔出"), QStringLiteral("超时"),
            QStringLiteral("离开装配区过久"), QStringLiteral("重装战亡"),
            QStringLiteral("四级协作超时"), QStringLiteral("主动退出"),
            QStringLiteral("结算时未检测到能量单元"), QStringLiteral("缓冲期到期，强制结束")
        };
        bool ok = false;
        const int result = cleanParam.toInt(&ok);
        bannerTag = QStringLiteral("装配");
        col = ui_theme::kCyan;
        text = QStringLiteral("装配结果：%1").arg(ok ? results.value(result, cleanParam)
                                                : cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        break;
    }
    case 16:
        banner = false;
        bannerTag = QStringLiteral("重装");
        col = ui_theme::kGoldLight;
        text = QStringLiteral("重装已安装 42mm 模块化发射机构");
        break;
    default:
        banner = false;
        text = QStringLiteral("事件 %1  %2").arg(eventId).arg(cleanParam);
        break;
    }

    if (showBanner) *showBanner = banner;
    if (tag) *tag = bannerTag;
    if (accent) *accent = col;
    return text;
}

void Window::addEvent(const QString &text, bool topBanner, const QString &bannerTag, const QColor &bannerAccent) {
    const QString line = QDateTime::currentDateTime().toString("HH:mm:ss") + QStringLiteral("  ") + text;
    // 先构造未插入的 item，再 insertItem(0)，避免“同一 item 已在列表中再次插入”
    auto *item = new QListWidgetItem(line);
    QColor color("#ffc971");
    if (text.contains(QStringLiteral("判罚")) || text.contains(QStringLiteral("扣血")) || text.contains(QStringLiteral("罚"))
        || text.contains(QStringLiteral("离线")) || text.contains(QStringLiteral("遭受攻击")) || text.contains(QStringLiteral("阵亡")))
        color = ui_theme::kWarn;
    else if (text.contains(QStringLiteral("兑换")) || text.contains(QStringLiteral("经济")) || text.contains(QStringLiteral("金币"))
             || text.contains(QStringLiteral("恢复")) || text.contains(QStringLiteral("复活")) || text.contains(QStringLiteral("激活")))
        color = QColor("#7fe0a8");
    else if (text.contains(QStringLiteral("局")) || text.contains(QStringLiteral("阶段")) || text.contains(QStringLiteral("比分"))
             || text.contains(QStringLiteral("控制变更")))
        color = QColor("#6fb6ff");
    item->setForeground(color);
    events_->insertItem(0, item);
    while (events_->count() > 100) delete events_->takeItem(events_->count() - 1);
    // 顶部提示结束后才进入底部历史，同一事件不同时出现两次
    if (hudFeed_ && !(topBanner && eventAlert_)) {
        const bool sticky = text.contains(QStringLiteral("判罚")) || text.contains(QStringLiteral("扣血"))
            || text.contains(QStringLiteral("离线")) || text.contains(QStringLiteral("遭受攻击"));
        hudFeed_->pushMessage(QDateTime::currentDateTime().toString("HH:mm:ss"), text, color, sticky);
    }
    if (topBanner && eventAlert_) {
        eventAlert_->pushAlert(bannerTag.isEmpty() ? QStringLiteral("提示") : bannerTag,
                               text, bannerAccent.isValid() ? bannerAccent : color);
    }
}
