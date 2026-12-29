#include "window.h"
#include "map.h"
#include "combat_view.h"
#include "topics.h"
#include "ui_theme.h"
#include <QTimer>
#include "window_helpers.h"
#include <QFrame>
#include <QHBoxLayout>
#include <QListWidget>
#include <QProgressBar>
#include <QVBoxLayout>
#include <QScrollBar>
#include <QStyle>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <optional>

namespace {
QString robotName(int id) {
    switch (id) {
    case 1: return QStringLiteral("重装");
    case 3: case 4: return QStringLiteral("步兵");
    case 7: return QStringLiteral("哨兵");
    default: return QStringLiteral("机器人");
    }
}

void updateRobotCard(QWidget *row, const QString &color, const QString &status, const QString &value, int percentage, bool dead = false);

QFrame *robotCard(QListWidget *list, int id, const QString &color, const QString &status, const QString &value, int percentage = -1) {
    auto *row = new QFrame;
    row->setObjectName("robotCard");
    row->setStyleSheet(QStringLiteral(
        "QFrame#robotCard { background:qlineargradient(x1:0,y1:0,x2:0,y2:1,"
        "stop:0 rgba(255,255,255,26),stop:1 rgba(18,30,46,120));"
        "border:1px solid rgba(195,222,250,52);border-top-color:rgba(255,255,255,95);border-radius:9px; }"));
    auto *layout = new QVBoxLayout(row);
    layout->setContentsMargins(7, 3, 7, 3);
    layout->setSpacing(3);
    auto *top = new QHBoxLayout;
    top->setSpacing(4);
    top->addWidget(label(QStringLiteral("%1 %2").arg(id).arg(robotName(id)), "robotName"));
    top->addStretch();
    auto *health = label(value, "robotValue");
    top->addWidget(health);
    layout->addLayout(top);
    auto *bar = new QProgressBar;
    bar->setRange(0, 1000);
    bar->setTextVisible(false);
    bar->setFixedHeight(5);
    layout->addWidget(bar);
    updateRobotCard(row, color, status, value, percentage);
    auto *item = new QListWidgetItem(list);
    item->setSizeHint(QSize(120, 38));
    list->setItemWidget(item, row);
    return row;
}
void updateRobotCard(QWidget *row, const QString &color, const QString &status, const QString &value, int percentage, bool dead) {
    auto *name = row->findChild<QLabel *>("robotName");
    auto *health = row->findChild<QLabel *>("robotValue");
    health->setText(value == QStringLiteral("-- HP") ? status : value);
    row->setToolTip(status);
    health->setAccessibleDescription(status);
    if (name) name->setStyleSheet(dead ? QStringLiteral("color:#6c7b8a;") : QString());
    health->setStyleSheet(dead ? QStringLiteral("color:#8d99a8;") : QString());
    auto *bar = row->findChild<QProgressBar *>();
    const QString style = QStringLiteral(
        "QProgressBar {background:rgba(255,255,255,26);border:0;border-radius:3px;}"
        "QProgressBar::chunk {background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %2,stop:1 %1);border-radius:3px;}")
        .arg(color, QColor(color).darker(135).name());
    if (bar->styleSheet() != style) bar->setStyleSheet(style);
    bar->setValue(qMax(0, percentage));
    bar->setVisible(percentage >= 0);
}
} // namespace

uint32_t Window::effectiveRobotMax(size_t index, bool *isOfficial) const {
    if (isOfficial) *isOfficial = false;
    if (index >= maxHealth_.size()) return 0;
    const uint32_t official = maxHealth_[index];
    if (ownSide_ >= 0 && maxHealthAt_[index] >= 0 && official > 0 &&
        (index >= health_.size() || health_[index] <= official)) {
        if (isOfficial) *isOfficial = true;
        return official;
    }
    const uint32_t observed = observedRobotMax_[index];
    if (observed > 0 && index < health_.size() && health_[index] <= observed) return observed;
    return 0;
}

int Window::resolvedBaseMax(uint32_t observed) {
    const int configuredMaximum = qEnvironmentVariableIntValue("HJ_BASE_MAX_HP");
    if (configuredMaximum > 0) return configuredMaximum;
    if (observed > observedBaseMax_ && observed <= 100000u) observedBaseMax_ = observed;
    return qMax<int>(5000, static_cast<int>(observedBaseMax_));
}

int Window::resolvedOutpostMax(uint32_t observed) {
    const int configuredMaximum = qEnvironmentVariableIntValue("HJ_OUTPOST_MAX_HP");
    if (configuredMaximum > 0) return configuredMaximum;
    if (observed > observedOutpostMax_ && observed <= 50000u) observedOutpostMax_ = observed;
    return qMax<int>(700, static_cast<int>(observedOutpostMax_));
}

void Window::setBaseHealth(QLabel *label, LargeSkewedHealthBar *bar, const QString &health) {
    bool currentOk = false;
    const auto current = health.toUInt(&currentOk);
    const int maximum = resolvedBaseMax(currentOk ? current : 0);
    label->setText(health);
    const bool valid = currentOk && maximum > 0 && current <= static_cast<uint>(maximum);
    bar->setHealth(health, valid ? qreal(current) / maximum : 0.0, valid);
}

qint64 Window::dataAgeMs(const char *topic) {
    const auto record = latestRecord(topic);
    if (!isCurrent(record) || !record.error.empty()) return -1;
    return qMax<qint64>(0, monotonicMs() - record.receivedTick);
}

int Window::dataTimeoutMs(const char *topic) const {
    const int timeout = topics::timeoutMs(topic);
    // The local demo publishes each periodic topic once per second.
    return demoMode_ ? qMax(timeout, 3000) : timeout;
}

void Window::markStale() {
    forEachMap([](Map *map) { map->expireRobotPositions(); });

    bool maxExpired = false;
    for (size_t i = 0; i < maxHealthAt_.size(); ++i) {
        auto &timestamp = maxHealthAt_[i];
        if (timestamp >= 0 && maxClock_.elapsed() - timestamp > dataTimeoutMs("RobotStaticStatus")) {
            timestamp = -1;
            maxHealth_[i] = 0;
            maxExpired = true;
        }
    }

    const auto expired = [this](const char *topic, QElapsedTimer &timer) {
        if (!timer.isValid()) return false;
        const qint64 age = dataAgeMs(topic);
        if (age >= 0 && age <= dataTimeoutMs(topic)) return false;
        timer.invalidate();
        return true;
    };
    const auto stale = QStringLiteral("数据已过期");
    if (expired("GameStatus", gameAge_)) {
        scoreRed_->setText("--");
        scoreBlue_->setText("--");
        clock_->setText("--:--");
        round_->setText(QStringLiteral("比赛状态已过期"));
        dataStatus_->setText(QStringLiteral("等待比赛数据恢复"));
    }
    if (expired("GlobalUnitStatus", unitAge_)) {
        setBaseHealth(baseRed_, baseRedBar_, QStringLiteral("--"));
        setBaseHealth(baseBlue_, baseBlueBar_, QStringLiteral("--"));
        damage_->setText(QStringLiteral("累计伤害　") + stale);
        health_.clear();
        showHealthPlaceholder(stale);
    } else if (maxExpired && !health_.empty()) {
        showHealth(health_);
    }
    if (expired("GlobalLogisticsStatus", economyAge_))
        economy_->setText(QStringLiteral("经济数据　") + stale);
    if (expired("RobotPosition", positionAge_))
        position_->setText(QStringLiteral("机器人坐标：") + stale);
    if (expired("RadarInfoToClient", radarAge_))
        radar_->setText(QStringLiteral("雷达坐标：") + stale);
}

void Window::showHealth(const std::vector<uint32_t> &health) {
    if (health.empty()) {
        showHealthPlaceholder(QStringLiteral("等待血量"));
        return;
    }
    if (health.size() != 8) {
        showHealthPlaceholder(QStringLiteral("数据异常"));
        return;
    }

    for (int i = 0; i < 8; ++i) {
        auto *list = i < 4 ? ally_ : enemy_;
        const size_t idx = static_cast<size_t>(i);
        const auto current = health[idx];
        bool official = false;
        const auto maximum = effectiveRobotMax(idx, &official);
        const bool hasBar = maximum > 0 && current <= maximum;
        const int percentage = hasBar ? (current == 0 ? 0 : static_cast<int>((static_cast<uint64_t>(current) * 1000) / maximum)) : -1;
        const bool dead = current == 0;
        const QString status = official
            ? (dead ? QStringLiteral("血量为零") : percentage <= 300 ? QStringLiteral("低血量") : QStringLiteral("血量正常"))
            : dead ? QStringLiteral("血量为零")
            : maxHealth_[idx] > 0 && maxHealthAt_[idx] >= 0 ? QStringLiteral("上限异常")
            : hasBar ? QStringLiteral("按已观测峰值比例显示") : QStringLiteral("上限未知");
        const QString value = official ? QStringLiteral("%1 / %2").arg(current).arg(maximum)
                                       : QStringLiteral("%1 HP").arg(current);
        const QString color = dead ? QStringLiteral("#7c8b99")
            : (hasBar && percentage <= 300 ? QStringLiteral("#ffc46a") : teamColor(i < 4, ownSide_));
        updateRobotCard(list->itemWidget(list->item(i % 4)), color, status, value, percentage, dead);
    }
}

void Window::showHealthPlaceholder(const QString &status) {
    if (ally_->count() == 4 && enemy_->count() == 4) {
        for (auto *list : {ally_, enemy_}) {
            for (int i = 0; i < 4; ++i)
                updateRobotCard(list->itemWidget(list->item(i)), teamColor(list == ally_, ownSide_), status, QStringLiteral("-- HP"), -1);
        }
        return;
    }
    ally_->clear(); enemy_->clear();
    for (int id : {1, 3, 4, 7}) {
        robotCard(ally_, id, teamColor(true, ownSide_), status, QStringLiteral("-- HP"));
        robotCard(enemy_, id, teamColor(false, ownSide_), status, QStringLiteral("-- HP"));
    }
}

void Window::updateAlert() {
    QStringList issues;
    if (!connected_) {
        issues << QStringLiteral("通信未连接");
    } else {
        const auto report = [this, &issues](const char *topic, const char *name) {
            const qint64 age = dataAgeMs(topic);
            if (age < 0) issues << QString::fromUtf8(name) + QStringLiteral("未就绪");
            else if (age > dataTimeoutMs(topic))
                issues << QString::fromUtf8(name) + QStringLiteral("已 %1 秒未更新").arg(age / 1000.0, 0, 'f', 1);
        };
        report("GameStatus", "比赛状态");
        report("GlobalUnitStatus", "机器人血量");
        report("GlobalLogisticsStatus", "经济");
        report("RobotDynamicStatus", "本机状态");
        report("RobotModuleStatus", "模块状态");
        // 雷达为触发式消息，坐标仍按 markStale() 过期，静默不代表链路异常。
        if (!health_.empty() && health_.size() != 8)
            issues << QStringLiteral("机器人血量数据长度异常");
    }
    if (!video_ || !video_->running()) issues << QStringLiteral("图传接收器未启动");
    else if (!frameAge_.isValid())
        issues << (gotVideo_ ? QStringLiteral("图传已中断") : QStringLiteral("等待图传首帧"));
    if (localStatus_[0]->text() == QLatin1String("0"))
        issues << QStringLiteral("本机血量为零");

    QStringList lines = issues;
    if (!mechanismBanner_.isEmpty()) lines << mechanismBanner_;
    const QString text = lines.join(QStringLiteral("  ·  "));
    alert_->setToolTip(text);
    const QString visibleText = text.isEmpty() ? QString() : QStringLiteral("● ") + text;
    const int availableWidth = qMax(100, alert_->width() - 24);
    alert_->setText(alert_->fontMetrics().elidedText(visibleText, Qt::ElideRight, availableWidth));
    alert_->setVisible(!text.isEmpty());
    QStringList hudLines;
    if (!connected_) hudLines << QStringLiteral("通信未连接");
    if (!health_.empty() && health_.size() != 8) hudLines << QStringLiteral("机器人血量数据长度异常");
    // 机制卡可见时不再重复；窗口太小放不下机制卡时在此兜底
    if (!mechanismBanner_.isEmpty() && hudMechPanel_ && hudMechPanel_->isHidden()) hudLines << mechanismBanner_;
    if (hudFeed_)
        hudFeed_->setMechanismBanner(hudLines.join(QStringLiteral("  ·  ")),
                                     connected_ ? QColor("#e8a33d") : ui_theme::kWarn);
}

void Window::refreshSummary() {
    checkRespawnResult();
    updateCombatHud();
    if (exchangePanel_ && exchangePanel_->isVisible()) updateExchangePanel();
    if (topBar_) {
        const auto field = [this](const char *topic, const char *key, const QString &fallback = QStringLiteral("--")) {
            const auto value = messageFields(topic).value(QLatin1String(key));
            if (value.isDouble()) return QString::number(value.toDouble(), 'g', 15);
            return value.isString() ? value.toString() : fallback;
        };
        const bool blue = ownSide_ == 1;
        const auto postAlly = field("GlobalUnitStatus", blue ? "outpostBHealth" : "outpostRHealth");
        const auto postEnemy = field("GlobalUnitStatus", blue ? "outpostRHealth" : "outpostBHealth");
        const auto economy = field("GlobalLogisticsStatus", "remainingEconomy");
        const auto baseStatusText = [](const QJsonValue &value) {
            if (!value.isDouble()) return QStringLiteral("--");
            switch (value.toInt()) {
            case 0: return QStringLiteral("防御");
            case 1: return QStringLiteral("未展");
            case 2: return QStringLiteral("展开");
            default: return QString::number(value.toInt());
            }
        };
        const auto unit = messageFields("GlobalUnitStatus");
        const auto fortAlly = baseStatusText(unit.value(QStringLiteral("baseStatus")));
        const auto fortEnemy = baseStatusText(unit.value(QStringLiteral("enemyBaseStatus")));
        const auto respawnGold = field("RobotRespawnStatus", "goldCostForRespawn");
        const auto canPay = messageFields("RobotRespawnStatus").value(QStringLiteral("canPayForRespawn"));
        topBar_->setText(QStringLiteral(
            "<span style='color:#8da0b3'>前哨</span> <b style='color:%8'>%1</b> : <b style='color:%9'>%2</b>"
            "　｜　<span style='color:#8da0b3'>经济</span> <span style='color:#ffc971'>%3</span>"
            "　｜　<span style='color:#8da0b3'>基地</span> %4 : %5"
            "　｜　<span style='color:#8da0b3'>买活</span> <span style='color:#ffc971'>%6</span> 金币 %7")
            .arg(postAlly, postEnemy, economy, fortAlly, fortEnemy, respawnGold,
                 canPay.isBool() ? (canPay.toBool() ? QStringLiteral("<span style='color:#7fe0a8'>可买</span>") : QStringLiteral("<span style='color:#6d7885'>不可买</span>")) : QStringLiteral("--"),
                 blue ? QStringLiteral("#3ea8ff") : QStringLiteral("#ff5a67"),
                 blue ? QStringLiteral("#ff5a67") : QStringLiteral("#3ea8ff")));
    }
    if (analysis_) {
        const auto number = [this](const char *topic, const char *key) -> std::optional<qint64> {
            const auto value = messageFields(topic).value(QLatin1String(key));
            if (!value.isDouble()) return std::nullopt;
            return static_cast<qint64>(value.toDouble());
        };
        const auto cpAlly = number("GlobalUnitStatus", "totalCPAlly");
        const auto cpEnemy = number("GlobalUnitStatus", "totalCPEnemy");
        const auto dmgAlly = number("GlobalUnitStatus", "totalDamageAlly");
        const auto dmgEnemy = number("GlobalUnitStatus", "totalDamageEnemy");
        std::optional<qint64> hpAlly, hpEnemy;
        if (health_.size() == 8 && !messageFields("GlobalUnitStatus").isEmpty()) {
            hpAlly = hpEnemy = 0;
            for (size_t i = 0; i < health_.size(); ++i)
                *(i < 4 ? hpAlly : hpEnemy) += health_[i];
        }
        const auto gold = number("GlobalLogisticsStatus", "remainingEconomy");
        const auto valueText = [](const std::optional<qint64> &value) {
            return value ? QString::number(*value) : QStringLiteral("--");
        };
        const auto diff = [](const std::optional<qint64> &a, const std::optional<qint64> &b) {
            if (!a || !b) return QStringLiteral("--");
            const qint64 d = *a - *b;
            const QString color = d >= 0 ? QStringLiteral("#7fe0a8") : QStringLiteral("#ffc971");
            return QStringLiteral("<span style='color:%1'>%2%3</span>").arg(color,
                d >= 0 ? QStringLiteral("+") : QString(), QString::number(d));
        };
        // 用色条区分维度，数值加粗放大；不设分组标题，默认尺寸下四行无需滚动，面板更高时放大字号
        const qreal fontScale = qBound(1.0, analysis_->parentWidget()->height() / 150.0, 1.7);
        const auto row = [&valueText, fontScale](const QString &accent, const QString &name, const std::optional<qint64> &value, const QString &diffHtml) {
            return QStringLiteral(
                "<tr>"
                "<td style='color:%1;font-size:%5px'>▍</td>"
                "<td style='color:#c7d2de;font-size:%6px'>%2</td>"
                "<td align='right' style='color:#eaf1f7;font-size:%7px;font-weight:700'>%3</td>"
                "<td align='right' style='font-size:%8px;font-weight:700'>%4</td>"
                "</tr>").arg(accent, name, valueText(value), diffHtml)
                .arg(qRound(16 * fontScale)).arg(qRound(13 * fontScale)).arg(qRound(19 * fontScale)).arg(qRound(14 * fontScale));
        };
        QString html = QStringLiteral(
            "<table width='100%' cellspacing='1'>");
        html += row(QStringLiteral("#e8a33d"), QStringLiteral("控制度"), cpAlly, diff(cpAlly, cpEnemy));
        html += row(QStringLiteral("#ffc971"), QStringLiteral("总伤害"), dmgAlly, diff(dmgAlly, dmgEnemy));
        html += row(QStringLiteral("#7fe0a8"), QStringLiteral("总血量"), hpAlly, diff(hpAlly, hpEnemy));
        html += row(QStringLiteral("#3ce8ff"), QStringLiteral("剩余经济"), gold, QString());
        html += QStringLiteral("</table>");
        analysis_->setText(html);
    }
    if (modulePanel_ || hudModuleStrip_) {
        static const char *keys[10] = {
            "powerManager", "mainController", "capacitor", "videoTransmission", "armor", "rfid",
            "lightStrip", "smallShooter", "bigShooter", "uwb"
        };
        static const char *labels[10] = {
            "电源管理", "主控", "超级电容", "图传", "装甲", "RFID",
            "灯带", "小测速", "大测速", "UWB"
        };
        const qint64 modAge = dataAgeMs("RobotModuleStatus");
        const bool modValid = modAge >= 0 && modAge <= dataTimeoutMs("RobotModuleStatus");
        const auto modules = modValid ? messageFields("RobotModuleStatus") : QJsonObject{};
        std::array<int, 10> states{{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1}};
        for (size_t i = 0; i < states.size(); ++i) {
            const auto value = modules.value(QLatin1String(keys[i]));
            QString color = QStringLiteral("#6d7885");
            if (modValid && value.isDouble()) {
                const int st = value.toInt() == 1 ? 1 : 0;
                states[i] = st;
                color = st == 1 ? QStringLiteral("#5ce6a0") : ui_theme::kWarn.name();
            }
            if (moduleDots_[i]) {
                const QString text = (states[i] == 0 ? QStringLiteral("▲") : QStringLiteral("●")) + moduleDots_[i]->text().mid(1);
                if (moduleDots_[i]->text() != text) moduleDots_[i]->setText(text);
                const QString style = QStringLiteral("color:%1;font-size:12px;").arg(color);
                if (moduleDots_[i]->styleSheet() != style) moduleDots_[i]->setStyleSheet(style);
            }
        }
        // §2.2.12 字段 11 是重装的安装权限，不能计入离线模块。
        if (auto *permission = moduleDots_.back()) {
            permission->setVisible(role_ == Role::Hero);
            const int granted = modules.value("modular42mm").toInt(-1);
            permission->setText(granted == 1 ? QStringLiteral("42mm 已授权")
                                : granted == 0 ? QStringLiteral("42mm 未授权")
                                               : QStringLiteral("42mm --"));
        }
        if (hudModuleStrip_) {
            const int rows = hudModuleStrip_->rowCount();
            hudModuleStrip_->setStates(states);
            if (hudModuleStrip_->rowCount() != rows && !lastHudContent_.isEmpty()) layoutCombatHud(lastHudContent_);
        }
        // 模块离线/恢复仅记录在底部消息流与事件日志，不弹出顶部关键事件横幅
        if (modValid) {
            for (size_t i = 0; i < states.size(); ++i) {
                if (lastModuleStates_[i] == 1 && states[i] == 0)
                    addEvent(QStringLiteral("模块离线：%1").arg(QString::fromUtf8(labels[i])));
                else if (lastModuleStates_[i] == 0 && states[i] == 1)
                    addEvent(QStringLiteral("模块恢复：%1").arg(QString::fromUtf8(labels[i])));
            }
            lastModuleStates_ = states;
        } else {
            lastModuleStates_.fill(-1);
        }
    }
    // 顶部提示条：机制倒计时（GlobalSpecialMechanism，数组形式）
    if (alert_) {
        const auto mechanism = messageFields("GlobalSpecialMechanism");
        const auto ids = mechanism.value(QStringLiteral("mechanismId")).toArray();
        const auto times = mechanism.value(QStringLiteral("mechanismTimeSec")).toArray();
        const auto nameOf = [this](int id) -> QString {
            switch (id) {
            case 1: return QStringLiteral("己方堡垒被激活");
            case 2: return QStringLiteral("敌方堡垒被激活");
            case 3: return zoneName(false, QStringLiteral("前哨阵地"), ownSide_);
            case 4: return zoneName(true, QStringLiteral("前哨阵地"), ownSide_);
            case 5: return zoneName(false, QStringLiteral("基地阵地"), ownSide_);
            case 6: return zoneName(true, QStringLiteral("基地阵地"), ownSide_);
            default: return QString();
            }
        };
        QStringList parts;
        for (int i = 0; i < ids.size() && i < times.size(); ++i) {
            const int id = ids.at(i).toInt();
            const int signedSeconds = times.at(i).toInt();
            const QString name = nameOf(id);
            if (name.isEmpty()) continue;
            QString detail;
            if (id >= 3) {
                // 3–6：符号表示推进方向（<0 对方推进，>0 己方推进，0 无变化）
                if (signedSeconds == 0) detail = QStringLiteral("无变化");
                else detail = QStringLiteral("%1 %2s")
                                  .arg(signedSeconds > 0 ? QStringLiteral("己方推进") : QStringLiteral("敌方推进"))
                                  .arg(qAbs(signedSeconds));
            } else {
                if (signedSeconds <= 0) continue;
                detail = QStringLiteral("%1s").arg(signedSeconds);
            }
            parts << QStringLiteral("%1 %2").arg(name, detail);
        }
        mechanismBanner_ = parts.join(QStringLiteral("　·　"));
    }
    const auto setLocal = [this](int index, const QString &text) {
        if (localStatus_[index]->text() != text) localStatus_[index]->setText(text);
    };
    if (roleInfo_) {
        const auto valueOf = [this](const char *topic, const char *key) -> QJsonValue {
            return messageFields(topic).value(QLatin1String(key));
        };
        const auto numberText = [](const QJsonValue &v) {
            return v.isDouble() ? QString::number(v.toInt()) : QStringLiteral("等待");
        };
        QString text;
        switch (role_) {
        case Role::Hero: {
            const auto times = messageFields("GlobalSpecialMechanism").value(QStringLiteral("mechanismTimeSec")).toArray();
            QString timing = QStringLiteral("等待");
            if (!times.isEmpty()) {
                QStringList parts;
                for (const auto &item : times) parts << QString::number(item.toInt());
                timing = parts.join(QStringLiteral(" / "));
            } else if (!mechanismBanner_.isEmpty()) {
                timing = mechanismBanner_;
            }
            text = QStringLiteral("重装科技核心：%1\n阵地计时：%2\n装配难度 1~4 级，按比赛时间解锁")
                .arg(numberText(valueOf("TechCoreMotionStateSync", "basicState")), timing);
            break;
        }
        case Role::Engineer: {
            const auto core = messageFields("TechCoreMotionStateSync");
            text = QStringLiteral("科技核心状态：%1　最高难度：%2\n剩余时间：总计 %3　当前步骤 %4")
                .arg(numberText(core.value(QStringLiteral("basicState"))),
                     numberText(core.value(QStringLiteral("maximumDifficultyLevel"))),
                     numberText(core.value(QStringLiteral("remainTimeAll"))),
                     numberText(core.value(QStringLiteral("remainTimeStep"))));
            break;
        }
        case Role::Sentry:
            text = QStringLiteral("哨兵姿态：%1\n最近控制结果：%2")
                .arg(numberText(valueOf("SentryStatusSync", "postureId")),
                     numberText(valueOf("SentryCtrlResult", "resultCode")));
            break;
        case Role::Dart:
            text = QStringLiteral("飞镖：目标选择 / 开闸 / 发射的上行尚未接入");
            break;
        case Role::Aerial:
            text = QStringLiteral("空中系统：状态显示待接入");
            break;
        default:
            break;
        }
        if (!text.isEmpty() && roleInfo_->text() != text) roleInfo_->setText(text);
    }
    if (!connected_) {
        for (int i = 0; i < 4; ++i) setLocal(i, QStringLiteral("断开"));
        const QString text = QStringLiteral("连接断开：机器人和场地状态不可用");
        if (situation_->count() != 1 || situation_->item(0)->text() != text) { situation_->clear(); situation_->addItem(text); }
        return;
    }
    struct SummaryField { const char *topic; const char *field; const char *title; bool triggered; };
    static const SummaryField fields[] = {
        {"GlobalSpecialMechanism", "mechanismTimeSec", "阵地计时（秒，保留正负）", false},
        {"TechCoreMotionStateSync", "basicState", "科技核心状态（原始值）", false},
        {"RuneStatusSync", "runeStatus", "能量机关状态（原始值）", false},
        {"SentryStatusSync", "postureId", "哨兵姿态（原始值）", false},
        {"DartSelectTargetStatusSync", "targetId", "飞镖目标（原始值）", false},
        {"PenaltyInfo", "penaltyType", "最近判罚（原始值）", true},
        {"SentryCtrlResult", "resultCode", "最近哨兵控制结果（原始值）", true}
    };
    std::map<std::string, MessageRecord> snapshot;
    {
        std::lock_guard<std::mutex> lock(recordsMutex_);
        snapshot = records_;
    }
    const auto renderLocal = [&](const char *topic, int first, int count) {
        const auto it = snapshot.find(topic);
        const auto unavailable = [&](const QString &text) {
            for (int i = first; i < first + count; ++i) setLocal(i, text);
        };
        if (it == snapshot.end() || !isCurrent(it->second)) {
            unavailable(QStringLiteral("等待数据"));
            return;
        }
        if (!it->second.error.empty()) {
            unavailable(QStringLiteral("数据异常"));
            return;
        }
        if (monotonicMs() - it->second.receivedTick > dataTimeoutMs(topic)) {
            unavailable(QStringLiteral("数据已过期"));
            return;
        }
        const auto &fields = it->second.fields;
        const std::string topicName(topic);
        if (topicName == "RobotDynamicStatus") {
            const auto number = [&fields](const char *key) {
                const auto value = fields.value(QLatin1String(key));
                return value.isDouble() ? QString::number(value.toDouble(), 'g', 12) : QStringLiteral("--");
            };
            setLocal(0, number("currentHealth"));
            setLocal(1, number("remainingAmmo"));
            setLocal(2, number("currentHeat"));
            return;
        }
        if (topicName == "RobotRespawnStatus") {
            const auto pending = fields.value("isPendingRespawn");
            if (!pending.isBool()) {
                setLocal(3, QStringLiteral("--"));
            } else if (!pending.toBool()) {
                setLocal(3, QStringLiteral("无需复活"));
            } else if (fields.value("currentRespawnProgress").isDouble() &&
                       fields.value("totalRespawnProgress").toDouble() > 0) {
                setLocal(3, QStringLiteral("%1 / %2")
                    .arg(fields.value("currentRespawnProgress").toInt())
                    .arg(fields.value("totalRespawnProgress").toInt()));
            } else {
                setLocal(3, QStringLiteral("等待复活"));
            }
            return;
        }
        unavailable(QStringLiteral("数据异常"));
    };
    renderLocal("RobotDynamicStatus", 0, 3);
    renderLocal("RobotRespawnStatus", 3, 1);
    if (!details_ || !details_->isVisible()) return;
    QStringList lines;
    const auto now = monotonicMs();
    for (const auto &field : fields) {
        const auto it = snapshot.find(field.topic);
        if (it == snapshot.end()) continue;
        if (!it->second.error.empty()) {
            lines << QString::fromUtf8(field.title) + QStringLiteral("：原始字段解析失败");
            continue;
        }
        if (!isCurrent(it->second)) {
            lines << QString::fromUtf8(field.title) + QStringLiteral("：等待当前连接更新");
            continue;
        }
        if (!field.triggered && now - it->second.receivedTick > dataTimeoutMs(field.topic)) {
            lines << QString::fromUtf8(field.title) + QStringLiteral("：数据已过期");
            continue;
        }
        const auto value = messageFields(it->second).value(QLatin1String(field.field));
        QString text;
        if (value.isArray()) text = QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
        else if (value.isString()) text = value.toString();
        else if (value.isDouble()) text = QString::number(value.toDouble());
        else if (value.isBool()) text = value.toBool() ? QStringLiteral("是") : QStringLiteral("否");
        else text = QStringLiteral("未提供");
        lines << QString::fromUtf8(field.title) + QStringLiteral("：") + text;
    }
    if (lines.isEmpty()) lines << QStringLiteral("机器人和场地状态：等待数据");
    QStringList current;
    for (int i = 0; i < situation_->count(); ++i) current << situation_->item(i)->text();
    if (current != lines) {
        const int scroll = situation_->verticalScrollBar()->value();
        situation_->clear(); situation_->addItems(lines);
        situation_->verticalScrollBar()->setValue(scroll);
    }
}
