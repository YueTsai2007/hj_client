#include "window.h"
#include "hud_helpers.h"
#include "window_helpers.h"
#include "combat_view.h"
#include "ui_theme.h"
#include "map.h"
#include "video_view.h"
#include <QJsonArray>
#include <QLabel>
#include <QThread>

int Window::hudPixels(int base) const {
    return qMax(11, qRound(base * qMax(0.82, hudScale_)));
}

void Window::updateCombatHud() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!combat_) return;
    syncOverlayVisibility();
    const bool unknownSide = ownSide_ < 0;
    const bool blue = ownSide_ == 1;
    const QColor allyColor = unknownSide ? QColor("#a6b7bd") : (blue ? ui_theme::kBlue : ui_theme::kRed);
    const QColor enemyColor = unknownSide ? QColor("#a6b7bd") : (blue ? ui_theme::kRed : ui_theme::kBlue);

    const QString allyBaseLabel = unknownSide ? QStringLiteral("己方基地") : (blue ? QStringLiteral("蓝方基地") : QStringLiteral("红方基地"));
    const QString enemyBaseLabel = unknownSide ? QStringLiteral("敌方基地") : (blue ? QStringLiteral("红方基地") : QStringLiteral("蓝方基地"));
    if (hudEnemyBigBar_) {
        const auto vs = video_ ? video_->stats() : rm2027::VideoStats{};
        const double fps = (combatVideo_ && combatVideo_->videoFps() > 0.5) ? combatVideo_->videoFps() : vs.decodeFps;
        const QString sig = connected_ ? QStringLiteral("● 裁判在线") : QStringLiteral("● 裁判离线");
        QString vid;
        if (frameAge_.isValid() && vs.waitingKeyframe) {
            vid = QStringLiteral("图传 重同步中");
        } else if (frameAge_.isValid() && fps > 0.5) {
            vid = vs.rxMbps >= 0.05
                ? QStringLiteral("图传 %1 FPS · %2M").arg(qRound(fps)).arg(vs.rxMbps, 0, 'f', 1)
                : QStringLiteral("图传 %1 FPS").arg(qRound(fps));
        } else if (frameAge_.isValid()) {
            vid = QStringLiteral("图传 接收中");
        } else if (video_ && video_->running() && vs.decodeErrors > 0) {
            vid = QStringLiteral("图传 解码异常");
        } else {
            vid = videoLink_ ? videoLink_->text() : QStringLiteral("图传待机");
        }
        hudEnemyBigBar_->setStatusBadge(sig, vid);
    }
    if (hudSelfBar_) hudSelfBar_->setAccent(allyColor);
    if (hudOutpostAllyCard_) hudOutpostAllyCard_->setAccent(allyColor);
    if (hudOutpostEnemyCard_) hudOutpostEnemyCard_->setAccent(enemyColor);

    // 基地大斜切总血条 + 护甲/防御增益与阵地控制状态
    const auto unit = messageFields("GlobalUnitStatus");
    if (hudAllyBigBar_) {
        hudAllyBigBar_->setAccent(allyColor);
        QString title = allyBaseLabel;
        const auto bs = unit.value(QStringLiteral("baseStatus"));
        const auto bc = unit.value(QStringLiteral("baseShield"));
        if (bs.isDouble()) {
            const int s = bs.toInt();
            title += s == 0 ? QStringLiteral(" · 防御100%") : s == 1 ? QStringLiteral(" · 护甲未展") : s == 2 ? QStringLiteral(" · 护甲展开") : QString();
        }
        if (bc.isDouble()) {
            const int c = bc.toInt();
            if (c == 1) title += QStringLiteral(" · 己控");
            else if (c == 2) title += QStringLiteral(" · 敌临控");
        }
        hudAllyBigBar_->setTitle(title);
    }
    if (hudEnemyBigBar_) {
        hudEnemyBigBar_->setAccent(enemyColor);
        QString title = enemyBaseLabel;
        const auto es = unit.value(QStringLiteral("enemyBaseStatus"));
        const auto ec = unit.value(QStringLiteral("enemyBaseShield"));
        if (es.isDouble()) {
            const int s = es.toInt();
            title += s == 0 ? QStringLiteral(" · 防御100%") : s == 1 ? QStringLiteral(" · 护甲未展") : s == 2 ? QStringLiteral(" · 护甲展开") : QString();
        }
        if (ec.isDouble()) {
            const int c = ec.toInt();
            if (c == 1) title += QStringLiteral(" · 敌控");
            else if (c == 2) title += QStringLiteral(" · 己临控");
        }
        hudEnemyBigBar_->setTitle(title);
    }
    const auto baseAlly = hud::number(unit, "baseHealth", QStringLiteral("--"));
    const auto baseEnemy = hud::number(unit, "enemyBaseHealth", QStringLiteral("--"));
    {
        bool okA = false, okE = false;
        const uint valA = baseAlly.toUInt(&okA);
        const uint valE = baseEnemy.toUInt(&okE);
        if (okA) resolvedBaseMax(valA);
        if (okE) resolvedBaseMax(valE);
    }
    const int baseMax = resolvedBaseMax();
    const auto updateBigBar = [baseMax](LargeSkewedHealthBar *bar, const QString &text) {
        if (!bar) return;
        bool ok = false;
        const uint v = text.toUInt(&ok);
        const bool valid = ok && baseMax > 0 && v <= static_cast<uint>(baseMax);
        bar->setHealth(text, valid ? static_cast<qreal>(v) / baseMax : 0.0, valid);
    };
    updateBigBar(hudAllyBigBar_, baseAlly);
    updateBigBar(hudEnemyBigBar_, baseEnemy);

    // 顶部战局经济 / 科技 / 加密 / 买活状态微条（突出中号关键数字）
    const auto logistics = messageFields("GlobalLogisticsStatus");
    const auto respawn = messageFields("RobotRespawnStatus");
    if (hudTacticalStrip_) {
        const auto gold = hud::number(logistics, "remainingEconomy", QStringLiteral("--"));
        const auto tech = hud::number(logistics, "techLevel", QStringLiteral("--"));
        const auto enc = hud::number(logistics, "encryptionLevel", QStringLiteral("--"));
        const auto payGold = hud::number(respawn, "goldCostForRespawn", QStringLiteral("--"));
        const auto canPay = respawn.value(QStringLiteral("canPayForRespawn"));
        const QString buyState = !canPay.isBool() ? QString()
            : canPay.toBool() ? QStringLiteral(" <span style='color:#5ce6a0;font-size:%1px'>(可买)</span>").arg(hudPixels(12))
                              : QStringLiteral(" <span style='color:#8ea3b8;font-size:%1px'>(不可买)</span>").arg(hudPixels(12));
        hudTacticalStrip_->setText(QStringLiteral(
            "<span style='color:#c6d5e3;font-size:%6px'>经济</span> <b style='color:#ffc971;font-size:%7px'>%1</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#c6d5e3;font-size:%6px'>科技</span> <b style='color:#3ce8ff;font-size:%7px'>Lv.%2</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#c6d5e3;font-size:%6px'>加密</span> <b style='color:#ffc971;font-size:%7px'>Lv.%3</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#c6d5e3;font-size:%6px'>买活</span> <b style='color:#ffc971;font-size:%7px'>%4</b>%5")
            .arg(gold, tech, enc, payGold, buyState).arg(hudPixels(12)).arg(hudPixels(17)));
    }

    // 独立前哨站血量卡 + 阵地控制状态
    const auto outpostAlly = hud::number(unit, blue ? "outpostBHealth" : "outpostRHealth", QStringLiteral("--"));
    const auto outpostEnemy = hud::number(unit, blue ? "outpostRHealth" : "outpostBHealth", QStringLiteral("--"));
    const auto outpostCtrlText = [](const QJsonValue &v) -> QString {
        if (!v.isDouble()) return {};
        switch (v.toInt()) {
        case 1: return QStringLiteral("己全控");
        case 2: return QStringLiteral("己临控");
        case 3: return QStringLiteral("敌临控");
        case 4: return QStringLiteral("敌全控");
        default: return {};
        }
    };
    const QString allyOutpostCtrl = outpostCtrlText(unit.value(QLatin1String(blue ? "outpostBStatus" : "outpostRStatus")));
    const QString enemyOutpostCtrl = outpostCtrlText(unit.value(QLatin1String(blue ? "outpostRStatus" : "outpostBStatus")));
    if (hudOutpostAllyTitle_) {
        hudOutpostAllyTitle_->setText(allyOutpostCtrl.isEmpty()
            ? QStringLiteral("己方前哨站")
            : QStringLiteral("己前哨·%1").arg(allyOutpostCtrl));
    }
    if (hudOutpostEnemyTitle_) {
        hudOutpostEnemyTitle_->setText(enemyOutpostCtrl.isEmpty()
            ? QStringLiteral("敌方前哨站")
            : QStringLiteral("%1·敌前哨").arg(enemyOutpostCtrl));
    }
    {
        bool okA = false, okE = false;
        const uint valA = outpostAlly.toUInt(&okA);
        const uint valE = outpostEnemy.toUInt(&okE);
        if (okA) resolvedOutpostMax(valA);
        if (okE) resolvedOutpostMax(valE);
    }
    const int outpostMax = resolvedOutpostMax();
    const auto updateOutpost = [&](QLabel *valueLbl, QLabel *pctLbl, TacticalBar *bar, const QString &text, const QColor &accent) {
        if (!bar || !valueLbl) return;
        bool ok = false;
        const uint v = text.toUInt(&ok);
        if (!ok || outpostMax <= 0 || v > static_cast<uint>(outpostMax)) {
            bar->setAccent(accent);
            bar->reset();
            valueLbl->setText(ok ? QStringLiteral("%1 HP").arg(v) : QStringLiteral("-- HP"));
            hud::setHudLabelColor(valueLbl, ui_theme::kTextPrimary);
            if (pctLbl) {
                pctLbl->setText(QStringLiteral("--"));
                hud::setHudLabelColor(pctLbl, ui_theme::kTextSecondary);
            }
            return;
        }
        valueLbl->setText(QStringLiteral("%1 HP").arg(v));
        if (v == 0) {
            bar->setAccent(accent);
            bar->reset();
            hud::setHudLabelColor(valueLbl, QColor("#ff7a86"));
            if (pctLbl) {
                pctLbl->setText(QStringLiteral("已击毁"));
                hud::setHudLabelColor(pctLbl, QColor("#ff7a86"));
            }
            return;
        }
        const qreal ratio = static_cast<qreal>(v) / outpostMax;
        const bool low = ratio <= 0.30;
        bar->setAccent(low ? ui_theme::kGoldLight : accent);
        bar->setRatio(ratio);
        hud::setHudLabelColor(valueLbl, low ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
        if (pctLbl) {
            pctLbl->setText(QStringLiteral("%1%").arg(qRound(ratio * 100.0)));
            hud::setHudLabelColor(pctLbl, low ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
        }
    };
    updateOutpost(hudOutpostAlly_, hudOutpostAllyPct_, hudOutpostAllyBar_, outpostAlly, allyColor);
    updateOutpost(hudOutpostEnemy_, hudOutpostEnemyPct_, hudOutpostEnemyBar_, outpostEnemy, enemyColor);

    // 计时与比分
    const auto game = messageFields("GameStatus");
    const qint64 gameAge = dataAgeMs("GameStatus");
    const bool gameStale = gameAge < 0 || gameAge > dataTimeoutMs("GameStatus");
    if (hudClock_) {
        const auto seconds = game.value(QStringLiteral("stageCountdownSec"));
        if (!gameStale && seconds.isDouble()) {
            const int total = qMax(0, seconds.toInt());
            hudClock_->setText(QStringLiteral("%1:%2").arg(total / 60, 2, 10, QLatin1Char('0')).arg(total % 60, 2, 10, QLatin1Char('0')));
        } else {
            hudClock_->setText(QStringLiteral("--:--"));
        }
    }
    hudStage_->setText(round_->text());
    hudLeftScore_->setText(blue ? scoreBlue_->text() : scoreRed_->text());
    hudRightScore_->setText(blue ? scoreRed_->text() : scoreBlue_->text());

    updateRobotHud(respawn, allyColor);
    updateSquadHud(unit, allyColor, enemyColor);
    updateMechanismHud(allyColor, enemyColor);
}

void Window::updateSquadHud(const QJsonObject &unit, const QColor &allyColor, const QColor &enemyColor) {
    // §2.2.4 血量覆盖双方，弹量仅属于己方。
    const auto bullets = unit.value(QStringLiteral("robotBullets")).toArray();
    int allyAlive = 0, enemyAlive = 0;
    const auto setSquadRow = [this, &bullets, &allyAlive, &enemyAlive](
                                 std::array<QLabel *, 4> &names,
                                 std::array<QLabel *, 4> &values,
                                 std::array<QLabel *, 4> &ammos,
                                 std::array<TacticalBar *, 4> &bars,
                                 const QColor &rowAccent,
                                 int i,
                                 int index) {
        auto *name = names[static_cast<size_t>(i)];
        auto *bar = bars[static_cast<size_t>(i)];
        auto *value = values[static_cast<size_t>(i)];
        auto *ammoLbl = ammos[static_cast<size_t>(i)];
        if (!bar || !value) return;
        const size_t idx = static_cast<size_t>(index);
        if (ammoLbl && index >= 4) ammoLbl->hide();
        if (ammoLbl && index < 4) {
            ammoLbl->setText(index < bullets.size() && bullets.at(index).isDouble()
                             ? QStringLiteral("%1发").arg(bullets.at(index).toInt())
                             : QStringLiteral("--发"));
        }
        if (idx < health_.size() && health_[idx] > 0) {
            if (index < 4) ++allyAlive; else ++enemyAlive;
        }
        if (idx >= health_.size()) {
            bar->setAccent(rowAccent);
            bar->reset();
            value->setText(QStringLiteral("--"));
            const bool selfRow = index < 4 && static_cast<int>(number_) == (index == 0 ? 1 : index == 1 ? 3 : index == 2 ? 4 : 7);
            hud::setHudLabelColor(name, selfRow ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
            hud::setHudLabelColor(value, ui_theme::kTextPrimary);
            return;
        }
        const uint32_t hpVal = health_[idx];
        const bool selfRow = index < 4 && static_cast<int>(number_) == (index == 0 ? 1 : index == 1 ? 3 : index == 2 ? 4 : 7);
        if (hpVal == 0) {
            bar->setAccent(rowAccent);
            bar->reset();
            value->setText(QStringLiteral("0"));
            hud::setHudLabelColor(name, QColor("#5f6f80"));
            hud::setHudLabelColor(value, QColor("#8d99a8"));
            return;
        }
        const uint32_t effMax = effectiveRobotMax(idx);
        if (effMax > 0) {
            const qreal ratio = static_cast<qreal>(hpVal) / effMax;
            const bool low = ratio <= 0.30;
            bar->setAccent(low ? ui_theme::kGoldLight : rowAccent);
            bar->setRatio(ratio);
            hud::setHudLabelColor(name, selfRow ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
            hud::setHudLabelColor(value, low ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
        } else {
            bar->setAccent(rowAccent);
            bar->reset();
            hud::setHudLabelColor(name, selfRow ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
            hud::setHudLabelColor(value, ui_theme::kTextPrimary);
        }
        value->setText(QString::number(hpVal));
    };
    for (int i = 0; i < 4; ++i) {
        setSquadRow(hudAllyName_, hudAllyHp_, hudAllyAmmo_, hudAllyHpBar_, allyColor, i, i);
        setSquadRow(hudEnemyName_, hudEnemyHp_, hudEnemyAmmo_, hudEnemyHpBar_, enemyColor, i, i + 4);
    }

    // 地图标记同步 + 存活数与雷达延迟
    const uint ownId = number_ > 0 ? static_cast<uint>(number_ + (ownSide_ == 1 ? 100 : 0)) : 0;
    std::vector<uint32_t> effectiveMax(8, 0);
    for (size_t i = 0; i < 8; ++i) effectiveMax[i] = effectiveRobotMax(i);
    forEachMap([&](Map *m) { m->setStatus(ownId, health_, effectiveMax); });

    if (hudLegend_) {
        const qint64 radarAge = dataAgeMs("RadarInfoToClient");
        const QString rText = radarAge < 0 ? QStringLiteral("雷达 --") : QStringLiteral("雷达 %1s 前").arg(radarAge / 1000);
        const QString counts = health_.size() == 8 ? QStringLiteral("%1:%2").arg(allyAlive).arg(enemyAlive) : QStringLiteral("--:--");
        hudLegend_->setText(QStringLiteral("存 %1 · %2 · M 缩放").arg(counts, rText));
    }

    // 更新左侧战局态势对比卡
    {
        const auto cpAllyValue = unit.value(QStringLiteral("totalCPAlly"));
        const auto cpEnemyValue = unit.value(QStringLiteral("totalCPEnemy"));
        const auto dmgAllyValue = unit.value(QStringLiteral("totalDamageAlly"));
        const auto dmgEnemyValue = unit.value(QStringLiteral("totalDamageEnemy"));
        const bool cpKnown = cpAllyValue.isDouble() && cpEnemyValue.isDouble();
        const bool damageKnown = dmgAllyValue.isDouble() && dmgEnemyValue.isDouble();
        const bool healthKnown = health_.size() == 8 && !unit.isEmpty();
        const auto cpA = static_cast<qint64>(cpAllyValue.toDouble());
        const auto cpE = static_cast<qint64>(cpEnemyValue.toDouble());
        const auto dmgA = static_cast<qint64>(dmgAllyValue.toDouble());
        const auto dmgE = static_cast<qint64>(dmgEnemyValue.toDouble());
        qint64 hpA = 0, hpE = 0;
        if (healthKnown) {
            for (size_t i = 0; i < health_.size(); ++i) (i < 4 ? hpA : hpE) += health_[i];
        }
        if (hudCpBar_) {
            hudCpBar_->setAccent(allyColor);
            if (cpKnown && cpA + cpE > 0) hudCpBar_->setRatio(static_cast<qreal>(cpA) / (cpA + cpE));
            else hudCpBar_->reset();
        }
        if (hudDmgBar_) {
            hudDmgBar_->setAccent(ui_theme::kGoldLight);
            if (damageKnown && dmgA + dmgE > 0) hudDmgBar_->setRatio(static_cast<qreal>(dmgA) / (dmgA + dmgE));
            else hudDmgBar_->reset();
        }
        if (hudTeamHpBar_) {
            hudTeamHpBar_->setAccent(ui_theme::kGreen);
            if (healthKnown && hpA + hpE > 0) hudTeamHpBar_->setRatio(static_cast<qreal>(hpA) / (hpA + hpE));
            else hudTeamHpBar_->reset();
        }
        const auto comparison = [this](bool known, qint64 ours, qint64 theirs) {
            if (!known) return QStringLiteral("--");
            const auto delta = ours - theirs;
            return QStringLiteral(
                "<b style='color:#f2f7fc;font-size:%6px'>%1</b>"
                "<span style='color:#8ea3b8;font-size:%7px'> : %2</span> &nbsp;"
                "<b style='color:%3;font-size:%6px'>(%4%5)</b>")
                .arg(ours).arg(theirs)
                .arg(delta >= 0 ? "#5ce6a0" : "#ffc971", delta > 0 ? "+" : "")
                .arg(delta).arg(hudPixels(15)).arg(hudPixels(13));
        };
        hudComparisons_[0]->setText(comparison(cpKnown, cpA, cpE));
        hudComparisons_[1]->setText(comparison(damageKnown, dmgA, dmgE));
        hudComparisons_[2]->setText(comparison(healthKnown, hpA, hpE));
    }
}

void Window::updateMechanismHud(const QColor &allyColor, const QColor &enemyColor) {
    bool needRelayout = false;

    // 更新左侧按需本机激活增益卡（无增益时自动隐藏，零占空）
    if (hudTelemetryBody_) {
        const qint64 now = monotonicMs();
        for (auto it = ownBuffs_.begin(); it != ownBuffs_.end();) {
            const qint64 ttl = qMax<qint64>(3500, static_cast<qint64>(it->second.leftSec) * 1000LL + 2500);
            if (now - it->second.tick > ttl) it = ownBuffs_.erase(it);
            else ++it;
        }
        auto buffName = [](int type) -> QString {
            switch (type) {
            case 1: return QStringLiteral("回血增益");
            case 2: return QStringLiteral("冷却加速");
            case 3: return QStringLiteral("防御增益");
            case 4: return QStringLiteral("负防御");
            case 5: return QStringLiteral("攻击增益");
            case 6: return QStringLiteral("地形跨越");
            case 7: return QStringLiteral("高地增益");
            default: return QStringLiteral("增益 #%1").arg(type);
            }
        };
        QString html = QStringLiteral("<table width='100%' cellspacing='1'>");
        int buffCount = 0;
        for (const auto &kv : ownBuffs_) {
            if (buffCount >= 3) break;
            const auto &b = kv.second;
            const qint64 elapsedSec = qMax<qint64>(0, (now - b.tick) / 1000);
            const int remSec = qMax(0, b.leftSec - static_cast<int>(elapsedSec));
            const QString col = b.type == 4 ? ui_theme::kWarn.name() : QStringLiteral("#5ce6a0");
            html += QStringLiteral(
                "<tr><td style='color:#c6d5e3;font-size:%5px'>%1</td>"
                "<td align='right'><b style='color:%2;font-size:%6px'>Lv.%3 · %4s</b></td></tr>")
                .arg(buffName(b.type), col).arg(b.level).arg(remSec).arg(hudPixels(12)).arg(hudPixels(15));
            ++buffCount;
        }
        html += QStringLiteral("</table>");
        const int oldHeight = hudTelemetryBody_->sizeHint().height();
        if (buffCount > 0) hudTelemetryBody_->setText(html);
        if (hudBuffRows_ != buffCount || hudTelemetryBody_->sizeHint().height() != oldHeight) {
            hudBuffRows_ = buffCount;
            needRelayout = true;
        }
    }

    // 更新右侧战场机制与机关卡（全中文状态语义 + 动态高度，去掉无数据空占位行）
    if (hudMechBody_) {
        const auto mech = messageFields("GlobalSpecialMechanism");
        const auto ids = mech.value(QStringLiteral("mechanismId")).toArray();
        const auto times = mech.value(QStringLiteral("mechanismTimeSec")).toArray();
        auto nameOf = [this](int id) -> QString {
            switch (id) {
            case 1: return QStringLiteral("己方堡垒激活");
            case 2: return QStringLiteral("敌方堡垒激活");
            case 3: return zoneName(false, QStringLiteral("前哨阵地"), ownSide_);
            case 4: return zoneName(true, QStringLiteral("前哨阵地"), ownSide_);
            case 5: return zoneName(false, QStringLiteral("基地阵地"), ownSide_);
            case 6: return zoneName(true, QStringLiteral("基地阵地"), ownSide_);
            default: return QString();
            }
        };
        QString html = QStringLiteral("<table width='100%' cellspacing='1'>");
        int count = 0;
        for (int i = 0; i < ids.size() && i < times.size(); ++i) {
            const int id = ids.at(i).toInt();
            const int sec = times.at(i).toInt();
            const QString nm = nameOf(id);
            if (nm.isEmpty()) continue;
            QString val;
            if (id >= 3) {
                const QString col = sec > 0 ? allyColor.name() : sec < 0 ? enemyColor.name() : QStringLiteral("#c6d5e3");
                const QString dir = sec > 0 ? QStringLiteral("己方推进") : sec < 0 ? QStringLiteral("敌方推进") : QStringLiteral("僵持");
                val = QStringLiteral("<b style='color:%1;font-size:%4px'>%2 %3s</b>").arg(col, dir).arg(qAbs(sec)).arg(hudPixels(15));
            } else {
                val = QStringLiteral("<b style='color:#ffc971;font-size:%2px'>%1s</b>").arg(sec).arg(hudPixels(15));
            }
            html += QStringLiteral("<tr><td style='color:#ffc971;font-size:%3px'>▍ %1</td><td align='right'>%2</td></tr>").arg(nm, val).arg(hudPixels(12));
            ++count;
        }
        const auto coreObj = messageFields("TechCoreMotionStateSync");
        const auto runeObj = messageFields("RuneStatusSync");
        QString coreLabel = QStringLiteral("--");
        if (coreObj.value(QStringLiteral("basicState")).isDouble()) {
            const int st = coreObj.value(QStringLiteral("basicState")).toInt();
            switch (st) {
            case 0: coreLabel = QStringLiteral("待机"); break;
            case 1: coreLabel = QStringLiteral("未装配"); break;
            case 2: coreLabel = QStringLiteral("装配准备"); break;
            case 3: coreLabel = QStringLiteral("装配中"); break;
            case 4: coreLabel = QStringLiteral("装配完成"); break;
            default: coreLabel = QStringLiteral("状态 %1").arg(st); break;
            }
            const int rem = coreObj.value(QStringLiteral("remainTimeAll")).toInt(0);
            if (rem > 0) coreLabel += QStringLiteral(" · %1s").arg(rem);
        }
        QString runeLabel = QStringLiteral("--");
        if (runeObj.value(QStringLiteral("runeStatus")).isDouble()) {
            const int st = runeObj.value(QStringLiteral("runeStatus")).toInt();
            switch (st) {
            case 0:
            case 1: runeLabel = QStringLiteral("未激活"); break;
            case 2: runeLabel = QStringLiteral("可激活"); break;
            case 3: runeLabel = QStringLiteral("已激活"); break;
            default: runeLabel = QStringLiteral("状态 %1").arg(st); break;
            }
            const int arms = runeObj.value(QStringLiteral("activatedArms")).toInt(0);
            if (arms > 0) runeLabel += QStringLiteral(" (%1臂)").arg(arms);
            if (st != lastRuneStatus_ && (st >= 2 || lastRuneStatus_ >= 2)) {
                QString desc;
                QColor col = ui_theme::kCyan;
                if (st == 2) { desc = QStringLiteral("能量机关进入可激活状态"); col = ui_theme::kGoldLight; }
                else if (st == 3) { desc = QStringLiteral("能量机关已激活生效"); col = ui_theme::kGreen; }
                else { desc = QStringLiteral("能量机关恢复待机"); col = ui_theme::kCyan; }
                addEvent(desc, st == 2 || st == 3, QStringLiteral("机关"), col);
            }
            lastRuneStatus_ = st;
        }
        const auto dartObj = messageFields("DartSelectTargetStatusSync");
        if (dartObj.value(QStringLiteral("open")).isDouble()) {
            const int open = dartObj.value(QStringLiteral("open")).toInt() != 0 ? 1 : 0;
            if (open != lastDartOpen_ && (open == 1 || lastDartOpen_ == 1)) {
                const QString target = hud::number(dartObj, "targetId", QStringLiteral("--"));
                const QString msg = open == 1
                    ? QStringLiteral("飞镖发射闸门开启 · 当前目标 %1").arg(target)
                    : QStringLiteral("飞镖发射闸门已关闭");
                addEvent(msg, open == 1, QStringLiteral("飞镖"), open == 1 ? ui_theme::kGoldLight : ui_theme::kCyan);
            }
            lastDartOpen_ = open;
        }
        html += QStringLiteral(
            "<tr><td style='color:#c6d5e3;font-size:%3px'>科技核心</td><td align='right'><b style='color:#3ce8ff;font-size:%4px'>%1</b></td></tr>"
            "<tr><td style='color:#c6d5e3;font-size:%3px'>能量机关</td><td align='right'><b style='color:#ffc971;font-size:%4px'>%2</b></td></tr>"
            "</table>").arg(coreLabel, runeLabel).arg(hudPixels(12)).arg(hudPixels(15));
        const int oldHeight = hudMechBody_->sizeHint().height();
        hudMechBody_->setText(html);
        const int newMechRows = 2 + count;
        if (hudMechRows_ != newMechRows || hudMechBody_->sizeHint().height() != oldHeight) {
            hudMechRows_ = newMechRows;
            needRelayout = true;
        }
    }
    if (needRelayout && !lastHudContent_.isEmpty()) {
        layoutCombatHud(lastHudContent_);
    }
}
