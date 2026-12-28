#include "window.h"
#include "window_helpers.h"
#include "field.h"
#include "combat_view.h"
#include "ui_theme.h"
#include "brand.h"
#include "map.h"
#include <QStyle>
#include "rm2027/api/messages.h"
#include "rm2027/api/detail/registry.h"
#include "rm2027/protocol/codec.h"
#include <google/protobuf/util/json_util.h>
#include "topics.h"
#include <QDateTime>
#include <QMetaObject>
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
    if (idOk && clientId > 0 && clientId < 200) ownSide_ = clientId >= 100 ? 1 : 0;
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
    Window *self = this;
    const auto alive = alive_;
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
    client_->onRaw([self, alive, rawContext](const std::string &topic, const std::string &payload) {
        auto &context = rawContext();
        context = {};
        if (alive && alive->load(std::memory_order_acquire))
            context = {self, topic, self->recordRaw(topic, payload)};
    });
    const auto takeRecord = [self, rawContext](const char *topic) {
        auto &context = rawContext();
        if (context.owner != self || context.topic != topic)
            return MessageRecord{};
        return std::exchange(context, RawContext{}).record;
    };
    // Unhandled typed messages have already been recorded by onRaw.
    client_->onAny([rawContext](std::unique_ptr<rm2027::Message>) { rawContext() = {}; });
    client_->onConnectionChanged([self](bool connected) {
        if (!self->isAlive()) return;
        std::lock_guard<std::mutex> lock(self->recordsMutex_);
        self->transportConnected_ = connected;
        const auto epoch = ++self->transportEpoch_;
        QMetaObject::invokeMethod(self, [self, connected, epoch] {
            if (!self->isAlive()) return;
            {
                std::lock_guard<std::mutex> lock(self->recordsMutex_);
                if (self->transportEpoch_ != epoch) return;
            }
            self->applyConnectionState(connected, epoch);
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::GameStatus>([self, takeRecord](std::unique_ptr<rm2027::GameStatus> msg) {
        if (!self->isAlive()) return;
        const auto data = *msg;
        const auto record = takeRecord("GameStatus");
        const auto dynamicCount = self->latestRecord("RobotDynamicStatus").count;
        QMetaObject::invokeMethod(self, [self, data, record, dynamicCount] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("GameStatus")) return;
            const auto &fields = record.fields;
            self->scoreRed_->setText(fieldValue(fields, "redScore")); self->scoreBlue_->setText(fieldValue(fields, "blueScore"));
            const int stageVal = fields.contains("currentStage") ? fields.value("currentStage").toInt(-1) : -1;
            const int roundVal = fields.contains("currentRound") ? fields.value("currentRound").toInt(-1) : -1;
            if ((stageVal >= 0 && stageVal <= 3 && self->currentStage_ >= 4) ||
                (roundVal > 0 && self->currentRound_ > 0 && roundVal != self->currentRound_)) {
                self->resetMatchState(false);
                self->previousRoundDynamicCount_ = dynamicCount;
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
        if (!self->isAlive()) return;
        const auto data = *msg;
        const auto record = takeRecord("GlobalUnitStatus");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("GlobalUnitStatus")) return;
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
        if (!self->isAlive()) return;
        const auto record = takeRecord("GlobalLogisticsStatus");
        QMetaObject::invokeMethod(self, [self, record] { if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("GlobalLogisticsStatus")) return; const auto &fields = record.fields; self->economy_->setText(QStringLiteral("剩余经济 %1　/　科技等级 %2").arg(fieldValue(fields, "remainingEconomy"), fieldValue(fields, "techLevel"))); self->economyAge_.restart(); }, Qt::QueuedConnection);
    });
    client_->on<rm2027::RobotStaticStatus>([self, takeRecord](std::unique_ptr<rm2027::RobotStaticStatus> msg) {
        if (!self->isAlive()) return;
        const auto data = *msg;
        const auto record = takeRecord("RobotStaticStatus");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("RobotStaticStatus") || self->ownSide_ < 0) return;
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
        if (!self->isAlive()) return;
        const auto record = takeRecord("Event");
        QMetaObject::invokeMethod(self, [self, record] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty()) return;
            const auto &fields = record.fields;
            const int eventId = fields.value(QStringLiteral("eventId")).toInt(-1);
            const QString param = fields.value("param").toString();
            bool showBanner = false;
            QString tag;
            QColor accent;
            const QString text = formatEventText(eventId, param, self->ownSide_, &showBanner, &tag, &accent);
            self->addEvent(text, showBanner, tag, accent);
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::RobotPosition>([self, takeRecord](std::unique_ptr<rm2027::RobotPosition>) {
        if (!self->isAlive()) return;
        const auto record = takeRecord("RobotPosition");
        QMetaObject::invokeMethod(self, [self, record] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("RobotPosition")) return;
            const auto &fields = record.fields;
            self->position_->setText(QStringLiteral("机器人 %1：X %2　Y %3　Z %4　朝向 %5（原始值）")
                .arg(fieldValue(fields, "robotId"), fieldValue(fields, "x"), fieldValue(fields, "y"), fieldValue(fields, "z"), fieldValue(fields, "yaw")));
            self->positionAge_.restart();
            if (self->connected_ &&
                fields.value("robotId").isDouble() && fields.value("x").isDouble() && fields.value("y").isDouble()) {
                // 协议 0x0203：坐标为米，原点在红方补给站一角，X 向蓝方（场地 28m×15m）。
                qreal x = 0, y = 0;
                if (field::toNormalized(fields.value("x").toDouble(), fields.value("y").toDouble(), &x, &y)) {
                    const uint robotId = static_cast<uint>(fields.value("robotId").toDouble());
                    const QPointF pos(x, y);
                    const qreal yaw = fields.value("yaw").isDouble() ? fields.value("yaw").toDouble() : qQNaN();
                    self->forEachMap([&](Map *map) { map->setRobotPosition(robotId, pos, yaw); });
                }
            }
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::RadarInfoToClient>([self, takeRecord](std::unique_ptr<rm2027::RadarInfoToClient> msg) {
        if (!self->isAlive()) return;
        const auto data = *msg;
        const auto record = takeRecord("RadarInfoToClient");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("RadarInfoToClient")) return;
            const auto &fields = record.fields;
            if (record.radarFormatEpoch != self->radarFormatEpoch_) return;
            if (data.radar_single_robot_info.empty()) {
                self->forEachMap([](Map *map) { map->clearRadarPositions(); });
                self->radar_->setText(QStringLiteral("雷达坐标：--"));
                self->radarAge_.invalidate();
                return;
            }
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
                        self->forEachMap([&](Map *map) { map->setRadarPosition(rid, QPointF(rx, ry)); });
                    }
                }
            }
            self->radar_->setText(QStringLiteral("雷达坐标（厘米）：") + rows.join(QStringLiteral("  ")));
            self->radarAge_.restart();
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::Buff>([self, takeRecord](std::unique_ptr<rm2027::Buff> msg) {
        if (!self->isAlive()) return;
        const auto data = *msg;
        const auto record = takeRecord("Buff");
        QMetaObject::invokeMethod(self, [self, data, record] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty() || monotonicMs() - record.receivedTick > self->dataTimeoutMs("Buff")) return;
            const uint ownId = self->number_ > 0 && self->ownSide_ >= 0
                ? self->number_ + static_cast<uint>(self->ownSide_) * 100u
                : 0u;
            const bool isOwn = data.robot_id == 0
                || (ownId > 0 && data.robot_id == ownId)
                || (self->ownSide_ < 0 && self->number_ > 0 && data.robot_id % 100 == self->number_);
            if (!isOwn) return;
            if (!record.fields.contains("buffType") || data.buff_type < 1 || data.buff_type > 7) return;
            const bool hasLevel = record.fields.contains("buffLevel");
            const bool hasTime = record.fields.contains("buffLeftTime");
            if ((hasLevel && data.buff_level == 0 && data.buff_type != 6) || (hasTime && data.buff_left_time == 0)) {
                self->ownBuffs_.erase(static_cast<int>(data.buff_type));
            } else if (hasLevel && hasTime) {
                self->ownBuffs_[static_cast<int>(data.buff_type)] = ActiveBuff{
                    static_cast<int>(data.buff_type),
                    data.buff_level,
                    data.buff_left_time,
                    record.receivedTick
                };
            }
        }, Qt::QueuedConnection);
    });
    client_->on<rm2027::PenaltyInfo>([self, takeRecord](std::unique_ptr<rm2027::PenaltyInfo>) {
        if (!self->isAlive()) return;
        const auto record = takeRecord("PenaltyInfo");
        QMetaObject::invokeMethod(self, [self, record] {
            if (!self->isAlive() || !self->isCurrent(record) || !record.error.empty()) return;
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
    startVideo(videoPort);
    auto *summaryTimer = new QTimer(this);
    connect(summaryTimer, &QTimer::timeout, this, [this] { markStale(); refreshSummary(); updateAlert(); });
    summaryTimer->start(200);
}

void Window::applyConnectionState(bool connected, uint64_t epoch) {
    connectionEpoch_ = epoch;
    connected_ = connected;
    connection_->setText(connected ? QStringLiteral("● 已连接") : QStringLiteral("● 连接断开 / 重试中"));
    connection_->setProperty("up", connected);
    connection_->style()->unpolish(connection_);
    connection_->style()->polish(connection_);
    const QString status = connected ? QStringLiteral("等待当前连接更新") : QStringLiteral("连接断开");
    dataStatus_->setText(connected ? QStringLiteral("等待比赛首包") : QStringLiteral("连接断开，等待新数据"));
    resetMatchState(true);
    scoreRed_->setText("--");
    scoreBlue_->setText("--");
    clock_->setText("--:--");
    round_->setText(status);
    setBaseHealth(baseRed_, baseRedBar_, QStringLiteral("--"));
    setBaseHealth(baseBlue_, baseBlueBar_, QStringLiteral("--"));
    damage_->setText(QStringLiteral("累计伤害　") + status);
    economy_->setText(QStringLiteral("经济数据　") + status);
    showHealthPlaceholder(status);
    position_->setText(QStringLiteral("机器人坐标：") + status);
    radar_->setText(QStringLiteral("雷达坐标：") + status);
    refreshSummary();
    updateAlert();
}

Window::MessageRecord Window::recordRaw(const std::string &topic, const std::string &payload) {
    MessageRecord record;
    {
        std::lock_guard<std::mutex> lock(recordsMutex_);
        if (!transportConnected_) return {};
        record.connectionEpoch = transportEpoch_;
        if (topic == "RadarInfoToClient") record.radarFormatEpoch = radarFormatEpoch_;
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
        if (topic == "RadarInfoToClient" && record.radarFormatEpoch != radarFormatEpoch_) return {};
        auto &stored = records_[topic];
        record.count = stored.count + 1;
        stored = record;
    }
    // Only the raw callback updates counters, and UI refreshes are coalesced.
    if (!isAlive()) return record;
    if (!refreshPending_.exchange(true, std::memory_order_acq_rel)) {
        QMetaObject::invokeMethod(this, [this] {
            if (!isAlive()) return;
            refreshPending_.store(false, std::memory_order_release);
            markStale();
            refreshSummary();
            updateAlert();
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
