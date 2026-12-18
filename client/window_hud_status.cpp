#include "window.h"
#include "window_helpers.h"
#include "combat_view.h"
#include "ui_theme.h"
#include "map.h"
#include "video_view.h"
#include <QJsonArray>
#include <QLabel>

void Window::updateCombatHud() {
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
        const double fps = combatVideo_ ? combatVideo_->videoFps() : 0.0;
        const QString sig = connected_ ? QStringLiteral("● 裁判在线") : QStringLiteral("● 裁判离线");
        const QString vid = frameAge_.isValid() && fps > 0.5
            ? QStringLiteral("图传 %1 FPS").arg(qRound(fps))
            : (videoLink_ ? videoLink_->text() : QStringLiteral("图传待机"));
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

    // 顶部战局经济 / 科技 / 加密 / 买活状态微条（不与左侧战局态势重复）
    const auto logistics = freshFields("GlobalLogisticsStatus");
    const auto respawn = freshFields("RobotRespawnStatus");
    if (hudTacticalStrip_) {
        const auto gold = number(logistics, "remainingEconomy", QStringLiteral("--"));
        const auto tech = number(logistics, "techLevel", QStringLiteral("--"));
        const auto enc = number(logistics, "encryptionLevel", QStringLiteral("--"));
        const auto payGold = number(respawn, "goldCostForRespawn", QStringLiteral("--"));
        const auto canPay = respawn.value(QStringLiteral("canPayForRespawn"));
        const QString buyState = !canPay.isBool() ? QString()
            : canPay.toBool() ? QStringLiteral(" <span style='color:#5ce6a0'>(可买)</span>")
                              : QStringLiteral(" <span style='color:#8ea3b8'>(不可买)</span>");
        hudTacticalStrip_->setText(QStringLiteral(
            "<span style='color:#9cb0c5'>经济</span> <b style='color:#ffc971'>%1</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#9cb0c5'>科技</span> <b style='color:#3ce8ff'>Lv.%2</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#9cb0c5'>加密</span> <b style='color:#ffc971'>Lv.%3</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#9cb0c5'>买活</span> <b style='color:#ffc971'>%4</b>%5")
            .arg(gold, tech, enc, payGold, buyState));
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
    const auto dynamic = freshFields("RobotDynamicStatus");
    const auto staticSt = freshFields("RobotStaticStatus");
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
    const auto levelVal = staticSt.value(QStringLiteral("level"));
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
    if (hudSelfBar_) {
        if (hpOk && maxHp > 0 && hpValue <= maxHp) {
            hpRatio = static_cast<qreal>(hpValue) / maxHp;
            const bool deadHp = (hpValue == 0);
            const bool lowHp = !deadHp && hpRatio <= 0.30;
            const QColor barAccent = deadHp ? ui_theme::kRed : lowHp ? ui_theme::kGoldLight : allyColor;
            hudSelfBar_->setAccent(barAccent);
            hudSelfBar_->setRatio(hpRatio);
            if (hudSelfHpCard_) hudSelfHpCard_->setAccent(barAccent);
            setHudLabelColor(hudSelfHp_, deadHp ? QColor("#ff6b77") : lowHp ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
            if (hudSelfHpPct_) {
                hudSelfHpPct_->setText(deadHp ? QStringLiteral("已阵亡") : QStringLiteral("%1%").arg(qRound(hpRatio * 100.0)));
                setHudLabelColor(hudSelfHpPct_, deadHp ? QColor("#ff6b77") : lowHp ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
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
            if (vignette_) {
                if (lastSelfHp_ > 0 && hpValue < lastSelfHp_) vignette_->triggerHitFlash();
                vignette_->setLowHealthRatio(hpRatio);
            }
            lastSelfHp_ = hpValue;
        } else {
            hudSelfBar_->setAccent(allyColor);
            hudSelfBar_->reset();
            if (hudSelfHpCard_) hudSelfHpCard_->setAccent(allyColor);
            setHudLabelColor(hudSelfHp_, ui_theme::kTextPrimary);
            if (hudSelfHpPct_) {
                hudSelfHpPct_->setText(QStringLiteral("--"));
                setHudLabelColor(hudSelfHpPct_, ui_theme::kTextSecondary);
            }
            lastSelfHp_ = -1;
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
    const auto maxHeatVal = staticSt.value(QStringLiteral("maxHeat"));
    const QString heatStr = heatVal.isDouble() ? QString::number(heatVal.toDouble(), 'f', 0) : QStringLiteral("--");
    const QString maxHeatStr = maxHeatVal.isDouble() ? QString::number(maxHeatVal.toInt()) : QStringLiteral("--");
    if (heatVal.isDouble() && maxHeatVal.isDouble() && maxHeatVal.toDouble() > 0.0)
        heatRatio = heatVal.toDouble() / maxHeatVal.toDouble();
    if (hudSelfAmmoLbl_) hudSelfAmmoLbl_->setText(QStringLiteral("弹量 %1 发").arg(ammo));
    if (hudSelfHeatLbl_) hudSelfHeatLbl_->setText(QStringLiteral("热量 %1 / %2").arg(heatStr, maxHeatStr));
    if (hudSelfHeatBar_) {
        if (heatRatio >= 0.0) {
            hudSelfHeatBar_->setAccent(heatRatio > 0.78 ? ui_theme::kRed : heatRatio > 0.50 ? ui_theme::kGoldLight : ui_theme::kCyan);
            hudSelfHeatBar_->setRatio(heatRatio);
        } else {
            hudSelfHeatBar_->reset();
        }
    }

    // 底盘缓冲能量
    const auto bufVal = dynamic.value(QStringLiteral("currentBufferEnergy"));
    const auto maxBufVal = staticSt.value(QStringLiteral("maxBufferEnergy"));
    const int maxBuf = maxBufVal.isDouble() && maxBufVal.toInt() > 0
        ? maxBufVal.toInt()
        : (bufVal.isDouble() && bufVal.toInt() <= 60 ? 60 : 0);
    if (hudSelfBufferLbl_) {
        hudSelfBufferLbl_->setText(bufVal.isDouble()
            ? (maxBuf > 0 ? QStringLiteral("底盘缓冲 %1 / %2 J").arg(bufVal.toInt()).arg(maxBuf)
                          : QStringLiteral("底盘缓冲 %1 / -- J").arg(bufVal.toInt()))
            : QStringLiteral("底盘缓冲 -- / -- J"));
    }
    if (hudSelfBufferBar_) {
        if (bufVal.isDouble() && maxBuf > 0 && bufVal.toDouble() <= maxBuf) {
            const qreal r = bufVal.toDouble() / maxBuf;
            hudSelfBufferBar_->setAccent(r <= 0.25 ? ui_theme::kRed : r <= 0.55 ? ui_theme::kGoldLight : ui_theme::kGreen);
            hudSelfBufferBar_->setRatio(r);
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
            stColor = ui_theme::kRed;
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
    if (crosshair_) crosshair_->setTelemetry(heatRatio, hpRatio);

    // 双方编队血条 + 每机弹量（robot_bullets）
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
        if (ammoLbl) {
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
            setHudLabelColor(name, ui_theme::kTextSecondary);
            setHudLabelColor(value, ui_theme::kTextPrimary);
            return;
        }
        const uint32_t hpVal = health_[idx];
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
            setHudLabelColor(name, ui_theme::kTextSecondary);
            setHudLabelColor(value, low ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
        } else {
            bar->setAccent(rowAccent);
            bar->reset();
            setHudLabelColor(name, ui_theme::kTextSecondary);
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
    for (auto *m : {map_, mapHud_})
        if (m) m->setStatus(ownId, health_, effectiveMax);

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
        const auto comparison = [](bool known, qint64 ours, qint64 theirs) {
            if (!known) return QStringLiteral("--");
            const auto delta = ours - theirs;
            return QStringLiteral("%1 : %2 &nbsp;<b style='color:%3'>(%4%5)</b>")
                .arg(ours).arg(theirs)
                .arg(delta >= 0 ? "#5ce6a0" : "#ff7284", delta > 0 ? "+" : "")
                .arg(delta);
        };
        hudComparisons_[0]->setText(comparison(cpKnown, cpA, cpE));
        hudComparisons_[1]->setText(comparison(damageKnown, dmgA, dmgE));
        hudComparisons_[2]->setText(comparison(healthKnown, hpA, hpE));
    }

    // 更新左侧本机增益与补给卡（已按本机 robot_id 过滤 Buff + 远程补给 + 脱战/缓冲）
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
        QString html = QStringLiteral("<table width='100%' cellspacing='2'>");
        int buffCount = 0;
        for (const auto &kv : ownBuffs_) {
            if (buffCount >= 3) break;
            const auto &b = kv.second;
            const qint64 elapsedSec = qMax<qint64>(0, (now - b.tick) / 1000);
            const int remSec = qMax(0, b.leftSec - static_cast<int>(elapsedSec));
            const QString col = b.type == 4 ? QStringLiteral("#ff6b77") : QStringLiteral("#5ce6a0");
            html += QStringLiteral("<tr><td style='color:#9cb0c5'>%1</td><td align='right'><b style='color:%2'>Lv.%3 · %4s</b></td></tr>")
                .arg(buffName(b.type), col).arg(b.level).arg(remSec);
            ++buffCount;
        }
        if (buffCount == 0) {
            html += QStringLiteral("<tr><td style='color:#9cb0c5'>激活增益</td><td align='right' style='color:#8ea3b8'>当前无本机增益</td></tr>");
        }
        const QString remoteStr = (!healOkVal.isBool() && !ammoOkVal.isBool())
            ? QStringLiteral("<span style='color:#8ea3b8'>--</span>")
            : QStringLiteral("<b style='color:%1'>血</b> / <b style='color:%2'>弹</b>")
                .arg(healReady ? "#5ce6a0" : "#5f6f80", ammoReady ? "#3ce8ff" : "#5f6f80");
        const QString oocStr = !dynamic.value(QStringLiteral("isOutOfCombat")).isBool() ? QStringLiteral("--")
            : dynamic.value(QStringLiteral("isOutOfCombat")).toBool() ? QStringLiteral("<b style='color:#5ce6a0'>已脱战</b>")
            : QStringLiteral("<b style='color:#ffc971'>%1s</b>").arg(dynamic.value(QStringLiteral("outOfCombatCountdown")).toInt(0));
        html += QStringLiteral(
            "<tr><td style='color:#9cb0c5'>远程补给</td><td align='right'>%1</td></tr>"
            "<tr><td style='color:#9cb0c5'>脱战状态</td><td align='right'>%2</td></tr>"
            "</table>").arg(remoteStr, oocStr);
        hudTelemetryBody_->setText(html);
    }

    // 更新右侧战场机制与机关卡（全中文状态语义，消除裸数字）
    if (hudMechBody_) {
        const auto mech = freshFields("GlobalSpecialMechanism");
        const auto ids = mech.value(QStringLiteral("mechanismId")).toArray();
        const auto times = mech.value(QStringLiteral("mechanismTimeSec")).toArray();
        auto nameOf = [](int id) -> QString {
            switch (id) {
            case 1: return QStringLiteral("己方堡垒激活");
            case 2: return QStringLiteral("敌方堡垒激活");
            case 3: return QStringLiteral("R 前哨阵地");
            case 4: return QStringLiteral("B 前哨阵地");
            case 5: return QStringLiteral("R 基地阵地");
            case 6: return QStringLiteral("B 基地阵地");
            default: return QString();
            }
        };
        QString html = QStringLiteral("<table width='100%' cellspacing='2'>");
        int count = 0;
        for (int i = 0; i < ids.size() && i < times.size(); ++i) {
            const int id = ids.at(i).toInt();
            const int sec = times.at(i).toInt();
            const QString nm = nameOf(id);
            if (nm.isEmpty()) continue;
            QString val;
            if (id >= 3) {
                const QString col = sec > 0 ? QStringLiteral("#5ce6a0") : sec < 0 ? QStringLiteral("#ff6b77") : QStringLiteral("#9cb0c5");
                const QString dir = sec > 0 ? QStringLiteral("己方推进") : sec < 0 ? QStringLiteral("对方推进") : QStringLiteral("僵持");
                val = QStringLiteral("<b style='color:%1'>%2 %3s</b>").arg(col, dir).arg(qAbs(sec));
            } else {
                val = QStringLiteral("<b style='color:#ffc971'>%1s</b>").arg(sec);
            }
            html += QStringLiteral("<tr><td style='color:#ffc971'>▍ %1</td><td align='right'>%2</td></tr>").arg(nm, val);
            ++count;
        }
        if (count == 0) {
            html += !mech.isEmpty()
                ? QStringLiteral("<tr><td colspan='2' style='color:#8ea3b8'>当前无激活特殊机制</td></tr>")
                : QStringLiteral("<tr><td colspan='2' style='color:#8ea3b8'>等待机制数据</td></tr>");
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
                addEvent(desc, true, QStringLiteral("机关"), col);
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
                addEvent(msg, true, QStringLiteral("飞镖"), open == 1 ? ui_theme::kGoldLight : ui_theme::kCyan);
            }
            lastDartOpen_ = open;
        }
        html += QStringLiteral(
            "<tr><td style='color:#9cb0c5'>科技核心</td><td align='right'><b style='color:#3ce8ff'>%1</b></td></tr>"
            "<tr><td style='color:#9cb0c5'>能量机关</td><td align='right'><b style='color:#ffc971'>%2</b></td></tr>"
            "</table>").arg(coreLabel, runeLabel);
        hudMechBody_->setText(html);
    }
}
