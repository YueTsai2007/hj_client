#include "window.h"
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

    if (hudAllyBigBar_) {
        hudAllyBigBar_->setAccent(allyColor);
        hudAllyBigBar_->setTitle(unknownSide ? QStringLiteral("己方基地") : (blue ? QStringLiteral("蓝方基地") : QStringLiteral("红方基地")));
    }
    if (hudEnemyBigBar_) {
        hudEnemyBigBar_->setAccent(enemyColor);
        hudEnemyBigBar_->setTitle(unknownSide ? QStringLiteral("敌方基地") : (blue ? QStringLiteral("红方基地") : QStringLiteral("蓝方基地")));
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

    // 基地大斜切总血条
    const auto unit = messageFields("GlobalUnitStatus");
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

    // 顶部战局经济 / 科技 / 控制度 / 累计伤害 / 买活金币微条
    const auto logistics = messageFields("GlobalLogisticsStatus");
    const auto respawn = messageFields("RobotRespawnStatus");
    if (hudTacticalStrip_) {
        const auto gold = number(logistics, "remainingEconomy", QStringLiteral("--"));
        const auto tech = number(logistics, "techLevel", QStringLiteral("--"));
        const auto cpA = number(unit, "totalCPAlly", QStringLiteral("--"));
        const auto cpE = number(unit, "totalCPEnemy", QStringLiteral("--"));
        const auto dmgA = number(unit, "totalDamageAlly", QStringLiteral("--"));
        const auto dmgE = number(unit, "totalDamageEnemy", QStringLiteral("--"));
        const auto payGold = number(respawn, "goldCostForRespawn", QStringLiteral("--"));
        hudTacticalStrip_->setText(QStringLiteral(
            "<span style='color:#9cb0c5'>经济</span> <b style='color:#ffc971'>%1</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#9cb0c5'>科技</span> <b style='color:#3ce8ff'>Lv.%2</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#9cb0c5'>控制度</span> <b style='color:%8'>%3</b> : <b style='color:%9'>%4</b>"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#9cb0c5'>伤害</span> <b>%5</b> : %6"
            "　<span style='color:#6e8399'>|</span>　<span style='color:#9cb0c5'>买活</span> <b style='color:#ffc971'>%7</b>")
            .arg(gold, tech, cpA, cpE, dmgA, dmgE, payGold, allyColor.name(), enemyColor.name()));
    }

    // 独立前哨站血量卡
    const auto outpostAlly = number(unit, blue ? "outpostBHealth" : "outpostRHealth", QStringLiteral("--"));
    const auto outpostEnemy = number(unit, blue ? "outpostRHealth" : "outpostBHealth", QStringLiteral("--"));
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

    // 本机双栏状态 + 独立热量条 + 准星遥测 + 受击/低血量暗角
    const auto dynamic = messageFields("RobotDynamicStatus");
    const auto staticSt = messageFields("RobotStaticStatus");
    const auto buff = messageFields("Buff");
    const auto hp = number(dynamic, "currentHealth", QStringLiteral("--"));
    int maxHp = 0;
    if (ownSide_ >= 0) {
        const int ids[] = {1, 3, 4, 7};
        for (size_t i = 0; i < 4; ++i) {
            if (ids[i] == static_cast<int>(number_) && maxHealthAt_[i] >= 0) {
                maxHp = static_cast<int>(maxHealth_[i]);
                break;
            }
        }
    }
    if (hudSelfId_) hudSelfId_->setText(number_ > 0 ? QStringLiteral("%1").arg(number_, 2, 10, QLatin1Char('0')) : QStringLiteral("--"));
    if (hudSelfHp_) hudSelfHp_->setText(maxHp > 0 ? QStringLiteral("%1 / %2").arg(hp).arg(maxHp) : QStringLiteral("%1 / --").arg(hp));

    qreal hpRatio = -1.0;
    const qint64 dynAge = dataAgeMs("RobotDynamicStatus");
    const bool dynValid = dynAge >= 0 && dynAge <= dataTimeoutMs("RobotDynamicStatus");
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
        const qint64 respAge = dataAgeMs("RobotRespawnStatus");
        const bool respValid = respAge >= 0 && respAge <= dataTimeoutMs("RobotRespawnStatus");
        const qint64 injAge = dataAgeMs("RobotInjuryStat");
        const bool injValid = injAge >= 0 && injAge <= dataTimeoutMs("RobotInjuryStat");
        const auto pendingVal = respawn.value(QStringLiteral("isPendingRespawn"));
        const bool isPending = respValid && pendingVal.isBool() && pendingVal.toBool();
        const bool isDeadHp = hpOk && hpValue == 0;

        DeathOverlay::State ds;
        ds.active = isDeadHp || isPending;
        ds.isPendingRespawn = isPending;
        if (ds.active) {
            if (injValid) {
                const auto inj = messageFields("RobotInjuryStat");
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
    if (hudSelfHeatLbl_) hudSelfHeatLbl_->setText(QStringLiteral("枪口热量  %1 / %2").arg(heatStr, maxHeatStr));
    if (hudSelfHeatBar_) {
        if (heatRatio >= 0.0) {
            hudSelfHeatBar_->setAccent(heatRatio > 0.78 ? ui_theme::kRed : heatRatio > 0.50 ? ui_theme::kGoldLight : ui_theme::kCyan);
            hudSelfHeatBar_->setRatio(heatRatio);
        } else {
            hudSelfHeatBar_->reset();
        }
    }
    if (hudSelfBuffLbl_) {
        const auto pending = respawn.value(QStringLiteral("isPendingRespawn"));
        const auto ooc = dynamic.value(QStringLiteral("isOutOfCombat"));
        const auto buffLv = buff.value(QStringLiteral("buffLevel"));
        QString status = QStringLiteral("--");
        if (pending.isBool()) {
            if (pending.toBool()) status = QStringLiteral("等待复活");
            else if (ooc.isBool()) status = ooc.toBool() ? QStringLiteral("脱战回血") : QStringLiteral("交战中");
        }
        if (buffLv.isDouble() && buffLv.toInt() > 0 && buffLv.toInt() <= 100) status += QStringLiteral(" · 增益%1").arg(buffLv.toInt());
        hudSelfBuffLbl_->setText(status);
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

    // 更新左侧本机定位与后勤遥测卡
    if (hudTelemetryBody_) {
        const auto pos = messageFields("RobotPosition");
        const auto fmtF = [&pos](const char *k) {
            const auto v = pos.value(QLatin1String(k));
            return v.isDouble() ? QString::number(v.toDouble(), 'f', 2) : QStringLiteral("--");
        };
        const auto enc = number(logistics, "encryptionLevel", QStringLiteral("--"));
        const auto payGold = number(respawn, "goldCostForRespawn", QStringLiteral("--"));
        const auto canPay = respawn.value(QStringLiteral("canPayForRespawn"));
        hudTelemetryBody_->setText(QStringLiteral(
            "<table width='100%' cellspacing='2'>"
            "<tr><td style='color:#9cb0c5'>本机坐标</td><td align='right'><b style='color:#f2f7fc'>X %1 · Y %2</b></td></tr>"
            "<tr><td style='color:#9cb0c5'>高度 / 朝向</td><td align='right'>Z %3 · <b style='color:#3ce8ff'>%4°</b></td></tr>"
            "<tr><td style='color:#9cb0c5'>加密等级</td><td align='right'><b style='color:#ffc971'>Lv.%5</b></td></tr>"
            "<tr><td style='color:#9cb0c5'>买活状态</td><td align='right'><b style='color:#ffc971'>%6 金</b> · %7</td></tr>"
            "</table>")
            .arg(fmtF("x"), fmtF("y"), fmtF("z"), fmtF("yaw"), enc, payGold,
                 !canPay.isBool() ? QStringLiteral("--")
                     : canPay.toBool() ? QStringLiteral("<span style='color:#5ce6a0'>可买活</span>")
                                      : QStringLiteral("<span style='color:#8ea3b8'>暂不可买</span>")));
    }

    // 更新右侧战场机制与机关卡
    if (hudMechBody_) {
        const auto mech = messageFields("GlobalSpecialMechanism");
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
            html += dataAgeMs("GlobalSpecialMechanism") >= 0 && dataAgeMs("GlobalSpecialMechanism") <= dataTimeoutMs("GlobalSpecialMechanism")
                ? QStringLiteral("<tr><td colspan='2' style='color:#8ea3b8'>当前无激活特殊机制</td></tr>")
                : QStringLiteral("<tr><td colspan='2' style='color:#8ea3b8'>等待机制数据</td></tr>");
        }
        const auto runeObj = messageFields("RuneStatusSync");
        const auto coreState = number(messageFields("TechCoreMotionStateSync"), "basicState", QStringLiteral("--"));
        const auto runeState = number(runeObj, "runeStatus", QStringLiteral("--"));
        const qint64 runeAge = dataAgeMs("RuneStatusSync");
        if (runeAge >= 0 && runeAge <= dataTimeoutMs("RuneStatusSync") && runeObj.value(QStringLiteral("runeStatus")).isDouble()) {
            const int st = runeObj.value(QStringLiteral("runeStatus")).toInt();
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
        const auto dartObj = messageFields("DartSelectTargetStatusSync");
        const qint64 dartAge = dataAgeMs("DartSelectTargetStatusSync");
        if (dartAge >= 0 && dartAge <= dataTimeoutMs("DartSelectTargetStatusSync") && dartObj.value(QStringLiteral("open")).isDouble()) {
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
            "<tr><td style='color:#9cb0c5'>科技核心状态</td><td align='right'><b style='color:#3ce8ff'>%1</b></td></tr>"
            "<tr><td style='color:#9cb0c5'>能量机关状态</td><td align='right'><b style='color:#ffc971'>%2</b></td></tr>"
            "</table>").arg(coreState, runeState);
        hudMechBody_->setText(html);
    }
}
