#include "window.h"
#include "window_helpers.h"
#include "floating_panel.h"
#include "combat_view.h"
#include "map.h"
#include "brand.h"
#include "ui_theme.h"
#include "video_view.h"
#include <QAction>
#include <QCheckBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QMenu>
#include <QToolButton>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolBar>
#include <QVBoxLayout>

namespace {
class WatermarkedList final : public QListWidget {
public:
    explicit WatermarkedList(QWidget *parent = nullptr) : QListWidget(parent) {
        setFrameShape(QFrame::NoFrame);
        setAttribute(Qt::WA_TranslucentBackground, true);
        viewport()->setAutoFillBackground(false);
    }

    // 少量固定条目均分列表高度，避免下方留白
    void setRowStretch(int minHeight, int maxHeight) {
        minRow_ = minHeight;
        maxRow_ = maxHeight;
        connect(model(), &QAbstractItemModel::rowsInserted, this, [this] { stretchRows(); }, Qt::QueuedConnection);
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QListWidget::resizeEvent(event);
        stretchRows();
    }

    void scrollContentsBy(int dx, int dy) override {
        QListWidget::scrollContentsBy(dx, dy);
        viewport()->update();
    }

    void paintEvent(QPaintEvent *event) override {
        const int size = qMin(viewport()->width(), viewport()->height()) * 2 / 3;
        const qreal scale = viewport()->devicePixelRatioF();
        if (size > 0) {
            if (size != logoSize_ || scale != logo_.devicePixelRatio()) {
                logo_ = brand::logo(size, scale);
                logoSize_ = size;
            }
            QPainter painter(viewport());
            painter.setOpacity(0.08);
            const QSizeF logicalSize = QSizeF(logo_.size()) / scale;
            painter.drawPixmap(QPointF((viewport()->width() - logicalSize.width()) / 2,
                                       (viewport()->height() - logicalSize.height()) / 2), logo_);
        }
        QListWidget::paintEvent(event);
    }

private:
    void stretchRows() {
        if (maxRow_ <= 0 || count() == 0) return;
        const int rowHeight = qBound(minRow_, viewport()->height() / count() - 2 * spacing(), maxRow_);
        for (int i = 0; i < count(); ++i)
            if (item(i)->sizeHint().height() != rowHeight) item(i)->setSizeHint(QSize(120, rowHeight));
    }

    int minRow_ = 0;
    int maxRow_ = 0;
    QPixmap logo_;
    int logoSize_ = 0;
};

QFrame *panel(const QString &title, QVBoxLayout *&layout, const char *name = "panel") {
    auto *frame = new GoldFrame;
    frame->setObjectName(name);
    layout = new QVBoxLayout(frame);
    layout->setContentsMargins(8, 5, 8, 6);
    layout->setSpacing(8);
    auto *head = new QHBoxLayout;
    head->setSpacing(8);
    head->addWidget(label(title, "panelTitle"));
    head->addStretch();
    layout->addLayout(head);
    auto *rule = new QFrame;
    rule->setObjectName("goldRule");
    rule->setFixedHeight(1);
    layout->addWidget(rule);
    return frame;
}
} // namespace

void Window::setupUi() {
    setWindowTitle(QStringLiteral("悍匠 · 战场终端 · %1").arg(roleLabel()));
    setMinimumSize(780, 520);
    auto *shell = new GlassCanvas;
    dataCanvas_ = shell;
    dataPage_ = shell;
    mainStack_ = new QStackedWidget;
    setCentralWidget(mainStack_);
    auto *shellLayout = new QVBoxLayout(shell);
    shellLayout->setContentsMargins(8, 4, 8, 6);
    shellLayout->setSpacing(6);
    auto *scorePanel = new QWidget;
    auto *outer = new QVBoxLayout(scorePanel);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(6);

    auto *header = new QGridLayout;
    header->setColumnStretch(1, 1);
    header->setColumnStretch(5, 1);
    header->setVerticalSpacing(0);
    auto *identity = new QHBoxLayout;
    identity->addWidget(new LogoBadge(32));
    auto *team = label(QStringLiteral("深圳技术大学悍匠战队"), "brand");
    identity->addWidget(team);
    identity->addStretch();

    const auto score = [header](int column, const char *style) {
        auto *value = label(QStringLiteral("--"), style);
        value->setAlignment(Qt::AlignCenter);
        header->addWidget(value, 1, column);
        return value;
    };
    // 己方固定在左侧，与作战视图一致
    const bool blueOnLeft = ownSide_ == 1;
    const auto base = [header, blueOnLeft](bool blue) {
        const bool onRight = blue != blueOnLeft;
        auto *bar = new LargeSkewedHealthBar(onRight);
        bar->setFixedHeight(66);
        bar->setScale(0.9);
        bar->setAccent(blue ? ui_theme::kBlue : ui_theme::kRed);
        const auto title = blue ? QStringLiteral("蓝方基地") : QStringLiteral("红方基地");
        bar->setTitle(title);
        bar->setAccessibleName(title);
        header->addWidget(bar, 1, onRight ? 5 : 0, 1, 2);
        return bar;
    };
    baseRed_ = label(QStringLiteral("--"));
    baseRed_->setParent(scorePanel);
    baseRed_->hide();
    baseRedBar_ = base(false);
    scoreRed_ = score(blueOnLeft ? 4 : 2, "redScore");
    auto *clockGroup = new QVBoxLayout;
    clockGroup->setSpacing(0);
    round_ = label(QStringLiteral("等待比赛状态"), "caption");
    clock_ = label(QStringLiteral("--:--"), "clock");
    round_->setAlignment(Qt::AlignCenter);
    clock_->setAlignment(Qt::AlignCenter);
    clockGroup->addWidget(round_);
    clockGroup->addWidget(clock_);
    header->addLayout(clockGroup, 1, 3);
    scoreBlue_ = score(blueOnLeft ? 2 : 4, "blueScore");
    baseBlue_ = label(QStringLiteral("--"));
    baseBlue_->setParent(scorePanel);
    baseBlue_->hide();
    baseBlueBar_ = base(true);
    auto *links = new QHBoxLayout;
    links->addStretch();
    connection_ = label(QStringLiteral("裁判 · 正在连接"), "caption");
    dataStatus_ = label(QStringLiteral("等待比赛数据"), "caption");
    videoLink_ = label(QStringLiteral("图传 · 等待首帧"), "caption");
    for (auto *link : {connection_, dataStatus_, videoLink_}) {
        link->setAlignment(Qt::AlignRight);
        links->addWidget(link);
    }

    outer->addLayout(header);

    alert_ = label(QStringLiteral("等待连接"), "alert");
    alert_->setFixedHeight(28);
    outer->addWidget(alert_);
    scorePanel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    shellLayout->addWidget(scorePanel);
    workspace_ = new QSplitter(Qt::Horizontal);
    workspace_->setObjectName("workspace");
    workspace_->setChildrenCollapsible(false);
    workspace_->setHandleWidth(9);
    primaryColumn_ = new QSplitter(Qt::Vertical);
    primaryColumn_->setObjectName("primaryColumn");
    primaryColumn_->setChildrenCollapsible(false);
    primaryColumn_->setHandleWidth(9);
    sidebar_ = new QSplitter(Qt::Vertical);
    sidebar_->setObjectName("moduleSidebar");
    sidebar_->setChildrenCollapsible(false);
    sidebar_->setHandleWidth(9);
    workspace_->addWidget(primaryColumn_);
    workspace_->addWidget(sidebar_);
    shellLayout->addWidget(workspace_, 1);
    // ClearWei 式顶部状态条：前哨 / 经济 / 堡垒 / 买活金币
    topBar_ = new QLabel(QStringLiteral("等待数据"));
    topBar_->setObjectName("topBar");
    topBar_->setTextFormat(Qt::RichText);
    topBar_->setStyleSheet(QStringLiteral(
        "QLabel#topBar{background:qlineargradient(x1:0,y1:0,x2:0,y2:1,"
        "stop:0 rgba(255,255,255,26),stop:1 rgba(12,22,36,155));"
        "border:1px solid rgba(200,225,250,64);border-top-color:rgba(255,255,255,115);"
        "border-radius:10px;padding:4px 14px;color:#eaf1f7;font-size:15px;}"));
    shellLayout->insertWidget(1, topBar_);
    toolbar_ = addToolBar(QStringLiteral("窗口布局"));
    auto *toolbar = toolbar_;
    toolbar->setObjectName("layoutToolbar");
    toolbar->setMovable(false);
    auto *brandRow = new QWidget;
    identity->setContentsMargins(10, 0, 12, 0);
    brandRow->setLayout(identity);
    brandRow->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    toolbar->addWidget(brandRow);
    auto *options = new QMenu(toolbar);
    auto *switchView = toolbar->addAction(QStringLiteral("图传 / 地图  F2"));
    addAction(switchView);
    switchView->setShortcut(QKeySequence(Qt::Key_F2));
    switchView->setAutoRepeat(false);
    connect(switchView, &QAction::triggered, this, [this] {
        if (!combat_ || !mainStack_) return;
        if (mainStack_->currentWidget() == combat_) {
            // 作战视图：切图传 / 地图页
            combat_->stack()->setCurrentIndex(1 - combat_->stack()->currentIndex());
            layoutCombatHud(combat_->contentRect());
            syncOverlayVisibility();
        } else {
            // 数据视图：主视图与右下小视图互换（临时看图传细节）
            focusPrimaryView();
        }
    });
    auto *crosshairToggle = options->addAction(QStringLiteral("准星  F4"));
    addAction(crosshairToggle);
    crosshairToggle->setCheckable(true);
    crosshairToggle->setShortcut(QKeySequence(Qt::Key_F4));
    crosshairToggle->setAutoRepeat(false);
    crosshairAction_ = crosshairToggle;
    const bool crosshairOn = preferences().value("view/crosshair", true).toBool();
    crosshairToggle->setChecked(crosshairOn);
    connect(crosshairToggle, &QAction::toggled, this, [this](bool on) {
        if (crosshair_) syncOverlayVisibility();
        auto settings = preferences();
        settings.setValue("view/crosshair", on);
    });
    auto *reduceMotionToggle = options->addAction(QStringLiteral("减少动画"));
    reduceMotionToggle->setCheckable(true);
    ui_theme::reduceMotion = preferences().value("view/reduceMotion", false).toBool();
    reduceMotionToggle->setChecked(ui_theme::reduceMotion);
    connect(reduceMotionToggle, &QAction::toggled, this, [this](bool on) {
        ui_theme::reduceMotion = on;
        preferences().setValue("view/reduceMotion", on);
        if (crosshair_) crosshair_->snapToTarget();
        if (aimReadout_) aimReadout_->snapToTarget();
        if (vignette_ && on) vignette_->reset();
        if (combat_) combat_->update();
    });
    auto *dataViewAction = toolbar->addAction(QStringLiteral("作战视图  F3"));
    dataViewAction->setShortcut(QKeySequence(Qt::Key_F3));
    dataViewAction->setAutoRepeat(false);
    addAction(dataViewAction);
    connect(dataViewAction, &QAction::triggered, this, [this] {
        if (!mainStack_ || !combat_) return;
        mainStack_->setCurrentIndex(mainStack_->currentWidget() == combat_ ? 1 : 0);
        if (frameAge_.isValid() && !latestVideoFrame_.isNull()) {
            if (mainStack_->currentWidget() == combat_) {
                if (combatVideo_) combatVideo_->setFrame(latestVideoFrame_);
            } else if (videoView_) {
                videoView_->setFrame(latestVideoFrame_);
            }
        }
        syncCombatChrome();
        updateCombatHud();
    });
    auto *fillModeAction = options->addAction(QStringLiteral("画面铺满 / 等比  F5"));
    fillModeAction->setShortcut(QKeySequence(Qt::Key_F5));
    fillModeAction->setAutoRepeat(false);
    addAction(fillModeAction);
    connect(fillModeAction, &QAction::triggered, this, [this] {
        const bool next = combatVideo_ ? !combatVideo_->fillMode() : (videoView_ ? !videoView_->fillMode() : true);
        if (combatVideo_) combatVideo_->setFillMode(next);
        if (videoView_) videoView_->setFillMode(next);
        if (hudFeed_) {
            hudFeed_->pushMessage(
                QStringLiteral("画面"),
                next ? QStringLiteral("图传切换为全屏铺满模式") : QStringLiteral("图传切换为等比完整模式"),
                ui_theme::kGoldLight, false);
        }
    });
    auto *minimapAction = options->addAction(QStringLiteral("小地图缩放  M"));
    minimapAction->setShortcut(QKeySequence(Qt::Key_M));
    minimapAction->setAutoRepeat(false);
    addAction(minimapAction);
    connect(minimapAction, &QAction::triggered, this, [this] {
        minimapMode_ = (minimapMode_ + 1) % 3;
        if (combat_) layoutCombatHud(combat_->contentRect());
    });
    auto *focusAction = options->addAction(QStringLiteral("专注模式  H"));
    focusAction->setShortcut(QKeySequence(Qt::Key_H));
    focusAction->setAutoRepeat(false);
    addAction(focusAction);
    connect(focusAction, &QAction::triggered, this, [this] {
        focusMode_ = !focusMode_;
        if (combat_) layoutCombatHud(combat_->contentRect());
        if (hudFeed_ && !focusMode_) {
            hudFeed_->pushMessage(QStringLiteral("模式"), QStringLiteral("已退出专注模式，恢复完整 HUD"), ui_theme::kGoldLight, false);
        }
    });
    connect(options->addAction(QStringLiteral("兑换 / 买活  O")), &QAction::triggered, this, &Window::toggleExchangePanel);
    connect(toolbar->addAction(QStringLiteral("状态检测")), &QAction::triggered, this, [this] {
        if (!modulePanelDock_) return;
        if (modulePanelDock_->isVisible()) {
            modulePanelDock_->hide();
        } else {
            modulePanelDock_->move(qMax(20, width() - modulePanelDock_->width() - 40), 160);
            modulePanelDock_->show();
            modulePanelDock_->raise();
        }
    });
    connect(toolbar->addAction(QStringLiteral("消息详情")), &QAction::triggered, this, &Window::showDetails);
    connect(options->addAction(QStringLiteral("恢复默认布局")), &QAction::triggered, this, &Window::applyDefaultLayout);

    auto *more = new QToolButton;
    more->setText(QStringLiteral("更多"));
    more->setMenu(options);
    more->setPopupMode(QToolButton::InstantPopup);
    toolbar->addWidget(more);
    auto *status = new QWidget;
    links->setContentsMargins(8, 0, 12, 0);
    links->setSpacing(14);
    status->setLayout(links);
    status->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    toolbar->addWidget(status);

    QVBoxLayout *videoLayout, *mapLayout, *eventLayout, *metricsLayout, *analysisLayout, *hudLayout;
    auto *videoPanel = panel(QStringLiteral("图传画面"), videoLayout);
    videoView_ = new VideoView;
    videoView_->setMinimumHeight(80);
    videoLayout->addWidget(videoView_, 1);
    videoStatus_ = label(QString(), "caption");
    videoStatus_->setAttribute(Qt::WA_TransparentForMouseEvents);
    videoStatus_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    videoStatus_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    auto *mapPanel = panel(QStringLiteral("战场地图"), mapLayout);
    map_ = new Map;
    map_->setProperty("demoMode", demoMode_);
    mapLayout->addWidget(map_, 1);
    position_ = label(QStringLiteral("机器人坐标：等待数据"), "caption");
    radar_ = label(QStringLiteral("雷达坐标：等待数据"), "caption");
    position_->setWordWrap(true);
    radar_->setWordWrap(true);
    position_->hide();
    radar_->hide();
    position_->setParent(scorePanel);
    radar_->setParent(scorePanel);

    auto *allyList = new WatermarkedList;
    auto *enemyList = new WatermarkedList;
    ally_ = allyList;
    enemy_ = enemyList;
    for (auto *list : {allyList, enemyList}) {
        list->setRowStretch(38, 84);
        list->setSelectionMode(QAbstractItemView::NoSelection);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setSpacing(1);
        list->setMinimumHeight(52);
    }
    showHealthPlaceholder(QStringLiteral("等待数据"));
    auto *eventPanel = panel(QStringLiteral("战场事件"), eventLayout);
    events_ = new WatermarkedList;
    events_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    events_->setWordWrap(true);
    eventLayout->addWidget(events_);

    auto *analysisPanel = panel(QStringLiteral("即时战术数据"), analysisLayout);
    analysis_ = new QLabel(QStringLiteral("等待数据"));
    analysis_->setObjectName("analysisLabel");
    analysis_->setTextFormat(Qt::RichText);
    analysis_->setWordWrap(true);
    analysis_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *analysisScroll = new QScrollArea;
    analysisScroll->setFrameShape(QFrame::NoFrame);
    analysisScroll->viewport()->setAutoFillBackground(false);
    analysisScroll->setStyleSheet(QStringLiteral("QScrollArea{background:transparent;border:none;}"));
    analysisScroll->viewport()->setStyleSheet(QStringLiteral("background:transparent;"));
    analysis_->setStyleSheet(QStringLiteral("background:transparent;"));
    analysisScroll->setWidgetResizable(true);
    analysisScroll->setMinimumHeight(60);
    analysis_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    analysisScroll->setWidget(analysis_);
    analysisLayout->addWidget(analysisScroll, 1);

    // 模块自检：11 个标记，橙色三角=异常 / 绿=正常 / 灰=无数据
    modulePanel_ = new QWidget;
    auto *moduleGrid = new QGridLayout(modulePanel_);
    moduleGrid->setContentsMargins(0, 6, 0, 0);
    moduleGrid->setHorizontalSpacing(10);
    moduleGrid->setVerticalSpacing(4);
    const QStringList moduleNames{QStringLiteral("电源"), QStringLiteral("主控"), QStringLiteral("电容"),
                                  QStringLiteral("图传"), QStringLiteral("装甲"), QStringLiteral("RFID"),
                                  QStringLiteral("灯带"), QStringLiteral("小发射"), QStringLiteral("大发射"),
                                  QStringLiteral("UWB"), QStringLiteral("42mm")};
    for (int i = 0; i < moduleNames.size(); ++i) {
        auto *dot = new QLabel(QStringLiteral("● %1").arg(moduleNames.at(i)));
        dot->setStyleSheet(QStringLiteral("color:#6d7885;font-size:12px;"));
        moduleDots_[static_cast<size_t>(i)] = dot;
        moduleGrid->addWidget(dot, i / 4, i % 4);
    }
    // 模块自检独立成悬浮面板（见 buildModulePanelDock），不占战术数据位置

    auto *localPanel = new QWidget;
    auto *local = new QHBoxLayout(localPanel);
    const QStringList names{QStringLiteral("本机血量"), QStringLiteral("可用弹量"), QStringLiteral("热量"), QStringLiteral("复活")};
    for (int i = 0; i < static_cast<int>(localStatus_.size()); ++i) {
        auto *metric = new QHBoxLayout;
        metric->addWidget(label(names.at(i), "caption"));
        localStatus_[i] = label(QStringLiteral("--"), "localValue");
        metric->addWidget(localStatus_[i]);
        metric->addStretch();
        local->addLayout(metric, 1);
    }
    mapDock_ = addModule("map", QStringLiteral("战场地图"), mapPanel);
    videoDock_ = addModule("video", QStringLiteral("图传"), videoPanel);
    auto *videoHeader = new QHBoxLayout(videoDock_->findChild<QLabel *>("moduleTitle"));
    videoHeader->setContentsMargins(64, 0, 8, 0);
    videoHeader->addWidget(videoStatus_);
    auto *hudPanel = panel(QStringLiteral("双方机器人"), hudLayout);
    auto *teams = new QHBoxLayout;
    teams->setSpacing(8);
    const auto teamColumn = [teams, this](QListWidget *list, const QString &title, const char *name, bool ally) {
        auto *frame = new GoldFrame;
        frame->setObjectName(name);
        frame->setGlassRadius(10.0);
        frame->setGlassAlpha(86);
        const bool isBlue = ownSide_ == 1 ? ally : !ally;
        if (ownSide_ >= 0) frame->setAccent(isBlue ? ui_theme::kBlue : ui_theme::kRed);
        auto *column = new QVBoxLayout(frame);
        column->setContentsMargins(6, 6, 6, 6);
        column->setSpacing(4);
        column->addWidget(label(title, "caption"));
        column->addWidget(list, 1);
        teams->addWidget(frame, 1);
    };
    teamColumn(ally_, QStringLiteral("我方"), "allyPanel", true);
    teamColumn(enemy_, QStringLiteral("对方"), "enemyPanel", false);
    hudLayout->addLayout(teams, 1);
    allyModule_ = addModule("hud", QStringLiteral("双方机器人"), hudPanel);
    analysisModule_ = addModule("analysis", QStringLiteral("即时战术数据"), analysisPanel);
    eventsModule_ = addModule("events", QStringLiteral("战场事件"), eventPanel);
    bottomRow_ = new QSplitter(Qt::Horizontal);
    bottomRow_->setObjectName("bottomRow");
    bottomRow_->setChildrenCollapsible(false);
    bottomRow_->setHandleWidth(9);
    bottomModules_ = {eventsModule_, analysisModule_};
    sidebarModules_ = {allyModule_, videoDock_};
    localPanel->setObjectName("localStrip");
    localPanel->setFixedHeight(46);
    shellLayout->addWidget(localPanel);

    metricsPage_ = panel(QStringLiteral("场地与设备"), metricsLayout);
    if (auto *gf = dynamic_cast<GoldFrame *>(metricsPage_)) gf->setGlassAlpha(92);
    economy_ = label(QStringLiteral("剩余经济：等待数据"), "caption");
    damage_ = label(QStringLiteral("累计伤害：等待数据"), "caption");
    situation_ = new QListWidget;
    metricsLayout->addWidget(economy_);
    metricsLayout->addWidget(damage_);
    metricsLayout->addWidget(situation_);
    setWindowIcon(QIcon(brand::logo(128)));

    setupDetails();
    if (roleNeedsPanel()) {
        auto *rolePanel = new QWidget;
        auto *roleLayout = new QVBoxLayout(rolePanel);
        roleInfo_ = label(QStringLiteral("等待数据"), "caption");
        roleInfo_->setWordWrap(true);
        roleLayout->addWidget(roleInfo_);
        roleLayout->addStretch();
        roleDock_ = addModule("role", roleLabel(), rolePanel);
        sidebarModules_.append(roleDock_);
    }
    defaultSidebar_ = sidebarModules_;
    defaultBottom_ = bottomModules_;
    arrangeModules();
    detailsDock_->installEventFilter(this);
    auto *fullShortcut = new QShortcut(QKeySequence(Qt::Key_F11), this);
    fullShortcut->setAutoRepeat(false);
    connect(fullShortcut, &QShortcut::activated, this, [this] {
        const bool full = !isFullScreen();
        setWindowState(full ? windowState() | Qt::WindowFullScreen
                            : windowState() & ~Qt::WindowFullScreen);
        preferences().setValue("view/fullScreen", full);
    });

    setStyleSheet(R"(
        QWidget { color:#eaf1f7; font-family:"Microsoft YaHei","Noto Sans CJK SC",sans-serif; font-size:16px; }
        QMainWindow { background:#050911; }
        QToolBar {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 rgba(22,34,52,215),stop:1 rgba(10,16,26,205));
            border:none; border-bottom:1px solid rgba(200,225,250,55); spacing:6px; padding:4px 6px;
        }
        QToolButton {
            font-size:14px; padding:5px 11px; border:1px solid rgba(200,225,250,42);
            border-radius:8px; background:rgba(255,255,255,14);
        }
        QToolButton::menu-indicator { width:0; }
        QToolButton:hover, QPushButton:hover {
            background:rgba(255,255,255,30); border-color:rgba(255,201,113,150);
        }
        QToolButton:checked { background:rgba(232,163,61,55); border:1px solid #ffd18b; color:#ffe0a3; }
        QMenu {
            background:rgba(12,20,32,232); border:1px solid rgba(200,225,250,75);
            border-radius:10px; padding:6px;
        }
        QMenu::item { padding:8px 18px; border-radius:6px; }
        QMenu::item:selected { background:rgba(232,163,61,72); color:#fff4dc; }
        QWidget#localStrip {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 rgba(255,255,255,24),stop:1 rgba(12,22,36,155));
            border:1px solid rgba(200,225,250,60); border-top-color:rgba(255,255,255,110);
            border-radius:10px;
        }
        QLabel#moduleTitle {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 rgba(255,255,255,28),stop:1 rgba(18,28,44,165));
            color:#eef5fc; font-weight:bold; padding:5px 12px;
            border:1px solid rgba(200,225,250,54); border-left:3px solid #e8a33d; border-radius:9px;
        }
        QSplitter#workspace::handle, QSplitter#moduleSidebar::handle,
        QSplitter#primaryColumn::handle, QSplitter#bottomRow::handle { background:rgba(200,225,250,22); border-radius:4px; }
        QSplitter#workspace::handle:hover, QSplitter#moduleSidebar::handle:hover,
        QSplitter#primaryColumn::handle:hover, QSplitter#bottomRow::handle:hover { background:rgba(232,163,61,165); }
        QFrame#panel, QFrame#allyPanel, QFrame#enemyPanel { background:transparent; border:none; }
        QFrame#goldRule { background:rgba(200,225,250,48); border:none; }
        QLabel#caption { color:#b8c7d8; font-size:14px; }
        QLabel#brand, QLabel#panelTitle { font-weight:700; }
        QLabel#brand, QLabel#clock { color:#ffd18b; }
        QLabel#redScore, QLabel#baseRed { color:#ff7e8b; }
        QLabel#blueScore, QLabel#baseBlue { color:#78bbff; }
        QLabel#clock, QLabel#redScore, QLabel#blueScore { font-size:38px; font-weight:700; min-width:75px; }
        QLabel#baseRed, QLabel#baseBlue, QLabel#localValue { font-size:20px; font-weight:700; }
        QLabel#alert {
            background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 rgba(232,163,61,62),stop:1 rgba(45,32,16,135));
            color:#ffe0a3; padding:3px 12px; font-size:14px;
            border:1px solid rgba(255,201,113,110); border-radius:9px;
        }
        QLabel#alert[ok="true"] {
            background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 rgba(92,230,160,42),stop:1 rgba(18,38,34,135));
            color:#c5f3dc; border-color:rgba(92,230,160,100);
        }
        QPushButton {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 rgba(255,255,255,28),stop:1 rgba(28,40,58,165));
            border:1px solid rgba(200,225,250,65); border-radius:9px; padding:5px 13px;
        }
        QPushButton:focus, QComboBox:focus { border:1px solid #ffd18b; }
        QListWidget { background:transparent; border:none; }
        QPlainTextEdit { background:rgba(10,16,26,175); border:1px solid rgba(200,225,250,55); border-radius:9px; }
        QListWidget::item { padding:2px; }
        QScrollBar:vertical { background:transparent; width:8px; }
        QScrollBar::handle:vertical { background:rgba(200,225,250,75); border-radius:4px; min-height:22px; }
        QScrollBar::handle:vertical:hover { background:rgba(232,163,61,160); }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
    )");
    resize(1366, 768);
    const int envWidth = qEnvironmentVariableIntValue("HJ_WIN_W");
    const int envHeight = qEnvironmentVariableIntValue("HJ_WIN_H");
    if (envWidth > 0 && envHeight > 0) resize(envWidth, envHeight);
    buildCombatView();
    buildExchangePanel();
    buildModulePanelDock();
    if (baseRedBar_) baseRedBar_->setFallbackBackdrop(dataCanvas_);
    if (baseBlueBar_) baseBlueBar_->setFallbackBackdrop(dataCanvas_);
    if (detailsPanel_) {
        detailsPanel_->setBackdropSource(combatVideo_);
        detailsPanel_->setFallbackBackdrop(dataCanvas_);
    }
    if (auto *fp = dynamic_cast<FloatingPanel *>(exchangePanel_))
        fp->setFallbackBackdrop(dataCanvas_);
    if (modulePanelDock_)
        modulePanelDock_->setFallbackBackdrop(dataCanvas_);
    mainStack_->addWidget(combat_);
    mainStack_->addWidget(dataPage_);
    applyDefaultLayout();
    mainStack_->setCurrentWidget(combat_);
    if (qEnvironmentVariableIntValue("HJ_START_DATA_VIEW") == 1) mainStack_->setCurrentWidget(dataPage_);
    syncCombatChrome();
}

void Window::syncCombatChrome() {
    if (!toolbar_ || !mainStack_) return;
    // 作战视图隐藏顶部传统工具栏，实现真正全屏无黑边图传；快捷键全部绑定在 Window 上持续有效
    toolbar_->setVisible(mainStack_->currentWidget() != combat_);
}
