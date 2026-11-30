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
    mapHud_->setProperty("demoMode", demoMode_);
    auto *fullMap = new Map;
    fullMap->setProperty("demoMode", demoMode_);
    fullMap->setObjectName("combatFullMap");
    mapLayout->addWidget(fullMap);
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

    // 1. 顶部一体化左右液态玻璃大斜切翼（左翼融合悍匠旋转徽标 + 己方总血条，右翼融合敌方总血条 + 在线/FPS 状态）
    hudAllyBigBar_ = new LargeSkewedHealthBar(false, hud);
    hudAllyBigBar_->setAccent(allyAccent);
    hudAllyBigBar_->setTitle(QStringLiteral("己方基地 // RED BASE"));
    hudAllyBigBar_->setHanjiangEmblem(true, roleLabel());
    hudAllyBigBar_->setBackdropSource(combatVideo_);

    hudEnemyBigBar_ = new LargeSkewedHealthBar(true, hud);
    hudEnemyBigBar_->setAccent(enemyAccent);
    hudEnemyBigBar_->setTitle(QStringLiteral("敌方基地 // BLUE BASE"));
    hudEnemyBigBar_->setStatusBadge(QStringLiteral("● 在线 ▂▄▆█"), QStringLiteral("图传待机 · F3/O/H"));
    hudEnemyBigBar_->setBackdropSource(combatVideo_);

    // 2. 顶部居中：液态玻璃计时核心
    hudClockCard_ = makeCard(ui_theme::kGold, false, 156);
    auto *clockLayout = new QVBoxLayout(hudClockCard_);
    clockLayout->setContentsMargins(10, 4, 10, 4);
    clockLayout->setSpacing(0);
    hudStage_ = hudLabel(QStringLiteral("HANJIANG // RM27"), 9, ui_theme::kGold, hudClockCard_, true);
    hudStage_->setAlignment(Qt::AlignCenter);
    hudClock_ = hudLabel(QStringLiteral("--:--"), 42, primary, hudClockCard_, true);
    hudClock_->setAlignment(Qt::AlignCenter);
    hudScore_ = hudLabel(QStringLiteral("-- : --"), 11, ui_theme::kGoldLight, hudClockCard_, true);
    hudScore_->setAlignment(Qt::AlignCenter);
    hudFonts_.append({hudStage_, 9});
    hudFonts_.append({hudClock_, 42});
    hudFonts_.append({hudScore_, 11});
    clockLayout->addWidget(hudStage_);
    clockLayout->addWidget(hudClock_);
    clockLayout->addWidget(hudScore_);

    // 3. 顶部中央下方：液态玻璃战局经济/控制度/伤害/买活微条（高密度信息直显，免切 F3）
    hudTacticalStripCard_ = makeCard(ui_theme::kGold, false, 128);
    auto *stripLayout = new QHBoxLayout(hudTacticalStripCard_);
    stripLayout->setContentsMargins(14, 0, 14, 0);
    hudTacticalStrip_ = hudLabel(QStringLiteral("经济 --  ·  科技 --  ·  控制度 -- : --  ·  伤害 -- : --  ·  买活 --"), 11, primary, hudTacticalStripCard_);
    hudTacticalStrip_->setAlignment(Qt::AlignCenter);
    hudTacticalStrip_->setTextFormat(Qt::RichText);
    hudFonts_.append({hudTacticalStrip_, 11});
    stripLayout->addWidget(hudTacticalStrip_, 1);

    // 4. 双方前哨与 4 机编队液态玻璃条（新增每机剩余弹量显示）
    const QList<int> squadIds{1, 3, 4, 7};
    const QStringList squadNames{QStringLiteral("重装"), QStringLiteral("步兵"), QStringLiteral("步兵"), QStringLiteral("哨兵")};
    auto buildSquad = [&](bool ally, std::array<QLabel *, 4> &values, std::array<QLabel *, 4> &ammos, std::array<TacticalBar *, 4> &bars) {
        auto *strip = makeCard(ally ? allyAccent : enemyAccent, false, 120);
        auto *column = new QVBoxLayout(strip);
        column->setContentsMargins(10, 6, 10, 6);
        column->setSpacing(3);
        const QColor accent = ally ? allyAccent : enemyAccent;
        {
            auto *row = new QHBoxLayout;
            row->setSpacing(6);
            auto *name = hudLabel(QStringLiteral("前哨站"), 10, muted, strip, true);
            name->setFixedWidth(48);
            hudFonts_.append({name, 10});
            auto *bar = new TacticalBar(strip);
            bar->setAccent(accent);
            bar->setFixedHeight(6);
            auto *value = hudLabel(QStringLiteral("--"), 10, primary, strip, true);
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            value->setFixedWidth(34);
            auto *tag = hudLabel(QStringLiteral("HP"), 9, muted, strip);
            tag->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            tag->setFixedWidth(38);
            hudFonts_.append({value, 10});
            hudFonts_.append({tag, 9});
            row->addWidget(name);
            row->addWidget(bar, 1);
            row->addWidget(value);
            row->addWidget(tag);
            column->addLayout(row);
            if (ally) { hudOutpostAlly_ = value; hudOutpostAllyBar_ = bar; }
            else { hudOutpostEnemy_ = value; hudOutpostEnemyBar_ = bar; }
        }
        for (int i = 0; i < 4; ++i) {
            auto *row = new QHBoxLayout;
            row->setSpacing(6);
            auto *name = hudLabel(QStringLiteral("%1 %2").arg(squadIds.at(i)).arg(squadNames.at(i)), 10, muted, strip);
            name->setFixedWidth(48);
            hudFonts_.append({name, 10});
            auto *bar = new TacticalBar(strip);
            bar->setAccent(accent);
            bar->setFixedHeight(4);
            values[static_cast<size_t>(i)] = hudLabel(QStringLiteral("--"), 10, primary, strip, true);
            values[static_cast<size_t>(i)]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            values[static_cast<size_t>(i)]->setFixedWidth(34);
            ammos[static_cast<size_t>(i)] = hudLabel(QStringLiteral("--发"), 9, ui_theme::kGoldLight, strip);
            ammos[static_cast<size_t>(i)]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            ammos[static_cast<size_t>(i)]->setFixedWidth(38);
            hudFonts_.append({values[static_cast<size_t>(i)], 10});
            hudFonts_.append({ammos[static_cast<size_t>(i)], 9});
            bars[static_cast<size_t>(i)] = bar;
            row->addWidget(name);
            row->addWidget(bar, 1);
            row->addWidget(values[static_cast<size_t>(i)]);
            row->addWidget(ammos[static_cast<size_t>(i)]);
            column->addLayout(row);
        }
        if (ally) hudAllySquad_ = strip;
        else hudEnemySquad_ = strip;
    };
    buildSquad(true, hudAllyHp_, hudAllyAmmo_, hudAllyHpBar_);
    buildSquad(false, hudEnemyHp_, hudEnemyAmmo_, hudEnemyHpBar_);

    // 5. 左下角：本机液态玻璃仪表盘（双栏高密度：左 HP + 右独立热量条/弹量/增益 + 底 8 模块微胶囊）
    hudSelfCard_ = makeCard(ui_theme::kGold, true, 148);
    auto *selfOuter = new QVBoxLayout(hudSelfCard_);
    selfOuter->setContentsMargins(14, 9, 14, 8);
    selfOuter->setSpacing(6);

    auto *selfCols = new QHBoxLayout;
    selfCols->setSpacing(14);

    // 左栏：车号 + 兵种 + 本机大血量 + 残影血条
    auto *leftCol = new QVBoxLayout;
    leftCol->setSpacing(4);
    auto *selfTop = new QHBoxLayout;
    selfTop->setSpacing(8);
    hudSelfId_ = hudLabel(QStringLiteral("--"), 26, ui_theme::kGoldLight, hudSelfCard_, true);
    auto *selfRole = hudLabel(roleLabel(), 11, muted, hudSelfCard_);
    hudSelfHp_ = hudLabel(QStringLiteral("-- / --"), 28, primary, hudSelfCard_, true);
    hudSelfHp_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    hudFonts_.append({hudSelfId_, 26});
    hudFonts_.append({selfRole, 11});
    hudFonts_.append({hudSelfHp_, 28});
    selfTop->addWidget(hudSelfId_);
    selfTop->addWidget(selfRole);
    selfTop->addStretch();
    selfTop->addWidget(hudSelfHp_);
    hudSelfBar_ = new TacticalBar(hudSelfCard_);
    hudSelfBar_->setAccent(allyAccent);
    hudSelfBar_->setFixedHeight(7);
    leftCol->addLayout(selfTop);
    leftCol->addWidget(hudSelfBar_);

    // 右栏：剩余弹量 + 独立热量条 + 增益/复活状态
    auto *rightCol = new QVBoxLayout;
    rightCol->setSpacing(4);
    auto *ammoRow = new QHBoxLayout;
    ammoRow->setSpacing(6);
    hudSelfAmmoLbl_ = hudLabel(QStringLiteral("弹量 --"), 13, ui_theme::kGoldLight, hudSelfCard_, true);
    hudSelfBuffLbl_ = hudLabel(QStringLiteral("复活 就绪"), 10, ui_theme::kGreen, hudSelfCard_, true);
    hudSelfBuffLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    hudFonts_.append({hudSelfAmmoLbl_, 13});
    hudFonts_.append({hudSelfBuffLbl_, 10});
    ammoRow->addWidget(hudSelfAmmoLbl_);
    ammoRow->addStretch();
    ammoRow->addWidget(hudSelfBuffLbl_);
    hudSelfHeatLbl_ = hudLabel(QStringLiteral("热量 -- / --"), 10, muted, hudSelfCard_);
    hudFonts_.append({hudSelfHeatLbl_, 10});
    hudSelfHeatBar_ = new TacticalBar(hudSelfCard_);
    hudSelfHeatBar_->setAccent(ui_theme::kCyan);
    hudSelfHeatBar_->setFixedHeight(6);
    rightCol->addLayout(ammoRow);
    rightCol->addWidget(hudSelfHeatLbl_);
    rightCol->addWidget(hudSelfHeatBar_);

    selfCols->addLayout(leftCol, 55);
    selfCols->addLayout(rightCol, 45);
    selfOuter->addLayout(selfCols);

    hudModuleStrip_ = new ModuleStrip(hudSelfCard_);
    hudModuleStrip_->setFixedHeight(19);
    selfOuter->addWidget(hudModuleStrip_);

    // 6. 中下方：液态玻璃半透明悬浮消息流
    hudFeed_ = new FloatingMessageFeed(hud);
    hudFeed_->setBackdropSource(combatVideo_);

    // 7. 右下角：更大更清晰的液态玻璃悬浮战术小地图
    hudMapCard_ = makeCard(ui_theme::kGold, false, 144);
    auto *mapCardLayout = new QVBoxLayout(hudMapCard_);
    mapCardLayout->setContentsMargins(10, 7, 10, 8);
    mapCardLayout->setSpacing(4);
    auto *mapHead = new QHBoxLayout;
    auto *mapTitle = hudLabel(QStringLiteral("TACTICAL MAP // 战术地图"), 10, ui_theme::kGoldLight, hudMapCard_, true);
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
        hudEconPanel_ = makeCard(ui_theme::kGold, false, 126);
        auto *el = new QVBoxLayout(hudEconPanel_);
        el->setContentsMargins(12, 8, 12, 8);
        el->setSpacing(5);
        auto *title = hudLabel(QStringLiteral("TACTICAL DIFF // 战局态势"), 10, ui_theme::kGoldLight, hudEconPanel_, true);
        hudFonts_.append({title, 10});
        el->addWidget(title);

        auto addDuelBar = [&](const QString &name, TacticalBar *&bar) {
            auto *lbl = hudLabel(name, 10, muted, hudEconPanel_);
            hudFonts_.append({lbl, 10});
            bar = new TacticalBar(hudEconPanel_);
            bar->setAccent(allyAccent);
            bar->setFixedHeight(5);
            el->addWidget(lbl);
            el->addWidget(bar);
        };
        addDuelBar(QStringLiteral("控制度占比 (己方 / 敌方)"), hudCpBar_);
        addDuelBar(QStringLiteral("累计伤害占比"), hudDmgBar_);
        addDuelBar(QStringLiteral("编队总血量占比"), hudTeamHpBar_);

        hudEconBody_ = hudLabel(QStringLiteral("等待战局统计..."), 11, primary, hudEconPanel_);
        hudEconBody_->setTextFormat(Qt::RichText);
        hudEconBody_->setWordWrap(true);
        hudFonts_.append({hudEconBody_, 11});
        el->addWidget(hudEconBody_);
    }
    {
        hudTelemetryPanel_ = makeCard(ui_theme::kCyan, false, 122);
        auto *tl = new QVBoxLayout(hudTelemetryPanel_);
        tl->setContentsMargins(12, 8, 12, 8);
        tl->setSpacing(5);
        auto *title = hudLabel(QStringLiteral("TELEMETRY // 本机定位与后勤"), 10, ui_theme::kCyan, hudTelemetryPanel_, true);
        hudFonts_.append({title, 10});
        hudTelemetryBody_ = hudLabel(QStringLiteral("等待定位与后勤数据..."), 11, primary, hudTelemetryPanel_);
        hudTelemetryBody_->setTextFormat(Qt::RichText);
        hudTelemetryBody_->setWordWrap(true);
        hudFonts_.append({hudTelemetryBody_, 11});
        tl->addWidget(title);
        tl->addWidget(hudTelemetryBody_, 1);
    }

    // 7.6 右侧栏扩展：战场机制与机关卡 + 快捷控制微舱（平衡右列视觉与实战操作）
    {
        hudMechPanel_ = makeCard(ui_theme::kGold, false, 126);
        auto *ml = new QVBoxLayout(hudMechPanel_);
        ml->setContentsMargins(12, 8, 12, 8);
        ml->setSpacing(5);
        auto *title = hudLabel(QStringLiteral("MECHANISMS // 战场机制与机关"), 10, ui_theme::kGoldLight, hudMechPanel_, true);
        hudFonts_.append({title, 10});
        hudMechBody_ = hudLabel(QStringLiteral("当前无激活特殊机制"), 11, primary, hudMechPanel_);
        hudMechBody_->setTextFormat(Qt::RichText);
        hudMechBody_->setWordWrap(true);
        hudFonts_.append({hudMechBody_, 11});
        ml->addWidget(title);
        ml->addWidget(hudMechBody_, 1);
    }
    {
        hudShortcutPanel_ = makeCard(ui_theme::kCyan, false, 116);
        auto *sl = new QVBoxLayout(hudShortcutPanel_);
        sl->setContentsMargins(12, 8, 12, 8);
        sl->setSpacing(5);
        auto *title = hudLabel(QStringLiteral("CONTROLS // 战术快捷指令"), 10, ui_theme::kCyan, hudShortcutPanel_, true);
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
        sl->addStretch();
    }

    // 8. 中心动态战术准星
    crosshair_ = new Crosshair(hud);
    crosshair_->setVisible(crosshairAction_ ? crosshairAction_->isChecked() : true);

    combat_->setLayoutHandler([this](const QRectF &content) { layoutCombatHud(content); });
    updateCombatHud();
}

void Window::layoutCombatHud(const QRectF &content) {
    if (!combat_ || content.width() <= 0 || content.height() <= 0) return;
    const int W = qRound(content.width());
    const int H = qRound(content.height());
    hudScale_ = qBound(0.65, qMin(W / 1920.0, H / 1080.0), 1.30);
    const auto sc = [this](int px) { return qMax(1, qRound(px * hudScale_)); };

    if (vignette_) vignette_->setGeometry(0, 0, W, H);

    // 更紧凑贴边的外边距（14px），大幅提升屏幕利用率
    const int margin = sc(14);
    const int gap = sc(7);
    const int topH = sc(72);
    const int clockW = sc(232);
    const int clockH = sc(78);
    const int clockX = (W - clockW) / 2;

    // 顶部一体化翼：左翼（悍匠徽标 + 己方大斜切总血条）+ 中央计时核 + 右翼（敌方大斜切总血条 + 在线/FPS）
    if (hudClockCard_) hudClockCard_->setGeometry(clockX, margin, clockW, clockH);

    const int allyBarW = qMax(sc(320), clockX - margin - sc(4));
    if (hudAllyBigBar_) {
        hudAllyBigBar_->setGeometry(margin, margin, allyBarW, topH);
        hudAllyBigBar_->setScale(hudScale_);
    }

    const int enemyBarX = clockX + clockW + sc(4);
    const int enemyBarW = qMax(sc(320), W - margin - enemyBarX);
    if (hudEnemyBigBar_) {
        hudEnemyBigBar_->setGeometry(enemyBarX, margin, enemyBarW, topH);
        hudEnemyBigBar_->setScale(hudScale_);
    }

    // 顶部中央下方：战局经济 / 控制度 / 伤害 / 买活 液态玻璃微条
    const int stripW = qMin(W - sc(640), sc(680));
    const int stripH = sc(30);
    if (hudTacticalStripCard_) {
        hudTacticalStripCard_->setVisible(!focusMode_ && stripW >= sc(340));
        hudTacticalStripCard_->setGeometry((W - stripW) / 2, margin + clockH + sc(6), stripW, stripH);
    }

    // 两侧编队条（含血量 + 剩余弹量）
    const int squadW = sc(312);
    const int squadH = sc(124);
    if (hudAllySquad_) {
        hudAllySquad_->setVisible(!focusMode_);
        hudAllySquad_->setGeometry(margin, margin + topH + gap, squadW, squadH);
    }
    if (hudEnemySquad_) {
        hudEnemySquad_->setVisible(!focusMode_);
        hudEnemySquad_->setGeometry(W - margin - squadW, margin + topH + gap, squadW, squadH);
    }

    // 左右侧栏延伸模块（仅当高度充裕且非专注模式时显示，绝不侵占中心瞄准区）
    const int sideTopY = margin + topH + gap + squadH + gap;
    const bool showLeftExtra = !focusMode_ && (H - sideTopY - sc(145) > sc(280));
    const int econH = sc(196);
    const int teleH = sc(126);
    if (hudEconPanel_) {
        hudEconPanel_->setVisible(showLeftExtra);
        hudEconPanel_->setGeometry(margin, sideTopY, squadW, econH);
    }
    if (hudTelemetryPanel_) {
        hudTelemetryPanel_->setVisible(showLeftExtra);
        hudTelemetryPanel_->setGeometry(margin, sideTopY + econH + gap, squadW, teleH);
    }
    const bool showRightExtra = !focusMode_ && (H - sideTopY - sc(280) > sc(260));
    const int mechH = sc(166);
    const int scH = sc(136);
    if (hudMechPanel_) {
        hudMechPanel_->setVisible(showRightExtra);
        hudMechPanel_->setGeometry(W - margin - squadW, sideTopY, squadW, mechH);
    }
    if (hudShortcutPanel_) {
        hudShortcutPanel_->setVisible(showRightExtra);
        hudShortcutPanel_->setGeometry(W - margin - squadW, sideTopY + mechH + gap, squadW, scH);
    }

    // 左下角：本机液态玻璃双栏仪表盘
    const int selfW = sc(488);
    const int selfH = sc(124);
    if (hudSelfCard_) hudSelfCard_->setGeometry(margin, H - margin - selfH, selfW, selfH);
    if (hudModuleStrip_) {
        hudModuleStrip_->setFixedHeight(qMax(15, sc(20)));
        hudModuleStrip_->setScale(hudScale_);
    }

    // 右下角：增大尺寸的液态玻璃战术小地图（M 键缩放）
    int mapW = 0;
    if (hudMapCard_) {
        if (focusMode_ || minimapMode_ == 2) {
            hudMapCard_->hide();
        } else {
            hudMapCard_->show();
            mapW = minimapMode_ == 1 ? qMin(W - margin * 2 - selfW - sc(28), sc(680)) : sc(392);
            const int mapH = minimapMode_ == 1 ? qMin(H - margin * 2 - sc(130), sc(430)) : sc(260);
            hudMapCard_->setGeometry(W - margin - mapW, H - margin - mapH, mapW, mapH);
        }
    }

    // 中下方：充分利用左下本机卡与右下小地图之间的空间渲染液态玻璃悬浮消息流
    if (hudFeed_) {
        hudFeed_->setVisible(!focusMode_);
        const int feedLeft = margin + selfW + sc(16);
        const int feedRight = W - margin - (mapW > 0 ? mapW + sc(16) : 0);
        const int feedW = qMax(sc(260), feedRight - feedLeft);
        const int feedH = sc(158);
        hudFeed_->setGeometry(feedLeft, H - margin - feedH, feedW, feedH);
        hudFeed_->setScale(hudScale_);
    }

    if (crosshair_) {
        const int ch = sc(156);
        crosshair_->setGeometry((W - ch) / 2, (H - ch) / 2, ch, ch);
    }

    for (const auto &entry : hudFonts_) {
        const int px = qMax(9, qRound(entry.second * hudScale_));
        QFont font = entry.first->font();
        font.setPixelSize(px);
        entry.first->setFont(font);
        entry.first->setStyleSheet(QStringLiteral("color:%1;background:transparent;font-size:%2px;")
                                       .arg(entry.first->property("hudColor").toString())
                                       .arg(px));
    }
    for (auto *card : hudCards_)
        card->setRadius(qMax(6.0, 10.0 * hudScale_));
    if (hudSelfBar_) hudSelfBar_->setFixedHeight(qMax(4, sc(7)));
    if (hudSelfHeatBar_) hudSelfHeatBar_->setFixedHeight(qMax(4, sc(6)));
}
