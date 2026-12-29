#include "window.h"
#include "combat_view.h"
#include "map.h"
#include <QColor>
#include <QLabel>
#include <QSettings>
#include <QKeyEvent>
#include <QTimer>

QSettings Window::preferences() {
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("Hanjiang"), QStringLiteral("HJ_Client"));
}

Window::Window(const QString &host, quint16 port, const QString &id, quint16 videoPort) {
    const bool loopback = host == QStringLiteral("127.0.0.1") ||
                          host.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0 ||
                          host == QStringLiteral("::1");
    demoMode_ = qEnvironmentVariableIsSet("HJ_DEMO_MAP")
        ? qEnvironmentVariableIntValue("HJ_DEMO_MAP") == 1 : loopback;
    bool idOk = false;
    const uint clientId = id.toUInt(&idOk);
    if (idOk && clientId > 0 && clientId < 200) {
        side_ = clientId >= 100 ? 1 : 0;
        number_ = clientId % 100;
        role_ = roleOfId(number_);
    }
    ownSide_ = side_;
    setupUi();
    applyWindowPreferences();
    start(host, port, id, videoPort);
}
Window::~Window() {
    if (alive_) alive_->store(false, std::memory_order_release);
    if (timer_) timer_->stop();
    // 先销毁 MQTT / 图传后台线程，再让 refreshPending_ / videoPending_ 进入析构。
    client_.reset();
    video_.reset();
}

bool Window::isAlive() const {
    return alive_ && alive_->load(std::memory_order_acquire);
}

void Window::persistFullScreen() {
    preferences().setValue("view/fullScreen", isFullScreen());
}

void Window::forEachMap(const std::function<void(Map *)> &fn) {
    if (map_) fn(map_);
    if (mapHud_) fn(mapHud_);
    if (combatFullMap_) fn(combatFullMap_);
}

void Window::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && isFullScreen()) {
        showNormal();
        persistFullScreen();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

Window::Role Window::roleOfId(uint number) {
    switch (number) {
    case 1: return Role::Hero;
    case 2: return Role::Engineer;
    case 3: case 4: case 5: return Role::Infantry;
    case 6: return Role::Aerial;
    case 7: return Role::Sentry;
    case 8: return Role::Dart;
    default: return Role::Unknown;
    }
}

QString Window::roleLabel() const {
    QString name;
    switch (role_) {
    case Role::Hero: name = QStringLiteral("重装"); break;
    case Role::Infantry: name = QStringLiteral("步兵"); break;
    case Role::Engineer: name = QStringLiteral("工程"); break;
    case Role::Aerial: name = QStringLiteral("空中系统"); break;
    case Role::Sentry: name = QStringLiteral("哨兵"); break;
    case Role::Dart: name = QStringLiteral("飞镖"); break;
    default: name = QStringLiteral("未识别兵种"); break;
    }
    if (side_ < 0) return name;
    return QStringLiteral("%1 %2 · %3").arg(name).arg(number_)
        .arg(side_ == 0 ? QStringLiteral("红方") : QStringLiteral("蓝方"));
}

bool Window::roleNeedsPanel() const {
    return role_ != Role::Infantry && role_ != Role::Unknown;
}

void Window::showExchangeStatus(const QString &text, const QColor &color) {
    if (!exchangeStatus_) return;
    exchangeStatus_->setStyleSheet(QStringLiteral("color:%1;font-size:14px;font-weight:700;").arg(color.name()));
    exchangeStatus_->setText(text);
    if (!exchangeStatusTimer_) {
        exchangeStatusTimer_ = new QTimer(this);
        exchangeStatusTimer_->setSingleShot(true);
        connect(exchangeStatusTimer_, &QTimer::timeout, this, [this] {
            if (exchangeStatus_) {
                exchangeStatus_->clear();
                exchangeStatus_->setStyleSheet(QStringLiteral("color:#7fe0a8;font-size:14px;font-weight:700;"));
            }
        });
    }
    exchangeStatusTimer_->start(4000);
}

void Window::resetMatchState(bool disconnect) {
    maxHealthAt_.fill(-1);
    maxHealth_.fill(0);
    observedRobotMax_.fill(0);
    observedBaseMax_ = 0;
    observedOutpostMax_ = 0;
    previousRoundDynamicCount_ = 0;
    lastSelfHp_ = -1;
    lastAmmo_ = -1;
    ownStaticStatus_ = {};
    wasDead_ = false;
    deathKillerLogged_ = false;
    lowHpAlerted_ = false;
    respawnSentAt_ = -1;
    lastRuneStatus_ = -1;
    lastDartOpen_ = -1;
    lastModuleStates_.fill(-1);
    ownBuffs_.clear();
    if (deathOverlay_) deathOverlay_->setState({});
    if (eventAlert_) eventAlert_->clear();
    if (aimReadout_) aimReadout_->snapToTarget();
    if (crosshair_) {
        crosshair_->setHealthRatio(-1.0);
        crosshair_->snapToTarget();
    }
    if (vignette_) vignette_->reset();
    if (disconnect) {
        currentStage_ = -1;
        currentRound_ = -1;
        health_.clear();
        lastStage_.clear();
        gameAge_.invalidate();
        unitAge_.invalidate();
        economyAge_.invalidate();
        positionAge_.invalidate();
        radarAge_.invalidate();
    }
    forEachMap([](Map *map) { map->clearRobotPositions(); });
    syncOverlayVisibility();
}
