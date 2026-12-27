#include "window.h"
#include "window_helpers.h"
#include "field.h"
#include "combat_view.h"
#include "ui_theme.h"
#include "brand.h"
#include "map.h"
#include "video_view.h"
#include <QStyle>
#include "rm2027/api/messages.h"
#include "rm2027/api/detail/registry.h"
#include "rm2027/protocol/codec.h"
#include <google/protobuf/util/json_util.h>
#include "topics.h"
#include <QDateTime>
#include <QImage>
#include <QListWidget>
#include <QMetaObject>
#include <QThread>
#include <QPointer>
#include <QStackedWidget>
#include <QJsonDocument>
#include <QJsonArray>
#include <QTimer>
#include <utility>

namespace {
QString timeText(int seconds) {
    if (seconds < 0) return QString::number(seconds) + QStringLiteral(" 秒");
    return QStringLiteral("%1:%2").arg(seconds / 60, 2, 10, QLatin1Char('0')).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
QString fieldValue(const QJsonObject &fields, const char *key) {
    const auto value = fields.value(QLatin1String(key));
    if (value.isUndefined() || value.isNull()) return QStringLiteral("--");
    if (value.isBool()) return value.toBool() ? QStringLiteral("是") : QStringLiteral("否");
    if (value.isString()) return value.toString();
    if (value.isDouble()) return QString::number(value.toDouble(), 'g', 12);
    return QStringLiteral("--");
}
QString stageText(const QJsonObject &fields) {
    if (!fields.contains("currentStage")) return QStringLiteral("阶段未提供");
    switch (fields.value("currentStage").toInt(-1)) {
    case 0: return QStringLiteral("未开始");
    case 1: return QStringLiteral("准备阶段");
    case 2: return QStringLiteral("十五秒自检");
    case 3: return QStringLiteral("五秒倒计时");
    case 4: return QStringLiteral("比赛中");
    case 5: return QStringLiteral("结算中");
    default: return QStringLiteral("未知阶段 %1").arg(fieldValue(fields, "currentStage"));
    }
}
} // namespace

void Window::start(const QString &host, quint16 port, const QString &id, quint16 videoPort) {
    bool idOk = false;
    const uint clientId = id.toUInt(&idOk);
    if (idOk && (clientId == 1 || clientId == 3 || clientId == 4 || clientId == 5 || clientId == 6 || clientId == 7)) ownSide_ = 0;
    if (idOk && (clientId == 101 || clientId == 103 || clientId == 104 || clientId == 105 || clientId == 106 || clientId == 107)) ownSide_ = 1;
    if (auto *allyPanel = findChild<GoldFrame *>("allyPanel")) allyPanel->setAccent(QColor(teamColor(true, ownSide_)));
    if (auto *enemyPanel = findChild<GoldFrame *>("enemyPanel")) enemyPanel->setAccent(QColor(teamColor(false, ownSide_)));
    showHealthPlaceholder(QStringLiteral("等待数据"));
    maxClock_.start();
    rm2027::Client::Options opt;
    opt.host = host.toStdString();
    opt.port = port;
    opt.clientId = id.toStdString();
    opt.subscribeAllDownlink = true;
    opt.logMessages = false;
    client_ = std::make_unique<rm2027::Client>(opt);
    QPointer<Window> self(this);
    // The backend invokes onRaw and then the typed dispatcher synchronously on
    // the receiving thread. Keep the exact raw snapshot for that dispatch.
    struct RawContext {
        const Window *owner = nullptr;
        std::string topic;
        MessageRecord record;
    };
    const auto rawContext = []() -> RawContext & {
        static thread_local RawContext context;
        return context;
    };
    client_->onRaw([self, rawContext](const std::string &topic, const std::string &payload) {
        auto &context = rawContext();
        context = {};
        if (self)
            context = {self.data(), topic, self->recordRaw(topic, payload)};
    });
    const auto takeRecord = [self, rawContext](const char *topic) {
        auto &context = rawContext();
        if (context.owner != self.data() || context.topic != topic)
            return MessageRecord{};
        return std::exchange(context, RawContext{}).record;
    };
    // Unhandled typed messages have already been recorded by onRaw.
    client_->onAny([rawContext](std::unique_ptr<rm2027::Message>) { rawContext() = {}; });
    client_->onConnectionChanged([self](bool connected) {
        if (!self) return;
        std::lock_guard<std::mutex> lock(self->recordsMutex_);
        self->transportConnected_ = connected;
        const auto epoch = ++self->transportEpoch_;
        QMetaObject::invokeMethod(self, [guard = self, connected, epoch] {
            auto *self = guard.data();
            if (!self) return;
            {
                std::lock_guard<std::mutex> lock(self->recordsMutex_);
                if (self->transportEpoch_ != epoch) return;
            }
            self->connectionEpoch_ = epoch;
            self->connected_ = connected;
            self->connection_->setText(connected ? QStringLiteral("● 已连接") : QStringLiteral("● 连接断开 / 重试中"));
            self->connection_->setProperty("up", connected);
            self->connection_->style()->unpolish(self->connection_);
            self->connection_->style()->polish(self->connection_);
            const QString status = connected ? QStringLiteral("等待当前连接更新") : QStringLiteral("连接断开");
            self->dataStatus_->setText(connected ? QStringLiteral("等待比赛首包") : QStringLiteral("连接断开，等待新数据"));
            self->maxHealthAt_.fill(-1);
            self->maxHealth_.fill(0);
            self->observedRobotMax_.fill(0);
            self->observedBaseMax_ = 0;
            self->observedOutpostMax_ = 0;
            self->currentStage_ = -1;
            self->currentRound_ = -1;
            self->previousRoundDynamicCount_ = 0;
            self->lastSelfHp_ = -1;
            self->lastAmmo_ = -1;
            self->ownStaticStatus_ = {};
            self->wasDead_ = false;
            self->lowHpAlerted_ = false;
            self->lastRuneStatus_ = -1;
            self->lastDartOpen_ = -1;
            self->lastModuleStates_.fill(-1);
            self->ownBuffs_.clear();
            if (self->deathOverlay_) self->deathOverlay_->setState({});
            if (self->eventAlert_) self->eventAlert_->clear();
            self->syncOverlayVisibility();
            self->health_.clear();
            self->scoreRed_->setText("--");
            self->scoreBlue_->setText("--");
            self->clock_->setText("--:--");
            self->round_->setText(status);
            self->setBaseHealth(self->baseRed_, self->baseRedBar_, QStringLiteral("--"));
            self->setBaseHealth(self->baseBlue_, self->baseBlueBar_, QStringLiteral("--"));
            self->lastStage_.clear();
            self->damage_->setText(QStringLiteral("累计伤害　") + status);
            self->economy_->setText(QStringLiteral("经济数据　") + status);
            self->showHealthPlaceholder(status);
            self->position_->setText(QStringLiteral("机器人坐标：") + status);
            self->radar_->setText(QStringLiteral("雷达坐标：") + status);
            self->gameAge_.invalidate();
            self->unitAge_.invalidate();
            self->economyAge_.invalidate();
            self->map_->clearRobotPositions();
            if (self->mapHud_) self->mapHud_->clearRobotPositions();
            self->positionAge_.invalidate();
            self->radarAge_.invalidate();
            self->lastSelfHp_ = -1;
            self->refreshSummary();
            self->updateAlert();
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::GameStatus>([self, takeRecord](std::unique_ptr<rm2027::GameStatus> msg) {
        if (!self) return;
        const auto data = *msg;
        const auto record = takeRecord("GameStatus");
        const auto dynamicCount = self->latestRecord("RobotDynamicStatus").count;
        QMetaObject::invokeMethod(self, [self, data, record, dynamicCount] {
            if (!self || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("GameStatus")) return;
            const auto &fields = record.fields;
            self->scoreRed_->setText(fieldValue(fields, "redScore")); self->scoreBlue_->setText(fieldValue(fields, "blueScore"));
            const int stageVal = fields.contains("currentStage") ? fields.value("currentStage").toInt(-1) : -1;
            const int roundVal = fields.contains("currentRound") ? fields.value("currentRound").toInt(-1) : -1;
            if ((stageVal >= 0 && stageVal <= 3 && self->currentStage_ >= 4) ||
                (roundVal > 0 && self->currentRound_ > 0 && roundVal != self->currentRound_)) {
                self->observedRobotMax_.fill(0);
                self->observedBaseMax_ = 0;
                self->observedOutpostMax_ = 0;
                self->previousRoundDynamicCount_ = dynamicCount;
                self->lastAmmo_ = -1;
                self->lastSelfHp_ = -1;
                self->ownStaticStatus_ = {};
            }
            if (stageVal >= 0) self->currentStage_ = stageVal;
            if (roundVal > 0) self->currentRound_ = roundVal;
            self->round_->setText(QStringLiteral("第 %1 / %2 局 · %3%4").arg(fieldValue(fields, "currentRound"), fieldValue(fields, "totalRounds"), stageText(fields), fields.contains("isPaused") && data.is_paused ? QStringLiteral(" · 暂停") : QString()));
            if (fields.contains("currentStage")) {
                const QString stage = self->round_->text();
                if (stage != self->lastStage_) {
                    self->lastStage_ = stage;
                    const bool stageBanner = (stageVal == 3 || stageVal == 4 || stageVal == 5);
                    const QColor col = stageVal == 4 ? QColor("#5ce6a0") : stageVal == 5 ? ui_theme::kGoldLight : ui_theme::kCyan;
                    self->addEvent(stage, stageBanner, QStringLiteral("阶段"), col);
                }
            }
            self->clock_->setText(fields.contains("stageCountdownSec") ? timeText(data.stage_countdown_sec) : QStringLiteral("--:--")); self->gameAge_.restart(); self->dataStatus_->setText(QStringLiteral("比赛状态已更新"));
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::GlobalUnitStatus>([self, takeRecord](std::unique_ptr<rm2027::GlobalUnitStatus> msg) {
        if (!self) return;
        const auto data = *msg;
        const auto record = takeRecord("GlobalUnitStatus");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("GlobalUnitStatus")) return;
            const auto &fields = record.fields;
            if (self->ownSide_ >= 0) {
                const QString allyText = fieldValue(fields, "baseHealth");
                const QString enemyText = fieldValue(fields, "enemyBaseHealth");
                bool okA = false, okE = false;
                const uint valA = allyText.toUInt(&okA);
                const uint valE = enemyText.toUInt(&okE);
                if (okA) self->resolvedBaseMax(valA);
                if (okE) self->resolvedBaseMax(valE);
                self->setBaseHealth(self->baseRed_, self->baseRedBar_, self->ownSide_ == 0 ? allyText : enemyText);
                self->setBaseHealth(self->baseBlue_, self->baseBlueBar_, self->ownSide_ == 0 ? enemyText : allyText);
            }
            self->damage_->setText(QStringLiteral("控制度 %3 / %4　·　累计伤害 %1 / %2").arg(fieldValue(fields, "totalDamageAlly"), fieldValue(fields, "totalDamageEnemy")).arg(fieldValue(fields, "totalCPAlly"), fieldValue(fields, "totalCPEnemy")));
            self->health_ = data.robot_health;
            if (self->health_.size() == 8) {
                const bool preMatch = self->currentStage_ >= 0 && self->currentStage_ <= 3;
                for (size_t i = 0; i < 8; ++i) {
                    const uint32_t hp = self->health_[i];
                    if (hp > 5000u) continue;
                    if (preMatch) {
                        if (hp > 0) self->observedRobotMax_[i] = hp;
                    } else {
                        self->observedRobotMax_[i] = qMax(self->observedRobotMax_[i], hp);
                    }
                }
            }
            self->showHealth(self->health_);
            self->unitAge_.restart();
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::GlobalLogisticsStatus>([self, takeRecord](std::unique_ptr<rm2027::GlobalLogisticsStatus>) {
        if (!self) return;
        const auto record = takeRecord("GlobalLogisticsStatus");
        QMetaObject::invokeMethod(self, [self, record] { if (!self || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("GlobalLogisticsStatus")) return; const auto &fields = record.fields; self->economy_->setText(QStringLiteral("剩余经济 %1　/　科技等级 %2").arg(fieldValue(fields, "remainingEconomy"), fieldValue(fields, "techLevel"))); self->economyAge_.restart(); }, Qt::QueuedConnection);
    });
    client_->on<rm2027::RobotStaticStatus>([self, takeRecord](std::unique_ptr<rm2027::RobotStaticStatus> msg) {
        if (!self) return;
        const auto data = *msg;
        const auto record = takeRecord("RobotStaticStatus");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("RobotStaticStatus") || self->ownSide_ < 0) return;
            const auto &fields = record.fields;
            // 同一主题会轮流上报多台机器人，不能用最后一台的冷却参数。
            if (!fields.contains("robotId") || data.robot_id == self->number_ + self->ownSide_ * 100u)
                self->ownStaticStatus_ = record;
            if (!fields.contains("robotId")) return;
            const int ids[] = {1, 3, 4, 7};
            const int side = data.robot_id >= 100 ? 1 : 0;
            const int number = side ? static_cast<int>(data.robot_id) - 100 : static_cast<int>(data.robot_id);
            for (int i = 0; i < 4; ++i) {
                if (number != ids[i] || data.robot_id != static_cast<uint32_t>(number + side * 100)) continue;
                const int index = (side == self->ownSide_ ? 0 : 4) + i;
                self->maxHealth_[index] = data.max_health;
                self->maxHealthAt_[index] = fields.contains("maxHealth") && data.max_health > 0 ? self->maxClock_.elapsed() : -1;
                if (!self->health_.empty()) self->showHealth(self->health_);
                break;
            }
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::Event>([self, takeRecord](std::unique_ptr<rm2027::Event>) {
        if (!self) return;
        const auto record = takeRecord("Event");
        QMetaObject::invokeMethod(self, [self, record] {
            if (!self || !self->isCurrent(record) || !record.error.empty()) return;
            const auto &fields = record.fields;
            const int eventId = fields.value(QStringLiteral("eventId")).toInt(-1);
            const QString param = fieldValue(fields, "param");
            bool showBanner = false;
            QString tag;
            QColor accent;
            const QString text = formatEventText(eventId, param, self->ownSide_, &showBanner, &tag, &accent);
            self->addEvent(text, showBanner, tag, accent);
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::RobotPosition>([self, takeRecord](std::unique_ptr<rm2027::RobotPosition>) {
        if (!self) return;
        const auto record = takeRecord("RobotPosition");
        QMetaObject::invokeMethod(self, [self, record] {
            if (!self || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("RobotPosition")) return;
            const auto &fields = record.fields;
            self->position_->setText(QStringLiteral("机器人 %1：X %2　Y %3　Z %4　朝向 %5（原始值）")
                .arg(fieldValue(fields, "robotId"), fieldValue(fields, "x"), fieldValue(fields, "y"), fieldValue(fields, "z"), fieldValue(fields, "yaw")));
            self->positionAge_.restart();
            if (self->connected_ &&
                fields.value("robotId").isDouble() && fields.value("x").isDouble() && fields.value("y").isDouble()) {
                // 协议 0x0203：坐标为米，原点在红方补给站一角，X 向蓝方（场地 28m×15m）。
                // demo 服务器直接发 0~1 归一化值，这里按量级自动判断。
                qreal x = fields.value("x").toDouble();
                qreal y = fields.value("y").toDouble();
                if (x > 1.5 || y > 1.5) { x = field::normX(x); y = field::normY(y); }
                if (x >= 0 && x <= 1 && y >= 0 && y <= 1) {
                    const uint robotId = static_cast<uint>(fields.value("robotId").toDouble());
                    const QPointF pos(x, y);
                    const qreal yaw = fields.value("yaw").isDouble() ? fields.value("yaw").toDouble() : qQNaN();
                    self->map_->setRobotPosition(robotId, pos, yaw);
                    if (self->mapHud_) self->mapHud_->setRobotPosition(robotId, pos, yaw);
                }
            }
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::RadarInfoToClient>([self, takeRecord](std::unique_ptr<rm2027::RadarInfoToClient> msg) {
        if (!self) return;
        const auto data = *msg;
        const auto record = takeRecord("RadarInfoToClient");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("RadarInfoToClient")) return;
            const auto &fields = record.fields;
            if (data.radar_single_robot_info.size() != 8) {
                self->radar_->setText(QStringLiteral("雷达数据长度异常：%1（预期 8）").arg(data.radar_single_robot_info.size()));
                self->radarAge_.invalidate(); return;
            }
            QStringList rows;
            const int ids[] = {1, 3, 4, 7};
            const auto original = fields.value("radarSingleRobotInfo").toArray();
            if (original.size() != 8 && original.size() != 24) {
                self->radar_->setText(QStringLiteral("雷达原始字段不可用，请检查线格式"));
                self->radarAge_.invalidate(); return;
            }
            for (int i = 0; i < 8; ++i) {
                const auto &p = data.radar_single_robot_info[static_cast<size_t>(i)];
                const auto item = i < original.size() ? original.at(i) : QJsonValue();
                const auto nested = item.toObject();
                const QString x = item.isObject() ? fieldValue(nested, "targetPosX") : QString::number(p.target_pos_x);
                const QString y = item.isObject() ? fieldValue(nested, "targetPosY") : QString::number(p.target_pos_y);
                rows << QStringLiteral("%1%2: %3,%4").arg(i < 4 ? QStringLiteral("敌") : QStringLiteral("我"))
                    .arg(ids[i % 4]).arg(x, y);
                // §2.2.19 雷达坐标固定使用厘米，缺少任一坐标时不更新位置。
                const bool complete = !item.isObject() ||
                    (nested.contains("targetPosX") && nested.contains("targetPosY"));
                if (self->connected_ && self->ownSide_ >= 0 && complete && (p.target_pos_x > 0 || p.target_pos_y > 0)) {
                    const qreal rx = field::normX(p.target_pos_x / 100.0);
                    const qreal ry = field::normY(p.target_pos_y / 100.0);
                    if (rx >= 0.0 && rx <= 1.0 && ry >= 0.0 && ry <= 1.0) {
                        const bool isEnemy = i < 4;
                        const int targetSide = isEnemy ? (1 - self->ownSide_) : self->ownSide_;
                        const uint rid = static_cast<uint>(ids[i % 4] + targetSide * 100);
                        self->map_->setRobotPosition(rid, QPointF(rx, ry));
                        if (self->mapHud_) self->mapHud_->setRobotPosition(rid, QPointF(rx, ry));
                    }
                }
            }
            self->radar_->setText(QStringLiteral("雷达坐标（厘米）：") + rows.join(QStringLiteral("  ")));
            self->radarAge_.restart();
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::Buff>([self, takeRecord](std::unique_ptr<rm2027::Buff> msg) {
        if (!self) return;
        const auto data = *msg;
        const auto record = takeRecord("Buff");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("Buff")) return;
            const uint ownId = self->number_ > 0 && self->ownSide_ >= 0
                ? self->number_ + static_cast<uint>(self->ownSide_) * 100u
                : 0u;
            const bool isOwn = data.robot_id == 0
                || (ownId > 0 && data.robot_id == ownId)
                || (self->ownSide_ < 0 && self->number_ > 0 && data.robot_id % 100 == self->number_);
            if (!isOwn) return;
            if (data.buff_level == 0 || data.buff_left_time == 0) {
                self->ownBuffs_.erase(static_cast<int>(data.buff_type));
            } else {
                self->ownBuffs_[static_cast<int>(data.buff_type)] = ActiveBuff{
                    static_cast<int>(data.buff_type),
                    data.buff_level,
                    static_cast<int>(data.buff_left_time),
                    static_cast<int>(data.buff_max_time),
                    record.receivedTick
                };
            }
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::PenaltyInfo>([self, takeRecord](std::unique_ptr<rm2027::PenaltyInfo>) {
        if (!self) return;
        const auto record = takeRecord("PenaltyInfo");
        QMetaObject::invokeMethod(self, [self, record] {
            if (!self || !self->isCurrent(record) || !record.error.empty()) return;
            const auto &fields = record.fields;
            const int typeId = fields.value(QStringLiteral("penaltyType")).toInt(-1);
            QString typeName;
            switch (typeId) {
            case 1: typeName = QStringLiteral("黄牌警告"); break;
            case 2: typeName = QStringLiteral("双方黄牌"); break;
            case 3: typeName = QStringLiteral("红牌罚下"); break;
            case 4: typeName = QStringLiteral("超功率判罚"); break;
            case 5: typeName = QStringLiteral("超热量判罚"); break;
            case 6: typeName = QStringLiteral("超射速判罚"); break;
            default: typeName = QStringLiteral("判罚类型 %1").arg(fieldValue(fields, "penaltyType")); break;
            }
            const QString msg = QStringLiteral("%1 · 持续 %2 秒 · 累计 %3 次")
                .arg(typeName, fieldValue(fields, "penaltyEffectSec"), fieldValue(fields, "totalPenaltyNum"));
            self->addEvent(msg, true, QStringLiteral("判罚"), ui_theme::kWarn);
        }, Qt::QueuedConnection);
    });
    std::string error;
    if (!client_->start(&error)) connection_->setText(QStringLiteral("启动失败：") + QString::fromStdString(error));
    rm2027::VideoReceiverOptions videoOptions; videoOptions.port = videoPort;
    video_ = std::make_unique<rm2027::VideoReceiver>(videoOptions);
    video_->setFrameHandler([self](const rm2027::VideoFrame &) {
        if (!self) return;
        if (!self->videoPending_.exchange(true, std::memory_order_acq_rel)) {
            QMetaObject::invokeMethod(self, [self] {
                if (!self) return;
                self->videoPending_.store(false, std::memory_order_release);
                self->updateVideo();
            }, Qt::QueuedConnection);
        }
    });
    if (!video_->start(&error)) {
        videoStatus_->setText(QStringLiteral("启动失败：") + QString::fromStdString(error));
        videoLink_->setText(QStringLiteral("图传 · 启动失败"));
        videoView_->setPlaceholder(QStringLiteral("图传启动失败"));
        if (combatVideo_) combatVideo_->setPlaceholder(QStringLiteral("图传启动失败"));
    }
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &Window::updateVideo);
    timer_->start(250);
    auto *summaryTimer = new QTimer(this);
    connect(summaryTimer, &QTimer::timeout, this, [this] { markStale(); refreshSummary(); updateAlert(); });
    summaryTimer->start(200);
}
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
            if (v == 1) return QStringLiteral("己方完全控制");
            if (v == 2) return QStringLiteral("敌方临时控制");
        }
        return p.isEmpty() ? QStringLiteral("状态变更") : p;
    };

    switch (eventId) {
    case 1: {
        banner = true;
        bannerTag = QStringLiteral("击杀");
        const QStringList parts = cleanParam.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            bool okK = false, okV = false;
            const uint32_t killer = parts.at(0).trimmed().toUInt(&okK);
            const uint32_t victim = parts.at(1).trimmed().toUInt(&okV);
            const int victimSide = victim >= 100 ? 1 : 0;
            col = (okV && ownSide >= 0 && victimSide == ownSide) ? ui_theme::kWarn : ui_theme::kGreen;
            text = QStringLiteral("%1 击毁了 %2")
                .arg(okK ? formatRobotId(killer, ownSide) : parts.at(0),
                     okV ? formatRobotId(victim, ownSide) : parts.at(1));
        } else {
            bool ok = false;
            const uint32_t v = cleanParam.toUInt(&ok);
            text = QStringLiteral("单位被击毁：%1").arg(ok ? formatRobotId(v, ownSide) : cleanParam);
            col = ui_theme::kGoldLight;
        }
        break;
    }
    case 2:
        banner = true;
        bannerTag = QStringLiteral("前哨");
        col = ui_theme::kGoldLight;
        text = cleanParam.isEmpty() ? QStringLiteral("前哨站已被摧毁")
                                    : QStringLiteral("前哨站已被摧毁（%1）").arg(cleanParam);
        break;
    case 3:
        banner = false;
        bannerTag = QStringLiteral("机关");
        col = ui_theme::kCyan;
        text = QStringLiteral("能量机关灯臂点亮（参数 %1）").arg(cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        break;
    case 4:
        banner = true;
        bannerTag = QStringLiteral("机关");
        col = ui_theme::kGreen;
        text = QStringLiteral("能量机关已激活（参数 %1）").arg(cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        break;
    // 阵地控制变更仅保留在底部消息流，不触发顶部横幅
    case 5:
        banner = false;
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(false, QStringLiteral("前哨阵地"), ownSide), ctrlLabel(cleanParam, false));
        break;
    case 6:
        banner = false;
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(true, QStringLiteral("前哨阵地"), ownSide), ctrlLabel(cleanParam, false));
        break;
    case 7:
        banner = false;
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(false, QStringLiteral("基地阵地"), ownSide), ctrlLabel(cleanParam, true));
        break;
    case 8:
        banner = false;
        text = QStringLiteral("%1控制变更：%2").arg(zoneName(true, QStringLiteral("基地阵地"), ownSide), ctrlLabel(cleanParam, true));
        break;
    case 9:
        banner = true;
        bannerTag = QStringLiteral("飞镖");
        col = ui_theme::kGoldLight;
        text = QStringLiteral("飞镖命中目标（%1）").arg(cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        break;
    case 10:
        banner = cleanParam == QStringLiteral("1");
        bannerTag = QStringLiteral("飞镖");
        col = ui_theme::kCyan;
        text = cleanParam == QStringLiteral("1")
            ? QStringLiteral("飞镖发射井闸门已开启")
            : QStringLiteral("飞镖闸门状态变化（%1）").arg(cleanParam.isEmpty() ? QStringLiteral("--") : cleanParam);
        break;
    case 11:
        banner = true;
        bannerTag = QStringLiteral("警报");
        col = ui_theme::kWarn;
        text = cleanParam.isEmpty() ? QStringLiteral("基地正在遭受攻击")
                                    : QStringLiteral("基地遭受攻击（%1）").arg(cleanParam);
        break;
    case 12:
        banner = false;
        bannerTag = QStringLiteral("前哨");
        col = ui_theme::kGold;
        text = QStringLiteral("前哨站装甲停止旋转");
        break;
    case 13:
        banner = true;
        bannerTag = QStringLiteral("基地");
        col = ui_theme::kWarn;
        text = QStringLiteral("基地护甲已展开");
        break;
    case 14:
        banner = true;
        bannerTag = QStringLiteral("重装");
        col = ui_theme::kGoldLight;
        text = QStringLiteral("重装战亡临时激活（进入强制退出缓冲）");
        break;
    case 15:
        banner = false;
        bannerTag = QStringLiteral("装配");
        col = ui_theme::kCyan;
        text = cleanParam.isEmpty() ? QStringLiteral("战队装配结果已下发")
                                    : QStringLiteral("战队装配更新（方案 %1）").arg(cleanParam);
        break;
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

void Window::updateVideo() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!video_ || !video_->running()) {
        if (frameAge_.isValid() || !latestVideoFrame_.isNull()) {
            frameAge_.invalidate();
            latestVideoFrame_ = {};
            videoView_->setPlaceholder(QStringLiteral("图传接收已停止"));
            if (combatVideo_) combatVideo_->setPlaceholder(QStringLiteral("图传接收已停止"));
            videoLink_->setText(QStringLiteral("图传 · 已停止"));
            videoStatus_->setText(QStringLiteral("图传接收器未运行"));
            syncOverlayVisibility();
        }
        return;
    }
    rm2027::VideoFrame info;
    if (video_->getLatestFrame(&videoSequence_, &frame_, &info) && info.width > 0 && info.height > 0 &&
        info.stride >= static_cast<qint64>(info.width) * 3 &&
        frame_.size() >= static_cast<size_t>(info.stride) * info.height) {
        const QImage raw(frame_.data(), info.width, info.height, info.stride, QImage::Format_BGR888);
        const QImage owned = raw.convertToFormat(QImage::Format_RGB32);
        if (!owned.isNull()) {
            const bool hadFrame = frameAge_.isValid();
            latestVideoFrame_ = owned;
            const bool combatActive = !mainStack_ || mainStack_->currentWidget() == combat_;
            if (combatVideo_ && combatActive) combatVideo_->setFrame(owned);
            if (videoView_ && !combatActive) videoView_->setFrame(owned);
            frameAge_.restart();
            gotVideo_ = true;
            if (!hadFrame) syncOverlayVisibility();
            const auto vs = video_->stats();
            const double fps = vs.decodeFps > 0.5 ? vs.decodeFps
                : (combatVideo_ && combatVideo_->videoFps() > 0.5 ? combatVideo_->videoFps() : videoView_->videoFps());
            if (vs.waitingKeyframe) {
                videoLink_->setText(QStringLiteral("图传 · 重同步"));
                videoStatus_->setText(QStringLiteral("等待关键帧 · %1 × %2").arg(info.width).arg(info.height));
            } else {
                videoLink_->setText(QStringLiteral("图传 · 正常"));
                QString st = QStringLiteral("接收中 · %1 × %2").arg(info.width).arg(info.height);
                if (fps > 0.5) st += QStringLiteral(" · %1 FPS").arg(qRound(fps));
                if (vs.rxMbps >= 0.05) st += QStringLiteral(" · %1 Mbps").arg(vs.rxMbps, 0, 'f', 1);
                videoStatus_->setText(st);
            }
            return;
        }
    }
    const auto vs = video_->stats();
    if (frameAge_.isValid() && frameAge_.elapsed() > 2000) {
        latestVideoFrame_ = {};
        videoView_->setPlaceholder(QStringLiteral("图传已中断"));
        if (combatVideo_) combatVideo_->setPlaceholder(QStringLiteral("图传已中断"));
        videoLink_->setText(QStringLiteral("图传 · 中断"));
        videoStatus_->setText(QStringLiteral("等待恢复"));
        frameAge_.invalidate();
        syncOverlayVisibility();
    } else if (!frameAge_.isValid() && vs.decodeErrors > 0) {
        videoStatus_->setText(QStringLiteral("图传解码错误（%1），等待关键帧").arg(vs.decodeErrors));
        videoLink_->setText(QStringLiteral("图传 · 解码异常"));
    }
}

Window::MessageRecord Window::recordRaw(const std::string &topic, const std::string &payload) {
    MessageRecord record;
    {
        std::lock_guard<std::mutex> lock(recordsMutex_);
        if (!transportConnected_) return {};
        record.connectionEpoch = transportEpoch_;
    }
    record.receivedTick = monotonicMs();
    record.receivedAt = QDateTime::currentMSecsSinceEpoch();
    const auto *desc = rm2027::findMessage(topic);
    if (!desc) return {};
    const auto proto = rm2027::decodeMessage(rm2027::wireDescriptor(*desc), payload.data(), payload.size(), &record.error);
    if (proto) {
        google::protobuf::util::JsonPrintOptions options;
        options.always_print_primitive_fields = false;
        std::string json;
        const auto status = google::protobuf::util::MessageToJsonString(*proto, &json, options);
        if (!status.ok()) {
            record.error = status.ToString();
        } else {
            QJsonParseError error;
            const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(json), &error);
            if (error.error != QJsonParseError::NoError || !document.isObject())
                record.error = error.errorString().toStdString();
            else
                record.fields = document.object();
        }
    }
    {
        std::lock_guard<std::mutex> lock(recordsMutex_);
        if (!transportConnected_ || transportEpoch_ != record.connectionEpoch) return {};
        auto &stored = records_[topic];
        record.count = stored.count + 1;
        stored = record;
    }
    // Only the raw callback updates counters, and UI refreshes are coalesced.
    if (!refreshPending_.exchange(true, std::memory_order_acq_rel)) {
        QPointer<Window> self(this);
        QMetaObject::invokeMethod(this, [self] {
            if (!self) return;
            self->refreshPending_.store(false, std::memory_order_release);
            self->markStale();
            self->refreshSummary();
            self->updateAlert();
        }, Qt::QueuedConnection);
    }
    return record;
}

Window::MessageRecord Window::latestRecord(const std::string &topic) {
    std::lock_guard<std::mutex> lock(recordsMutex_);
    const auto it = records_.find(topic);
    return it == records_.end() ? MessageRecord{} : it->second;
}

bool Window::isCurrent(const MessageRecord &record) {
    std::lock_guard<std::mutex> lock(recordsMutex_);
    return connected_ && transportConnected_ && record.count > 0 &&
           connectionEpoch_ == transportEpoch_ && record.connectionEpoch == connectionEpoch_;
}

QJsonObject Window::messageFields(const MessageRecord &record) {
    return record.fields;
}

QJsonObject Window::messageFields(const std::string &topic) {
    const auto record = latestRecord(topic);
    if (!isCurrent(record) || !record.error.empty() ||
        monotonicMs() - record.receivedTick > dataTimeoutMs(topic.c_str()))
        return {};
    return messageFields(record);
}
