#include "window.h"
#include "hud_helpers.h"
#include "match_rules.h"
#include "window_helpers.h"
#include "combat_view.h"
#include "ui_theme.h"
#include <QLabel>

void Window::updateRobotHud(const QJsonObject &respawn, const QColor &allyColor) {
    // 本机战备与血量（全部走新鲜度校验，无 RobotStaticStatus 时回退到已观测上限）
    // 换局后等首个新包建立基准，避免旧缓存触发受击和开火。
    const auto dynamic = latestRecord("RobotDynamicStatus").count > previousRoundDynamicCount_
        ? messageFields("RobotDynamicStatus") : QJsonObject{};
    const auto hp = hud::number(dynamic, "currentHealth", QStringLiteral("--"));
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
            hud::setHudLabelColor(hudSelfHp_, deadHp ? ui_theme::kWarn : lowHp ? ui_theme::kGoldLight : ui_theme::kTextPrimary);
            if (hudSelfHpPct_) {
                hudSelfHpPct_->setText(deadHp ? QStringLiteral("已阵亡") : QStringLiteral("%1%").arg(qRound(hpRatio * 100.0)));
                hud::setHudLabelColor(hudSelfHpPct_, deadHp ? ui_theme::kWarn : lowHp ? ui_theme::kGoldLight : ui_theme::kTextSecondary);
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
            hud::setHudLabelColor(hudSelfHp_, ui_theme::kTextPrimary);
            if (hudSelfHpPct_) {
                hudSelfHpPct_->setText(QStringLiteral("--"));
                hud::setHudLabelColor(hudSelfHpPct_, ui_theme::kTextSecondary);
            }
            if (vignette_) vignette_->setLowHealthRatio(-1.0);
        }
    }

    // 阵亡 / 等待复活半透明浮层与准星联动
    if (deathOverlay_) {
        const auto inj = messageFields("RobotInjuryStat");
        const bool respValid = !respawn.isEmpty();
        const bool injValid = !inj.isEmpty();
        const auto pendingVal = respawn.value(QStringLiteral("isPendingRespawn"));
        const bool isPending = respValid && pendingVal.isBool() && pendingVal.toBool();
        const bool isDeadHp = hpOk && hpValue == 0;
        // 血量和复活状态同时过期时保持上次阵亡标记，避免恢复后重复报阵亡。
        if (hpOk || respValid) {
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
                    deathKillerLogged_ = !ds.killerText.isEmpty();
                    addEvent(QStringLiteral("本机已阵亡%1").arg(ds.killerText.isEmpty() ? QString() : QStringLiteral(" · 被 %1 击毁").arg(ds.killerText)));
                } else if (!deathKillerLogged_ && !ds.killerText.isEmpty()) {
                    deathKillerLogged_ = true;
                    addEvent(QStringLiteral("本机被 %1 击毁").arg(ds.killerText));
                }
            } else if (wasDead_ && hpOk && hpValue > 0) {
                lowHpAlerted_ = false;
                deathKillerLogged_ = false;
                addEvent(QStringLiteral("本机已复活重返战场（%1 / %2 HP）").arg(hpValue).arg(maxHp),
                         true, QStringLiteral("复活"), ui_theme::kGreen);
            }
            wasDead_ = ds.active;
            deathOverlay_->setState(ds);
            syncOverlayVisibility();
        }
    }

    qreal heatRatio = -1.0;
    const auto ammo = hud::number(dynamic, "remainingAmmo", QStringLiteral("--"));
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
            .arg(ammo).arg(hudPixels(12)).arg(hudPixels(19)));
    }
    const QColor heatCol = heatRatio > 0.78 ? ui_theme::kWarn : heatRatio > 0.50 ? ui_theme::kGoldLight : ui_theme::kCyan;
    if (hudSelfHeatLbl_) {
        hudSelfHeatLbl_->setText(QStringLiteral(
            "<span style='color:#c6d5e3;font-size:%4px'>热量 </span>"
            "<b style='color:%3;font-size:%5px'>%1</b>"
            "<span style='color:#8ea3b8;font-size:%6px'> / %2</span>")
            .arg(heatStr, maxHeatStr, heatCol.name()).arg(hudPixels(12)).arg(hudPixels(17)).arg(hudPixels(13)));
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
            .arg(curBufStr, maxBufStr, bufCol.name()).arg(hudPixels(12)).arg(hudPixels(17)).arg(hudPixels(13)));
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
    const bool ammoReady = match_rules::remoteAmmoAllowed(dynamic);
    if (hudSelfSupplyLbl_) {
        if (!healOkVal.isBool() && !ammoOkVal.isBool()) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 --"));
            hud::setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kTextMuted);
        } else if (healReady && ammoReady) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 可补血/弹"));
            hud::setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kGreen);
        } else if (healReady) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 可补血"));
            hud::setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kGreen);
        } else if (ammoReady) {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程 可补弹"));
            hud::setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kCyan);
        } else {
            hudSelfSupplyLbl_->setText(QStringLiteral("远程不可补"));
            hud::setHudLabelColor(hudSelfSupplyLbl_, ui_theme::kTextMuted);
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
        hud::setHudLabelColor(hudSelfBuffLbl_, stColor);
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
}
