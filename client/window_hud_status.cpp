#include "window.h"
#include "window_helpers.h"
#include "combat_view.h"
#include "ui_theme.h"
#include "map.h"
#include "video_view.h"
#include <QJsonArray>
#include <QLabel>
#include <QThread>

void Window::updateCombatHud() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!combat_) return;
    syncOverlayVisibility();
    const auto number = [](const QJsonObject &object, const char *key, const QString &fallback) {
        const auto value = object.value(QLatin1String(key));
        if (value.isDouble()) return QString::number(value.toDouble(), 'g', 15);
        return value.isString() ? value.toString() : fallback;
    };
    const bool unknownSide = ownSide_ < 0;
    const bool blue = ownSide_ == 1;
    const QColor allyColor = unknownSide ? QColor("#a6b7bd") : (blue ? ui_theme::kBlue : ui_theme::kRed);
    const QColor enemyColor = unknownSide ? QColor("#a6b7bd") : (blue ? ui_theme::kRed : ui_theme::kBlue);

    const auto freshFields = [this](const char *topic) -> QJsonObject {
        const qint64 age = dataAgeMs(topic);
        if (age < 0 || age > dataTimeoutMs(topic)) return {};
        return messageFields(topic);
    };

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
    const auto setHudLabelColor = [](QLabel *lbl, const QColor &c) {
        if (!lbl) return;
        const QString hex = c.name();
        if (lbl->property("hudColor").toString() == hex) return;
        lbl->setProperty("hudColor", hex);
        const int px = lbl->font().pixelSize() > 0 ? lbl->font().pixelSize() : 14;
        lbl->setStyleSheet(QStringLiteral("color:%1;background:transparent;font-size:%2px;").arg(hex).arg(px));
    };

    // 基地大斜切总血条 + 护甲/防御增益与阵地控制状态
    const auto unit = freshFields("GlobalUnitStatus");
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
    const auto baseAlly = number(unit, "baseHealth", QStringLiteral("--"));
    const auto baseEnemy = number(unit, "enemyBaseHealth", QStringLiteral("--"));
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

    const auto px = [this](int base) { return qMax(11, qRound(base * qMax(0.82, hudScale_))); };
    // 顶部战局经济 / 科技 / 加密 / 买活状态微条（突出中号关键数字）
    const auto logistics = freshFields("GlobalLogisticsStatus");
    const auto respawn = freshFields("RobotRespawnStatus");
    if (hudTacticalStrip_) {
        const auto gold = number(logistics, "remainingEconomy", QStringLiteral("--"));
        const auto tech = number(logistics, "techLevel", QStringLiteral("--"));
        const auto enc = number(logistics, "encryptionLevel", QStringLiteral("--"));
        const auto payGold = number(respawn, "goldCostForRespawn", QStringLiteral("--"));
        const auto canPay = respawn.value(QStringLiteral("canPayForRespawn"));
        const QString buyState = !canPay.isBool() ? QString()
            : canPay.toBool() ? QStringLiteral(" <span style='color:#5ce6a0;font-size:%1px'>(可买)</span>").arg(px(12))
                              : QStringLiteral(" <span style='color:#8ea3b8;font-size:%1px'>(不可买)</span>").arg(px(12));
        hudTacticalStrip_->setText(QStringLiteral(
            "<span style='color:#c6d5e3;font-size:%6px'>经济</span> <b style='color:#ffc971;font-size:%7px'>%1</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#c6d5e3;font-size:%6px'>科技</span> <b style='color:#3ce8ff;font-size:%7px'>Lv.%2</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#c6d5e3;font-size:%6px'>加密</span> <b style='color:#ffc971;font-size:%7px'>Lv.%3</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#c6d5e3;font-size:%6px'>买活</span> <b style='color:#ffc971;font-size:%7px'>%4</b>%5")
            .arg(gold, tech, enc, payGold, buyState).arg(px(12)).arg(px(17)));
    }

    // 独立前哨站血量卡 + 阵地控制状态
    const auto outpostAlly = number(unit, blue ? "outpostBHealth" : "outpostRHealth", QStringLiteral("--"));
    const auto outpostEnemy = number(unit, blue ? "outpostRHealth" : "outpostBHealth", QStringLiteral("--"));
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
            setHudLabelColor(valueLbl, ui_theme::kTextPrimary);
            if (pctLbl) {
                pctLbl->setText(QStringLiteral("--"));
                setHudLabelColor(pctLbl, ui_theme::kTextSecondary);
            }
            return;
        }
        valueLbl->setText(QStringLiteral("%1 HP").arg(v));
        if (v == 0) {
            bar->setAccent(accent);
            bar->reset();
            setHudLabelColor(valueLbl, QColor("#ff7a86"));
            if (pctLbl) {
                pctLbl->setText(QStringLiteral("已击毁"));
                setHudLabelColor(pctLbl, QColor("#ff7a86"));
            }
            return;
        }
        const qreal ratio = static_cast<qreal>(v) / outpostMax;
        const bool low = ratio <= 0.30;
        bar->setAccent(low ? ui_theme::kGoldLight : accent);
        bar->setRatio(ratio);
        setHudLabelColor(valueLbl, low ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
        if (pctLbl) {
            pctLbl->setText(QStringLiteral("%1%").arg(qRound(ratio * 100.0)));
            setHudLabelColor(pctLbl, low ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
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

    // 本机战备与血量（全部走新鲜度校验，无 RobotStaticStatus 时回退到已观测上限）
    // 换局后等首个新包建立基准，避免旧缓存触发受击和开火。
    const auto dynamic = latestRecord("RobotDynamicStatus").count > previousRoundDynamicCount_
        ? freshFields("RobotDynamicStatus") : QJsonObject{};
    const auto hp = number(dynamic, "currentHealth", QStringLiteral("--"));
    int maxHp = 0;
    if (ownSide_ >= 0) {
        const int ids[] = {1, 3, 4, 7};
        for (size_t i = 0; i < 4; ++i) {
            if (ids[i] == static_cast<int>(number_)) {
                maxHp = static_cast<int>(effectiveRobotMax(i));
                break;
            }
        }
    }
    const bool ownStaticFresh = isCurrent(ownStaticStatus_) &&
        monotonicMs() - ownStaticStatus_.receivedTick <= dataTimeoutMs("RobotStaticStatus");
    const auto heatParams = ownStaticFresh ? ownStaticStatus_.fields : QJsonObject{};
    const auto levelVal = heatParams.value(QStringLiteral("level"));
    if (hudSelfLevelLbl_) {
        hudSelfLevelLbl_->setText(levelVal.isDouble() && levelVal.toInt() > 0
            ? QStringLiteral("Lv.%1").arg(levelVal.toInt())
            : QStringLiteral("Lv.--"));
    }
    if (hudSelfHp_) hudSelfHp_->setText(maxHp > 0 ? QStringLiteral("%1 / %2").arg(hp).arg(maxHp) : QStringLiteral("%1 / --").arg(hp));

    qreal hpRatio = -1.0;
    const bool dynValid = !dynamic.isEmpty();
    bool hpOk = false;
    const int hpValue = dynValid ? hp.toInt(&hpOk) : -1;
    // 受击只需要两次有效血量，未知上限时仍可计算损失值。
    if (hpOk && hpValue >= 0 && lastSelfHp_ > hpValue) {
        if (vignette_ && !ui_theme::reduceMotion) vignette_->triggerHitFlash();
        if (aimReadout_) aimReadout_->showDamage(lastSelfHp_ - hpValue);
    }
    lastSelfHp_ = hpOk ? hpValue : -1;
    if (hudSelfBar_) {
        if (hpOk && maxHp > 0 && hpValue <= maxHp) {
            hpRatio = static_cast<qreal>(hpValue) / maxHp;
            const bool deadHp = (hpValue == 0);
            const bool lowHp = !deadHp && hpRatio <= 0.30;
            const QColor barAccent = deadHp ? ui_theme::kWarn : lowHp ? ui_theme::kGoldLight : allyColor;
            hudSelfBar_->setAccent(barAccent);
            hudSelfBar_->setRatio(hpRatio);
            if (hudSelfHpCard_) hudSelfHpCard_->setAccent(barAccent);
            setHudLabelColor(hudSelfHp_, deadHp ? ui_theme::kWarn : lowHp ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
            if (hudSelfHpPct_) {
                hudSelfHpPct_->setText(deadHp ? QStringLiteral("已阵亡") : QStringLiteral("%1%").arg(qRound(hpRatio * 100.0)));
                setHudLabelColor(hudSelfHpPct_, deadHp ? ui_theme::kWarn : lowHp ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
            }
            if (lowHp && !lowHpAlerted_) {
                lowHpAlerted_ = true;
                if (eventAlert_) {
                    eventAlert_->pushAlert(QStringLiteral("低血量"),
                                           QStringLiteral("本机生命值低于 30%（%1 / %2）").arg(hpValue).arg(maxHp),
                                           ui_theme::kGoldLight, 5000);
                }
            } else if (hpRatio > 0.40) {
                lowHpAlerted_ = false;
            }
            if (vignette_) vignette_->setLowHealthRatio(hpRatio);
        } else {
            hudSelfBar_->setAccent(allyColor);
            hudSelfBar_->reset();
            if (hudSelfHpCard_) hudSelfHpCard_->setAccent(allyColor);
            setHudLabelColor(hudSelfHp_, ui_theme::kTextPrimary);
            if (hudSelfHpPct_) {
                hudSelfHpPct_->setText(QStringLiteral("--"));
                setHudLabelColor(hudSelfHpPct_, ui_theme::kTextSecondary);
            }
            if (vignette_) vignette_->setLowHealthRatio(-1.0);
        }
    }

    // 阵亡 / 等待复活半透明浮层与准星联动
    if (deathOverlay_) {
        const auto inj = freshFields("RobotInjuryStat");
        const bool respValid = !respawn.isEmpty();
        const bool injValid = !inj.isEmpty();
        const auto pendingVal = respawn.value(QStringLiteral("isPendingRespawn"));
        const bool isPending = respValid && pendingVal.isBool() && pendingVal.toBool();
        const bool isDeadHp = hpOk && hpValue == 0;

        DeathOverlay::State ds;
        ds.active = isDeadHp || isPending;
        ds.isPendingRespawn = isPending;
        if (ds.active) {
            if (injValid) {
                auto intOpt = [&inj](const char *k) {
                    const auto v = inj.value(QLatin1String(k));
                    return v.isDouble() ? v.toInt() : -1;
                };
                ds.totalDamage = intOpt("totalDamage");
                ds.smallDamage = intOpt("smallProjectileDamage");
                ds.largeDamage = intOpt("largeProjectileDamage");
                ds.penaltyDamage = intOpt("penaltyDamage");
                const int killerId = intOpt("killerId");
                if (killerId > 0) ds.killerText = formatRobotId(static_cast<uint32_t>(killerId), ownSide_);
            }
            if (respValid) {
                auto intOpt = [&respawn](const char *k) {
                    const auto v = respawn.value(QLatin1String(k));
                    return v.isDouble() ? v.toInt() : -1;
                };
                ds.currentProgress = intOpt("currentRespawnProgress");
                ds.totalProgress = intOpt("totalRespawnProgress");
                ds.canFreeRespawn = respawn.value(QStringLiteral("canFreeRespawn")).toBool(false);
                ds.canPayRespawn = respawn.value(QStringLiteral("canPayForRespawn")).toBool(false);
                ds.payGold = intOpt("goldCostForRespawn");
            }
            if (!wasDead_) {
                lowHpAlerted_ = true;
                addEvent(QStringLiteral("本机已阵亡%1").arg(ds.killerText.isEmpty() ? QString() : QStringLiteral(" · 被 %1 击毁").arg(ds.killerText)));
            }
        } else if (wasDead_ && hpOk && hpValue > 0) {
            lowHpAlerted_ = false;
            addEvent(QStringLiteral("本机已复活重返战场（%1 / %2 HP）").arg(hpValue).arg(maxHp),
                     true, QStringLiteral("复活"), ui_theme::kGreen);
        }
        wasDead_ = ds.active;
        deathOverlay_->setState(ds);
        syncOverlayVisibility();
    }

    qreal heatRatio = -1.0;
    const auto ammo = number(dynamic, "remainingAmmo", QStringLiteral("--"));
    const auto heatVal = dynamic.value(QStringLiteral("currentHeat"));
    const auto maxHeatVal = heatParams.value(QStringLiteral("maxHeat"));
    const QString heatStr = heatVal.isDouble() ? QString::number(heatVal.toDouble(), 'f', 0) : QStringLiteral("--");
    const QString maxHeatStr = maxHeatVal.isDouble() ? QString::number(maxHeatVal.toInt()) : QStringLiteral("--");
    if (heatVal.isDouble() && maxHeatVal.isDouble() && maxHeatVal.toDouble() > 0.0)
        heatRatio = heatVal.toDouble() / maxHeatVal.toDouble();
    if (hudSelfAmmoLbl_) {
        hudSelfAmmoLbl_->setText(QStringLiteral(
            "<span style='color:#c6d5e3;font-size:%2px'>弹量 </span>"
            "<b style='color:#ffc971;font-size:%3px'>%1</b>"
            "<span style='color:#c6d5e3;font-size:%2px'> 发</span>")
            .arg(ammo).arg(px(12)).arg(px(19)));
    }
    const QColor heatCol = heatRatio > 0.78 ? ui_theme::kWarn : heatRatio > 0.50 ? ui_theme::kGoldLight : ui_theme::kCyan;
    if (hudSelfHeatLbl_) {
        hudSelfHeatLbl_->setText(QStringLiteral(
            "<span style='color:#c6d5e3;font-size:%4px'>热量 </span>"
            "<b style='color:%3;font-size:%5px'>%1</b>"
            "<span style='color:#8ea3b8;font-size:%6px'> / %2</span>")
            .arg(heatStr, maxHeatStr, heatCol.name()).arg(px(12)).arg(px(17)).arg(px(13)));
    }
    if (hudSelfHeatBar_) {
        if (heatRatio >= 0.0) {
            hudSelfHeatBar_->setAccent(heatCol);
            hudSelfHeatBar_->setRatio(heatRatio);
        } else {
            hudSelfHeatBar_->reset();
        }
    }

    // 底盘缓冲能量
    const auto bufVal = dynamic.value(QStringLiteral("currentBufferEnergy"));
    const auto maxBufVal = heatParams.value(QStringLiteral("maxBufferEnergy"));
    const int maxBuf = maxBufVal.isDouble() && maxBufVal.toInt() > 0
        ? maxBufVal.toInt()
        : (bufVal.isDouble() && bufVal.toInt() <= 60 ? 60 : 0);
    const qreal bufRatio = (bufVal.isDouble() && maxBuf > 0 && bufVal.toDouble() <= maxBuf)
        ? (bufVal.toDouble() / maxBuf)
        : -1.0;
    const QColor bufCol = bufRatio < 0.0 ? ui_theme::kTextPrimary
        : bufRatio <= 0.25 ? ui_theme::kWarn : bufRatio <= 0.55 ? ui_theme::kGoldLight : ui_theme::kGreen;
    if (hudSelfBufferLbl_) {
        const QString curBufStr = bufVal.isDouble() ? QString::number(bufVal.toInt()) : QStringLiteral("--");
        const QString maxBufStr = maxBuf > 0 ? QString::number(maxBuf) : QStringLiteral("--");
        hudSelfBufferLbl_->setText(QStringLiteral(
            "<span style='color:#c6d5e3;font-size:%4px'>底盘缓冲 </span>"
            "<b style='color:%3;font-size:%5px'>%1</b>"
            "<span style='color:#8ea3b8;font-size:%6px'> / %2 J</span>")
            .arg(curBufStr, maxBufStr, bufCol.name()).arg(px(12)).arg(px(17)).arg(px(13)));
    }
    if (hudSelfBufferBar_) {
        if (bufRatio >= 0.0) {
            hudSelfBufferBar_->setAccent(bufCol);
            hudSelfBufferBar_->setRatio(bufRatio);
        } else {
            hudSelfBufferBar_->reset();
        }
    }

    // 远程补血/补弹提示
    const auto healOkVal = dynamic.value(QStringLiteral("canRemoteHeal"));
    const auto ammoOkVal = dynamic.value(QStringLiteral("canRemoteAmmo"));
    const bool healReady = healOkVal.isBool() && healOkVal.toBool();
    const bool ammoReady = ammoOkVal.isBool() && ammoOkVal.toBool();
    if (hudSelfSupplyLbl_) {
        if (!healOkVal.isBool() && !ammoOkVal.isBool()) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 --"));
            setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kTextMuted);
        } else if (healReady && ammoReady) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 可补血/弹"));
            setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kGreen);
        } else if (healReady) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 可补血"));
            setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kGreen);
        } else if (ammoReady) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 可补弹"));
            setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kCyan);
        } else {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程不可补"));
            setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kTextMuted);
        }
    }

    // 脱战状态与脱战倒计时
    if (hudSelfBuffLbl_) {
        const auto pending = respawn.value(QStringLiteral("isPendingRespawn"));
        const auto ooc = dynamic.value(QStringLiteral("isOutOfCombat"));
        const auto oocSec = dynamic.value(QStringLiteral("outOfCombatCountdown"));
        QString status = QStringLiteral("--");
        QColor stColor = ui_theme::kTextSecondary;
        if (pending.isBool() && pending.toBool()) {
            status = QStringLiteral("等待复活");
            stColor = ui_theme::kWarn;
        } else if (ooc.isBool()) {
            if (ooc.toBool()) {
                status = QStringLiteral("脱战回血");
                stColor = ui_theme::kGreen;
            } else {
                const int cd = oocSec.isDouble() ? oocSec.toInt() : 0;
                status = cd > 0 ? QStringLiteral("交战 · %1s脱战").arg(cd) : QStringLiteral("交战中");
                stColor = ui_theme::kGoldLight;
            }
        }
        hudSelfBuffLbl_->setText(status);
        setHudLabelColor(hudSelfBuffLbl_, stColor);
    }
    if (crosshair_) crosshair_->setHealthRatio(hpRatio);
    if (aimReadout_) {
        const auto ammoVal = dynamic.value(QStringLiteral("remainingAmmo"));
        const int ammoCount = ammoVal.isDouble() ? ammoVal.toInt() : -1;
        const auto cooldown = heatParams.value(QStringLiteral("heatCooldownRate"));
        const qreal cooldownRatio = heatRatio >= 0.0 && cooldown.isDouble()
            ? qBound(0.0, cooldown.toDouble() / maxHeatVal.toDouble(), 1.0) : 0.0;
        const int lowAmmoLimit = role_ == Role::Hero ? 3 : 20;
        aimReadout_->setData(ammo, heatStr, heatRatio, cooldownRatio, ammoCount >= 0 && ammoCount <= lowAmmoLimit);
        if (ammoCount >= 0 && ammoCount < lastAmmo_) {
            aimReadout_->kick();
            crosshair_->kick();
        }
        lastAmmo_ = ammoCount;
    }

    // §2.2.4 血量覆盖双方，弹量仅属于己方。
    const auto bullets = unit.value(QStringLiteral("robotBullets")).toArray();
    int allyAlive = 0, enemyAlive = 0;
    const auto setSquadRow = [this, &bullets, &allyAlive, &enemyAlive, &setHudLabelColor](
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
            setHudLabelColor(name, selfRow ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
            setHudLabelColor(value, ui_theme::kTextPrimary);
            return;
        }
        const uint32_t hpVal = health_[idx];
        const bool selfRow = index < 4 && static_cast<int>(number_) == (index == 0 ? 1 : index == 1 ? 3 : index == 2 ? 4 : 7);
        if (hpVal == 0) {
            bar->setAccent(rowAccent);
            bar->reset();
            value->setText(QStringLiteral("0"));
            setHudLabelColor(name, QColor("#5f6f80"));
            setHudLabelColor(value, QColor("#8d99a8"));
            return;
        }
        const uint32_t effMax = effectiveRobotMax(idx);
        if (effMax > 0) {
            const qreal ratio = static_cast<qreal>(hpVal) / effMax;
            const bool low = ratio <= 0.30;
            bar->setAccent(low ? ui_theme::kGoldLight : rowAccent);
            bar->setRatio(ratio);
            setHudLabelColor(name, selfRow ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
            setHudLabelColor(value, low ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
        } else {
            bar->setAccent(rowAccent);
            bar->reset();
            setHudLabelColor(name, selfRow ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
            setHudLabelColor(value, ui_theme::kTextPrimary);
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
        const auto comparison = [&px](bool known, qint64 ours, qint64 theirs) {
            if (!known) return QStringLiteral("--");
            const auto delta = ours - theirs;
            return QStringLiteral(
                "<b style='color:#f2f7fc;font-size:%6px'>%1</b>"
                "<span style='color:#8ea3b8;font-size:%7px'> : %2</span> &nbsp;"
                "<b style='color:%3;font-size:%6px'>(%4%5)</b>")
                .arg(ours).arg(theirs)
                .arg(delta >= 0 ? "#5ce6a0" : "#ffc971", delta > 0 ? "+" : "")
                .arg(delta).arg(px(15)).arg(px(13));
        };
        hudComparisons_[0]->setText(comparison(cpKnown, cpA, cpE));
        hudComparisons_[1]->setText(comparison(damageKnown, dmgA, dmgE));
        hudComparisons_[2]->setText(comparison(healthKnown, hpA, hpE));
    }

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
                .arg(buffName(b.type), col).arg(b.level).arg(remSec).arg(px(12)).arg(px(15));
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
        const auto mech = freshFields("GlobalSpecialMechanism");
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
                val = QStringLiteral("<b style='color:%1;font-size:%4px'>%2 %3s</b>").arg(col, dir).arg(qAbs(sec)).arg(px(15));
            } else {
                val = QStringLiteral("<b style='color:#ffc971;font-size:%2px'>%1s</b>").arg(sec).arg(px(15));
            }
            html += QStringLiteral("<tr><td style='color:#ffc971;font-size:%3px'>▍ %1</td><td align='right'>%2</td></tr>").arg(nm, val).arg(px(12));
            ++count;
        }
        const auto coreObj = freshFields("TechCoreMotionStateSync");
        const auto runeObj = freshFields("RuneStatusSync");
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
        const auto dartObj = freshFields("DartSelectTargetStatusSync");
        if (dartObj.value(QStringLiteral("open")).isDouble()) {
            const int open = dartObj.value(QStringLiteral("open")).toInt() != 0 ? 1 : 0;
            if (open != lastDartOpen_ && (open == 1 || lastDartOpen_ == 1)) {
                const QString target = number(dartObj, "targetId", QStringLiteral("--"));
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
            "</table>").arg(coreLabel, runeLabel).arg(px(12)).arg(px(15));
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
