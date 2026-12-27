#include "window.h"
#include "combat_view.h"
#include "ui_theme.h"
#include "brand.h"
#include "map.h"
#include "video_view.h"
#include <QAction>
#include <QFrame>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QStackedWidget>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>

namespace {
QLabel *hudLabel(const QString &text, int pixelSize, const QColor &color, QWidget *parent, bool bold = false) {
    auto *item = new QLabel(text, parent);
    QFont font = item->font();
    font.setPixelSize(pixelSize);
    font.setBold(bold);
    item->setFont(font);
    item->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color.name()));
    item->setProperty("hudColor", color.name());
    item->setAttribute(Qt::WA_TranslucentBackground);
    return item;
}
} // namespace

void Window::buildCombatView() {
    combat_ = new CombatView;
    auto *stack = combat_->stack();

    auto *videoPage = new QWidget;
    auto *videoLayout = new QVBoxLayout(videoPage);
    videoLayout->setContentsMargins(0, 0, 0, 0);
    combatVideo_ = new VideoView;
    videoLayout->addWidget(combatVideo_);
    stack->addWidget(videoPage);

    auto *mapPage = new QWidget;
    auto *mapLayout = new QVBoxLayout(mapPage);
    mapLayout->setContentsMargins(0, 0, 0, 0);
    mapHud_ = new Map;
    mapHud_->setMinimumHeight(76);
    mapHud_->setProperty("demoMode", demoMode_);
    combatFullMap_ = new Map;
    combatFullMap_->setProperty("demoMode", demoMode_);
    combatFullMap_->setObjectName("combatFullMap");
    mapLayout->addWidget(combatFullMap_);
    stack->addWidget(mapPage);
    stack->setCurrentIndex(0);

    QWidget *hud = combat_->hud();
    combatVideo_->setBackdropUpdatedHandler([hud] {
        if (hud && hud->isVisible()) hud->update();
    });

    vignette_ = new VignetteOverlay(hud);

    auto makeCard = [this, hud](const QColor &accent, bool watermark = false, int alpha = 136) {
        auto *card = new HudCard(hud);
        card->setAccent(accent);
        card->setWatermark(watermark);
        card->setOpacityAlpha(alpha);
        card->setBackdropSource(combatVideo_);
        hudCards_.append(card);
        return card;
    };

    const QColor muted = ui_theme::kTextSecondary;
    const QColor primary = ui_theme::kTextPrimary;
    const QColor allyAccent = ownSide_ == 1 ? ui_theme::kBlue : ui_theme::kRed;
    const QColor enemyAccent = ownSide_ == 1 ? ui_theme::kRed : ui_theme::kBlue;

    // 顶部左侧固定为己方，右侧为对方。
    hudAllyBigBar_ = new LargeSkewedHealthBar(false, hud);
    hudAllyBigBar_->setAccent(allyAccent);
    hudAllyBigBar_->setHanjiangEmblem(true, roleLabel());
    hudAllyBigBar_->setBackdropSource(combatVideo_);

    hudEnemyBigBar_ = new LargeSkewedHealthBar(true, hud);
    hudEnemyBigBar_->setAccent(enemyAccent);
    hudEnemyBigBar_->setBackdropSource(combatVideo_);

    // 局次与阶段在上，比分与时间在下。
    hudClockCard_ = makeCard(ui_theme::kGold, false, 126);
    auto *clockLayout = new QGridLayout(hudClockCard_);
    clockLayout->setContentsMargins(6, 2, 6, 2);
    clockLayout->setSpacing(0);
    hudStage_ = hudLabel(round_->text(), 14, muted, hudClockCard_);
    hudClock_ = hudLabel(QStringLiteral("--:--"), 40, ui_theme::kGoldLight, hudClockCard_, true);
    hudLeftScore_ = hudLabel("--", 32, allyAccent, hudClockCard_, true);
    hudRightScore_ = hudLabel("--", 32, enemyAccent, hudClockCard_, true);
    for (auto *item : {hudStage_, hudClock_, hudLeftScore_, hudRightScore_})
        item->setAlignment(Qt::AlignCenter);
    hudFonts_.append({hudStage_, 14});
    hudFonts_.append({hudClock_, 40});
    hudFonts_.append({hudLeftScore_, 32});
    hudFonts_.append({hudRightScore_, 32});
    clockLayout->addWidget(hudStage_, 0, 0, 1, 3);
    clockLayout->addWidget(hudLeftScore_, 1, 0);
    clockLayout->addWidget(hudClock_, 1, 1);
    clockLayout->addWidget(hudRightScore_, 1, 2);
    clockLayout->setColumnStretch(0, 1);
    clockLayout->setColumnStretch(2, 1);

    // 3. 顶部中央下方：液态玻璃战局经济/控制度/伤害/买活微条（高密度信息直显，免切 F3）
    hudTacticalStripCard_ = makeCard(ui_theme::kGold, false, 104);
    auto *stripLayout = new QHBoxLayout(hudTacticalStripCard_);
    stripLayout->setContentsMargins(14, 0, 14, 0);
    hudTacticalStrip_ = hudLabel(QStringLiteral("经济 --  ·  科技 --  ·  加密 --  ·  买活 --"), 11, primary, hudTacticalStripCard_);
    hudTacticalStrip_->setAlignment(Qt::AlignCenter);
    hudTacticalStrip_->setTextFormat(Qt::RichText);
    hudFonts_.append({hudTacticalStrip_, 11});
    stripLayout->addWidget(hudTacticalStrip_, 1);

    // 4. 独立双方前哨站液态玻璃卡片 + 4 机编队卡片
    auto buildOutpost = [&](bool ally) {
        const QColor accent = ally ? allyAccent : enemyAccent;
        auto *card = makeCard(accent, false, 114);
        auto *vbox = new QVBoxLayout(card);
        vbox->setContentsMargins(12, 6, 12, 7);
        vbox->setSpacing(5);

        auto *top = new QHBoxLayout;
        top->setSpacing(6);
        auto *title = hudLabel(ally ? QStringLiteral("◆ 己方前哨站") : QStringLiteral("敌方前哨站 ◆"),
                               11, accent.lighter(135), card, true);
        auto *value = hudLabel(QStringLiteral("-- HP"), 24, primary, card, true);
        auto *pct = hudLabel(QStringLiteral("--%"), 17, muted, card, true);
        hudFonts_.append({title, 11});
        hudFonts_.append({value, 24});
        hudFonts_.append({pct, 17});

        if (ally) {
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            pct->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            top->addWidget(title);
            top->addStretch();
            top->addWidget(value);
            top->addWidget(pct);
        } else {
            value->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            pct->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            top->addWidget(pct);
            top->addWidget(value);
            top->addStretch();
            top->addWidget(title);
        }
        vbox->addLayout(top);

        auto *bar = new TacticalBar(card);
        bar->setAccent(accent);
        bar->setSkew(5.0);
        bar->setFixedHeight(9);
        vbox->addWidget(bar);

        if (ally) {
            hudOutpostAllyCard_ = card;
            hudOutpostAllyTitle_ = title;
            hudOutpostAlly_ = value;
            hudOutpostAllyPct_ = pct;
            hudOutpostAllyBar_ = bar;
        } else {
            hudOutpostEnemyCard_ = card;
            hudOutpostEnemyTitle_ = title;
            hudOutpostEnemy_ = value;
            hudOutpostEnemyPct_ = pct;
            hudOutpostEnemyBar_ = bar;
        }
    };
    buildOutpost(true);
    buildOutpost(false);

    const QList<int> squadIds{1, 3, 4, 7};
    const QStringList squadNames{QStringLiteral("重装"), QStringLiteral("步兵"), QStringLiteral("步兵"), QStringLiteral("哨兵")};
    auto buildSquad = [&](bool ally, std::array<QLabel *, 4> &names, std::array<QLabel *, 4> &values, std::array<QLabel *, 4> &ammos, std::array<TacticalBar *, 4> &bars) {
        auto *strip = makeCard(ally ? allyAccent : enemyAccent, false, 102);
        auto *column = new QVBoxLayout(strip);
        column->setContentsMargins(10, 6, 10, 6);
        column->setSpacing(3);
        const QColor accent = ally ? allyAccent : enemyAccent;
        for (int i = 0; i < 4; ++i) {
            auto *row = new QHBoxLayout;
            row->setSpacing(6);
            const bool isSelf = ally && squadIds.at(i) == static_cast<int>(number_);
            const QString rowTitle = QStringLiteral("%1%2 %3")
                .arg(isSelf ? QStringLiteral("★ ") : QString())
                .arg(squadIds.at(i))
                .arg(squadNames.at(i));
            auto *name = hudLabel(rowTitle, 10, isSelf ? ui_theme::kGoldLight : muted, strip, isSelf);
            name->setFixedWidth(64);
            hudFonts_.append({name, 10});
            names[static_cast<size_t>(i)] = name;
            auto *bar = new TacticalBar(strip);
            bar->setAccent(accent);
            bar->setFixedHeight(4);
            values[static_cast<size_t>(i)] = hudLabel(QStringLiteral("--"), 17, primary, strip, true);
            values[static_cast<size_t>(i)]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            values[static_cast<size_t>(i)]->setFixedWidth(50);
            bars[static_cast<size_t>(i)] = bar;
            row->addWidget(name);
            row->addWidget(bar, 1);
            row->addWidget(values[static_cast<size_t>(i)]);
            if (ally) {
                ammos[static_cast<size_t>(i)] = hudLabel(QStringLiteral("--发"), 13, ui_theme::kGoldLight, strip, true);
                ammos[static_cast<size_t>(i)]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                ammos[static_cast<size_t>(i)]->setFixedWidth(54);
                hudFonts_.append({ammos[static_cast<size_t>(i)], 13});
                row->addWidget(ammos[static_cast<size_t>(i)]);
            } else {
                ammos[static_cast<size_t>(i)] = nullptr;
            }
            hudFonts_.append({values[static_cast<size_t>(i)], 17});
            column->addLayout(row);
        }
        if (ally) hudAllySquad_ = strip;
        else hudEnemySquad_ = strip;
    };
    buildSquad(true, hudAllyName_, hudAllyHp_, hudAllyAmmo_, hudAllyHpBar_);
    buildSquad(false, hudEnemyName_, hudEnemyHp_, hudEnemyAmmo_, hudEnemyHpBar_);

    // 5. 左下角：本机战备微仪表盘（等级 / 远程补给 / 脱战倒计时 / 弹量 / 热量 / 缓冲能量 / 11 模块自检）
    hudSelfCard_ = makeCard(ui_theme::kGold, true, 120);
    auto *selfOuter = new QVBoxLayout(hudSelfCard_);
    selfOuter->setContentsMargins(13, 8, 13, 8);
    selfOuter->setSpacing(5);

    auto *selfHeader = new QHBoxLayout;
    selfHeader->setSpacing(8);
    hudSelfLevelLbl_ = hudLabel(QStringLiteral("Lv.--"), 17, ui_theme::kGoldLight, hudSelfCard_, true);
    hudSelfSupplyLbl_ = hudLabel(QStringLiteral("远程 --"), 11, muted, hudSelfCard_, true);
    hudSelfBuffLbl_ = hudLabel(QStringLiteral("待机"), 16, ui_theme::kGreen, hudSelfCard_, true);
    hudSelfBuffLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    hudFonts_.append({hudSelfLevelLbl_, 17});
    hudFonts_.append({hudSelfSupplyLbl_, 11});
    hudFonts_.append({hudSelfBuffLbl_, 16});
    selfHeader->addWidget(hudSelfLevelLbl_);
    selfHeader->addWidget(hudSelfSupplyLbl_);
    selfHeader->addStretch();
    selfHeader->addWidget(hudSelfBuffLbl_);

    // 准星读数显示时此行隐藏；切到地图、没有图传或被浮层遮住时在此显示
    hudAmmoHeatRow_ = new QWidget(hudSelfCard_);
    auto *ammoHeatLayout = new QVBoxLayout(hudAmmoHeatRow_);
    ammoHeatLayout->setContentsMargins(0, 0, 0, 0);
    ammoHeatLayout->setSpacing(5);
    auto *ammoHeatHead = new QHBoxLayout;
    ammoHeatHead->setSpacing(8);
    hudSelfAmmoLbl_ = hudLabel(QStringLiteral("弹量 --"), 16, ui_theme::kGoldLight, hudSelfCard_, true);
    hudSelfAmmoLbl_->setTextFormat(Qt::RichText);
    hudSelfHeatLbl_ = hudLabel(QStringLiteral("热量 -- / --"), 13, muted, hudSelfCard_);
    hudSelfHeatLbl_->setTextFormat(Qt::RichText);
    hudSelfHeatLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    hudFonts_.append({hudSelfAmmoLbl_, 16});
    hudFonts_.append({hudSelfHeatLbl_, 13});
    ammoHeatHead->addWidget(hudSelfAmmoLbl_);
    ammoHeatHead->addStretch();
    ammoHeatHead->addWidget(hudSelfHeatLbl_);

    hudSelfHeatBar_ = new TacticalBar(hudSelfCard_);
    hudSelfHeatBar_->setAccent(ui_theme::kCyan);
    hudSelfHeatBar_->setFixedHeight(6);

    hudSelfBufferLbl_ = hudLabel(QStringLiteral("底盘缓冲 -- / -- J"), 13, muted, hudSelfCard_);
    hudSelfBufferLbl_->setTextFormat(Qt::RichText);
    hudFonts_.append({hudSelfBufferLbl_, 13});
    hudSelfBufferBar_ = new TacticalBar(hudSelfCard_);
    hudSelfBufferBar_->setAccent(ui_theme::kGreen);
    hudSelfBufferBar_->setFixedHeight(5);

    selfOuter->addLayout(selfHeader);
    ammoHeatLayout->addLayout(ammoHeatHead);
    ammoHeatLayout->addWidget(hudSelfHeatBar_);
    selfOuter->addWidget(hudAmmoHeatRow_);
    selfOuter->addWidget(hudSelfBufferLbl_);
    selfOuter->addWidget(hudSelfBufferBar_);

    hudModuleStrip_ = new ModuleStrip(hudSelfCard_);
    hudModuleStrip_->setFixedHeight(18);
    selfOuter->addWidget(hudModuleStrip_);

    // 5.5 中下方贴底边：独立本机显眼血量横条
    hudSelfHpCard_ = makeCard(allyAccent, true, 134);
    auto *hpLayout = new QHBoxLayout(hudSelfHpCard_);
    hpLayout->setContentsMargins(14, 4, 14, 4);
    hpLayout->setSpacing(12);

    const QString selfTitle = QStringLiteral("本机 · %1").arg(roleLabel());
    hudSelfHpTag_ = hudLabel(selfTitle, 11, ui_theme::kGoldLight, hudSelfHpCard_, true);
    hudSelfBar_ = new TacticalBar(hudSelfHpCard_);
    hudSelfBar_->setAccent(allyAccent);
    hudSelfBar_->setFixedHeight(11);
    hudSelfHp_ = hudLabel(QStringLiteral("-- / --"), 26, primary, hudSelfHpCard_, true);
    hudSelfHp_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    hudSelfHpPct_ = hudLabel(QStringLiteral("--"), 18, ui_theme::kTextSecondary, hudSelfHpCard_, true);
    hudSelfHpPct_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    hudFonts_.append({hudSelfHpTag_, 11});
    hudFonts_.append({hudSelfHp_, 26});
    hudFonts_.append({hudSelfHpPct_, 18});
    hpLayout->addWidget(hudSelfHpTag_);
    hpLayout->addWidget(hudSelfBar_, 1);
    hpLayout->addWidget(hudSelfHp_);
    hpLayout->addWidget(hudSelfHpPct_);

    // 6. 中下方（紧贴本机血量卡上方）：液态玻璃半透明悬浮消息流
    hudFeed_ = new FloatingMessageFeed(hud);
    hudFeed_->setBackdropSource(combatVideo_);

    // 7. 右下角：更大更清晰的液态玻璃悬浮战术小地图
    hudMapCard_ = makeCard(ui_theme::kGold, false, 116);
    auto *mapCardLayout = new QVBoxLayout(hudMapCard_);
    mapCardLayout->setContentsMargins(10, 7, 10, 8);
    mapCardLayout->setSpacing(4);
    auto *mapHead = new QHBoxLayout;
    auto *mapTitle = hudLabel(QStringLiteral("战术地图"), 10, ui_theme::kGoldLight, hudMapCard_, true);
    hudLegend_ = hudLabel(QStringLiteral("雷达 -- · M 缩放"), 10, muted, hudMapCard_);
    hudLegend_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    hudFonts_.append({mapTitle, 10});
    hudFonts_.append({hudLegend_, 10});
    mapHead->addWidget(mapTitle);
    mapHead->addStretch();
    mapHead->addWidget(hudLegend_);
    mapCardLayout->addLayout(mapHead);
    mapCardLayout->addWidget(mapHud_, 1);

    // 7.5 左侧栏扩展：战局态势对比卡 + 本机遥测卡（填补左列空间、高密度战术信息）
    {
        hudEconPanel_ = makeCard(ui_theme::kGold, false, 104);
        auto *el = new QVBoxLayout(hudEconPanel_);
        el->setContentsMargins(12, 7, 12, 7);
        el->setSpacing(3);
        auto *title = hudLabel(QStringLiteral("战局态势"), 10, ui_theme::kGoldLight, hudEconPanel_, true);
        hudFonts_.append({title, 10});
        el->addWidget(title);

        auto addDuelBar = [&](const QString &name, QLabel *&value, TacticalBar *&bar) {
            auto *row = new QHBoxLayout;
            auto *caption = hudLabel(name, 11, muted, hudEconPanel_);
            value = hudLabel("--", 16, primary, hudEconPanel_, true);
            value->setTextFormat(Qt::RichText);
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            hudFonts_.append({caption, 11});
            hudFonts_.append({value, 16});
            row->addWidget(caption);
            row->addWidget(value, 1);
            bar = new TacticalBar(hudEconPanel_);
            bar->setFixedHeight(5);
            el->addLayout(row);
            el->addWidget(bar);
        };
        addDuelBar(QStringLiteral("控制度"), hudComparisons_[0], hudCpBar_);
        addDuelBar(QStringLiteral("总伤害"), hudComparisons_[1], hudDmgBar_);
        addDuelBar(QStringLiteral("总血量"), hudComparisons_[2], hudTeamHpBar_);
    }
    {
        hudTelemetryPanel_ = makeCard(ui_theme::kCyan, false, 104);
        auto *tl = new QVBoxLayout(hudTelemetryPanel_);
        tl->setContentsMargins(12, 7, 12, 7);
        tl->setSpacing(4);
        auto *title = hudLabel(QStringLiteral("本机激活增益"), 10, ui_theme::kCyan, hudTelemetryPanel_, true);
        hudFonts_.append({title, 10});
        hudTelemetryBody_ = hudLabel(QString(), 12, primary, hudTelemetryPanel_);
        hudTelemetryBody_->setTextFormat(Qt::RichText);
        hudTelemetryBody_->setWordWrap(true);
        hudTelemetryBody_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        hudFonts_.append({hudTelemetryBody_, 12});
        tl->addWidget(title);
        tl->addWidget(hudTelemetryBody_, 1);
        hudTelemetryPanel_->hide();
    }

    // 右侧机制卡与按需显示的快捷键说明。
    {
        hudMechPanel_ = makeCard(ui_theme::kGold, false, 104);
        auto *ml = new QVBoxLayout(hudMechPanel_);
        ml->setContentsMargins(12, 7, 12, 7);
        ml->setSpacing(4);
        auto *title = hudLabel(QStringLiteral("战场机制与机关"), 10, ui_theme::kGoldLight, hudMechPanel_, true);
        hudFonts_.append({title, 10});
        hudMechBody_ = hudLabel(QString(), 12, primary, hudMechPanel_);
        hudMechBody_->setTextFormat(Qt::RichText);
        hudMechBody_->setWordWrap(true);
        hudMechBody_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        hudFonts_.append({hudMechBody_, 12});
        ml->addWidget(title);
        ml->addWidget(hudMechBody_, 1);
    }
    {
        hudShortcutPanel_ = makeCard(ui_theme::kCyan, false, 126);
        auto *sl = new QVBoxLayout(hudShortcutPanel_);
        sl->setContentsMargins(12, 8, 12, 8);
        sl->setSpacing(5);
        auto *title = hudLabel(QStringLiteral("快捷键    F1  收起"), 10, ui_theme::kCyan, hudShortcutPanel_, true);
        hudFonts_.append({title, 10});
        sl->addWidget(title);
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(4);
        const QList<QPair<QString, QString>> keys = {
            {"F2", "图传 / 地图"}, {"F3", "数据视图"},
            {"F4", "动态准星"},    {"F5", "画面适配"},
            {"O",  "兑换 / 买活"}, {"M",  "地图缩放"},
            {"H",  "专注模式"},    {"F11", "全屏切换"}
        };
        for (int i = 0; i < keys.size(); ++i) {
            auto *cell = hudLabel(QStringLiteral("<b style='color:#ffc971'>%1</b>　<span style='color:#a2b6ca'>%2</span>")
                                      .arg(keys[i].first, keys[i].second), 10, primary, hudShortcutPanel_);
            cell->setTextFormat(Qt::RichText);
            hudFonts_.append({cell, 10});
            grid->addWidget(cell, i / 2, i % 2);
        }
        sl->addLayout(grid);
        hudShortcutPanel_->hide();
        auto *help = new QShortcut(QKeySequence(Qt::Key_F1), combat_);
        help->setAutoRepeat(false);
        connect(help, &QShortcut::activated, this, [this] {
            hudShortcutPanel_->setVisible(hudShortcutPanel_->isHidden());
            hudShortcutPanel_->raise();
            syncOverlayVisibility();
        });
    }

    // 8. 中心动态战术准星 + 关键事件顶部提示 + 阵亡复活半透明浮层
    crosshair_ = new Crosshair(hud);
    aimReadout_ = new AimReadout(hud);
    eventAlert_ = new EventAlertOverlay(hud);
    eventAlert_->setBackdropSource(combatVideo_);
    eventAlert_->setDismissedHandler([this](const QString &time, const QString &text, const QColor &accent) {
        if (hudFeed_) hudFeed_->pushMessage(time, text, accent);
    });
    deathOverlay_ = new DeathOverlay(hud);
    deathOverlay_->setBackdropSource(combatVideo_);
    syncOverlayVisibility();

    combat_->setLayoutHandler([this](const QRectF &content) { layoutCombatHud(content); });
    updateCombatHud();
}

void Window::syncOverlayVisibility() {
    const bool deadShown = deathOverlay_ && deathOverlay_->isVisible();
    crosshair_->setVisible(combatVideo_->hasFrame() && combat_->stack()->currentIndex() == 0
                           && crosshairAction_->isChecked() && hudShortcutPanel_->isHidden() && !deadShown);
    const bool videoShown = combatVideo_->hasFrame() && combat_->stack()->currentIndex() == 0;
    const bool readoutShown = videoShown && hudShortcutPanel_->isHidden() && !deadShown;
    aimReadout_->setVisible(readoutShown);
    if (hudAmmoHeatRow_->isHidden() != readoutShown) {
        hudAmmoHeatRow_->setVisible(!readoutShown);
        if (!lastHudContent_.isEmpty()) layoutCombatHud(lastHudContent_);
    }
}

static int fittedCardHeight(QWidget *card, int width, int minimum) {
    if (!card) return minimum;
    auto *layout = card->layout();
    layout->invalidate();
    layout->activate();
    const int content = layout->hasHeightForWidth() ? layout->totalHeightForWidth(width) : layout->totalSizeHint().height();
    return qMax(minimum, content);
}

void Window::layoutCombatHud(const QRectF &content) {
    if (!combat_ || content.width() <= 0 || content.height() <= 0) return;
    lastHudContent_ = content;
    const int W = qRound(content.width());
    const int H = qRound(content.height());
    hudScale_ = qBound(0.65, qMin(W / 1920.0, H / 1080.0), 1.30);
    const auto sc = [this](int px) { return qMax(1, qRound(px * hudScale_)); };

    // 字体和条高有下限，不随窗口等比缩小；大屏上限随缩放放宽；先应用它们，再按实际内容计算卡片高度
    const qreal largeScale = qMax(1.0, hudScale_);
    const int scaleKey = qRound(hudScale_ * 1000.0);
    if (scaleKey != lastHudFontPx_) {
        lastHudFontPx_ = scaleKey;
        for (const auto &entry : hudFonts_) {
            int px = 13;
            if (entry.second >= 24) {
                px = qRound(entry.second * qMax(0.78, hudScale_));
            } else if (entry.second >= 16) {
                px = qBound(15, qRound(entry.second * qMax(0.84, hudScale_)), qRound(22 * largeScale));
            } else {
                px = qBound(12, qRound((entry.second + 2) * qMax(0.85, hudScale_)), qRound(15 * largeScale));
            }
            QFont font = entry.first->font();
            font.setPixelSize(px);
            entry.first->setFont(font);
            entry.first->setStyleSheet(QStringLiteral("color:%1;background:transparent;font-size:%2px;")
                                           .arg(entry.first->property("hudColor").toString())
                                           .arg(px));
        }
    }
    if (hudOutpostAllyBar_) hudOutpostAllyBar_->setFixedHeight(qMax(6, sc(9)));
    if (hudOutpostEnemyBar_) hudOutpostEnemyBar_->setFixedHeight(qMax(6, sc(9)));
    if (hudSelfBar_) hudSelfBar_->setFixedHeight(qMax(10, sc(12)));
    if (hudSelfHeatBar_) hudSelfHeatBar_->setFixedHeight(qMax(4, sc(6)));
    if (hudSelfBufferBar_) hudSelfBufferBar_->setFixedHeight(qMax(4, sc(6)));
    if (hudModuleStrip_) {
        hudModuleStrip_->setFixedHeight(hudModuleStrip_->rowCount() == 2 ? qMax(36, sc(42)) : qMax(18, sc(20)));
        hudModuleStrip_->setScale(hudScale_);
    }

    if (vignette_) vignette_->setGeometry(0, 0, W, H);

    // 更紧凑贴边的外边距（14px），大幅提升屏幕利用率
    const int margin = sc(14);
    const int gap = sc(7);
    const int topH = qMax(68, sc(82));
    const int clockW = qMax(212, sc(304));
    const int clockH = topH;
    const int clockX = (W - clockW) / 2;

    // 顶部一体化翼：左翼（悍匠徽标 + 己方大斜切总血条）+ 中央计时核 + 右翼（敌方大斜切总血条 + 在线/FPS）
    if (hudClockCard_) hudClockCard_->setGeometry(clockX, margin, clockW, clockH);

    const int allyBarW = clockX - margin - gap;
    if (hudAllyBigBar_) {
        hudAllyBigBar_->setGeometry(margin, margin, allyBarW, topH);
        hudAllyBigBar_->setScale(hudScale_);
    }

    const int enemyBarX = clockX + clockW + gap;
    const int enemyBarW = W - margin - enemyBarX;
    if (hudEnemyBigBar_) {
        hudEnemyBigBar_->setGeometry(enemyBarX, margin, enemyBarW, topH);
        hudEnemyBigBar_->setScale(hudScale_);
    }

    // 顶部中央下方：战局经济 / 科技 / 加密 / 买活 液态玻璃微条
    const int stripW = qMax(0, qMin(W - 540, qMax(500, sc(620))));
    const int stripH = qMax(34, sc(40));
    const bool stripShown = !focusMode_ && stripW >= 420;
    if (hudTacticalStripCard_) {
        hudTacticalStripCard_->setVisible(stripShown);
        hudTacticalStripCard_->setGeometry((W - stripW) / 2, margin + clockH + sc(6), stripW, stripH);
    }

    // 两侧独立前哨站卡 + 4机编队条
    const int squadW = qMax(264, sc(340));
    const int outpostH = qMax(52, sc(60));
    const int squadH = qMax(118, sc(138));
    const int outpostY = margin + topH + gap;
    const int squadY = outpostY + outpostH + gap;
    if (hudOutpostAllyCard_) {
        hudOutpostAllyCard_->setVisible(!focusMode_);
        hudOutpostAllyCard_->setGeometry(margin, outpostY, squadW, outpostH);
    }
    if (hudOutpostEnemyCard_) {
        hudOutpostEnemyCard_->setVisible(!focusMode_);
        hudOutpostEnemyCard_->setGeometry(W - margin - squadW, outpostY, squadW, outpostH);
    }
    if (hudAllySquad_) {
        hudAllySquad_->setVisible(!focusMode_);
        hudAllySquad_->setGeometry(margin, squadY, squadW, squadH);
    }
    if (hudEnemySquad_) {
        hudEnemySquad_->setVisible(!focusMode_);
        hudEnemySquad_->setGeometry(W - margin - squadW, squadY, squadW, squadH);
    }

    // 左下角：本机战备微仪表盘
    const int selfW = qMax(326, sc(395));
    const int selfH = fittedCardHeight(hudSelfCard_, selfW, qMax(76, sc(90)));
    if (hudSelfCard_) hudSelfCard_->setGeometry(margin, H - margin - selfH, selfW, selfH);

    // 左右侧栏延伸模块（紧凑贴合内容高度；无激活 Buff 时隐藏左侧增益卡，释放视野）
    const int sideTopY = squadY + squadH + gap;
    const bool showLeftExtra = !focusMode_ && H >= 700 && W >= 1100;
    const int econH = fittedCardHeight(hudEconPanel_, squadW, qMax(124, sc(146)));
    const int teleY = sideTopY + econH + gap;
    const int teleH = fittedCardHeight(hudTelemetryPanel_, squadW, qMax(58, sc(34 + qMax(1, hudBuffRows_) * 24)));
    if (hudEconPanel_) {
        hudEconPanel_->setVisible(showLeftExtra);
        hudEconPanel_->setGeometry(margin, sideTopY, squadW, econH);
    }
    if (hudTelemetryPanel_) {
        const bool showBuff = showLeftExtra && hudBuffRows_ > 0 && teleY + teleH + gap <= H - margin - selfH;
        hudTelemetryPanel_->setVisible(showBuff);
        hudTelemetryPanel_->setGeometry(margin, teleY, squadW, teleH);
    }
    const int mechH = fittedCardHeight(hudMechPanel_, squadW, qMax(74, sc(36 + qMax(2, hudMechRows_) * 24)));
    hudMechPanel_->setGeometry(W - margin - squadW, sideTopY, squadW, mechH);
    const int helpW = qMax(336, sc(410));
    hudShortcutPanel_->setGeometry((W - helpW) / 2, (H - 200) / 2, helpW, 200);

    // 右下角：增大尺寸的液态玻璃战术小地图（M 键缩放）
    const int bottomEdgePad = 2;
    const int selfHpH = qMax(40, sc(46));
    const int selfHpY = H - bottomEdgePad - selfHpH;
    const int centerLeft = focusMode_ ? margin : margin + selfW + sc(10);
    constexpr int kMinCenterW = 320;
    bool mapRaised = false;
    int mapW = 0;
    if (hudMapCard_) {
        if (focusMode_ || minimapMode_ == 2 || combat_->stack()->currentIndex() == 1) {
            hudMapCard_->hide();
        } else {
            hudMapCard_->show();
            mapW = minimapMode_ == 1
                ? qMax(0, qMax(300, qMin(W - margin * 2 - selfW - sc(380), sc(600))))
                : qMax(0, qMin(W - 2 * margin - selfW - gap, qMax(268, sc(380))));
            int mapH = minimapMode_ == 1 ? qMin(H - margin * 2 - sc(130), sc(410)) : sc(240);
            mapH = qMax(0, mapH);
            // 底部放不下血量条时，小地图上移到血量条上方，避免遮挡本机血量
            mapRaised = W - margin - mapW - sc(10) - centerLeft < kMinCenterW;
            const int mapBottom = mapRaised ? selfHpY - gap : H - margin;
            if (mapRaised) {
                mapH = qMax(0, qMin(mapH, mapBottom - sideTopY));
                // 常规小地图略微缩小即可容纳机制卡时，优先保留机制卡
                const int mapHWithMech = mapBottom - sideTopY - mechH - gap;
                if (minimapMode_ == 0 && mapHWithMech >= hudMapCard_->layout()->totalMinimumSize().height()) mapH = qMin(mapH, mapHWithMech);
            }
            if (mapW < 80 || mapH < 60) {
                hudMapCard_->hide();
                mapW = 0;
            } else {
                hudMapCard_->setGeometry(W - margin - mapW, mapBottom - mapH, mapW, mapH);
            }
        }
    }

    const int rightLimit = mapW ? hudMapCard_->y() : H - margin;
    hudMechPanel_->setVisible(!focusMode_ && sideTopY + mechH + gap <= rightLimit);

    // 底部居中贴底边：加长压低独立本机血量条 + 紧贴其上方的半透明消息流
    const int centerRight = W - margin - (mapW > 0 && !mapRaised ? mapW + sc(10) : 0);
    const int centerAvail = qMax(kMinCenterW, centerRight - centerLeft);
    const int selfHpW = qMin(centerAvail, qMax(480, sc(920)));
    const int selfHpX = centerLeft + (centerAvail - selfHpW) / 2;
    if (hudSelfHpCard_) hudSelfHpCard_->setGeometry(selfHpX, selfHpY, selfHpW, selfHpH);

    if (hudFeed_) {
        hudFeed_->setVisible(!focusMode_ && !mapRaised);
        const int feedGap = qMax(4, sc(5));
        const int feedH = qMax(90, sc(112));
        const int feedW = qMin(centerAvail, qMax(selfHpW, sc(560)));
        const int feedX = centerLeft + (centerAvail - feedW) / 2;
        const int feedY = selfHpY - feedGap - feedH;
        hudFeed_->setGeometry(feedX, feedY, feedW, feedH);
        hudFeed_->setScale(hudScale_);
    }

    if (eventAlert_) {
        const int alertW = qMax(0, qMin(W - 2 * squadW - 4 * margin, qMax(380, sc(560))));
        const int alertH = qMax(74, sc(88));
        const int alertTop = stripShown
            ? (margin + clockH + sc(6) + stripH + sc(8))
            : (margin + topH + sc(10));
        eventAlert_->setVisible(alertW >= 160);
        if (alertW >= 160) eventAlert_->setGeometry((W - alertW) / 2, alertTop, alertW, alertH);
        eventAlert_->setScale(hudScale_);
    }

    if (deathOverlay_) {
        const int deathW = qMin(W - sc(120), qMax(380, sc(470)));
        const int deathH = qMax(184, sc(220));
        deathOverlay_->setGeometry((W - deathW) / 2, (H - deathH) / 2 - sc(10), deathW, deathH);
        deathOverlay_->setScale(hudScale_);
    }

    if (crosshair_) {
        const int ch = sc(156);
        crosshair_->setGeometry((W - ch) / 2, (H - ch) / 2, ch, ch);
        const int readoutW = qMax(ch, qMin(W - 2 * (squadW + margin + gap), ch + 2 * qMax(96, sc(130))));
        aimReadout_->setGeometry((W - readoutW) / 2, (H - ch) / 2, readoutW, ch);
        aimReadout_->setMetrics(hudScale_, ch);
    }

    for (auto *card : hudCards_)
        card->setRadius(qMax(10.0, 14.0 * hudScale_));
}
