#pragma once
#include <QMainWindow>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QRect>
#include <QVector>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "rm2027/api/client.h"
#include "rm2027/video/video_receiver.h"
class QLabel;
class QProgressBar;
class QListWidget;
class Map;
class CombatView;
class HudCard;
class TacticalBar;
class FloatingMessageFeed;
class LargeSkewedHealthBar;
class VignetteOverlay;
class ModuleStrip;
class DeathOverlay;
class EventAlertOverlay;
class FloatingPanel;
class Crosshair;
class AimReadout;
class GlassCanvas;
class LogoBadge;
class QTimer;
class QSettings;
class QToolBar;
class QStackedWidget;
class QVBoxLayout;
class QAction;
class QSpinBox;
class QSplitter;
class QCloseEvent;
class VideoView;
class QPlainTextEdit;
class QPushButton;

class Window : public QMainWindow {
public:
    Window(const QString &host, quint16 port, const QString &id, quint16 videoPort);
    ~Window() override;
private:
    enum class Role { Hero, Infantry, Engineer, Aerial, Sentry, Dart, Unknown };
    static Role roleOfId(uint number);
    QString roleLabel() const;
    bool roleNeedsPanel() const;
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void setupUi();
    void syncCombatChrome();
    void buildCombatView();
    void layoutCombatHud(const QRectF &content);
    void updateCombatHud();
    int hudPixels(int base) const;
    void updateSquadHud(const QJsonObject &unit, const QColor &allyColor, const QColor &enemyColor);
    void updateMechanismHud(const QColor &allyColor, const QColor &enemyColor);
    void updateRobotHud(const QJsonObject &respawn, const QColor &allyColor);
    void syncOverlayVisibility();
    void buildExchangePanel();
    void buildModulePanelDock();
    void toggleExchangePanel();
    void updateExchangePanel();
    void sendExchange();
    void sendRespawn();
    int respawnCost(QString &reason);
    void checkRespawnResult();
    static QSettings preferences();
    void applyWindowPreferences();
    void setupDetails();
    void focusPrimaryView();
    QWidget *addModule(const char *id, const QString &title, QWidget *content);
    void arrangeModules();
    void applyDefaultLayout();
    void moveModule(QWidget *source, QWidget *target);
    bool canMoveModule(QWidget *source, QWidget *target) const;
    void addEvent(const QString &text, bool topBanner = false, const QString &bannerTag = QString(), const QColor &bannerAccent = QColor());
    static QString formatRobotId(uint32_t robotId, int ownSide);
    static QString zoneName(bool blueZone, const QString &zone, int ownSide);
    static QString formatEventText(int eventId, const QString &param, int ownSide, bool *showBanner, QString *tag, QColor *accent);
    void start(const QString &host, quint16 port, const QString &id, quint16 videoPort);
    void applyConnectionState(bool connected, uint64_t epoch);
    void startVideo(quint16 videoPort);
    void updateVideo();
    void markStale();
    void resetMatchState(bool disconnect);
    void persistFullScreen();
    void forEachMap(const std::function<void(Map *)> &fn);
    void showExchangeStatus(const QString &text, const QColor &color);
    bool isAlive() const;
    qint64 dataAgeMs(const char *topic);
    int dataTimeoutMs(const char *topic) const;
    void setBaseHealth(QLabel *label, LargeSkewedHealthBar *bar, const QString &health);
    int resolvedBaseMax(uint32_t observed = 0);
    int resolvedOutpostMax(uint32_t observed = 0);
    uint32_t effectiveRobotMax(size_t index, bool *isOfficial = nullptr) const;
    void showHealth(const std::vector<uint32_t> &health);
    void showHealthPlaceholder(const QString &status);
    void updateAlert();
    QJsonObject messageFields(const std::string &topic);
    void refreshDetails();
    void refreshSummary();
    void showDetails();
    struct MessageRecord {
        QJsonObject fields;
        std::string error;
        uint64_t count = 0;
        uint64_t connectionEpoch = 0;
        uint64_t radarFormatEpoch = 0;
        qint64 receivedAt = 0;
        qint64 receivedTick = 0;
    };
    MessageRecord recordRaw(const std::string &topic, const std::string &payload);
    MessageRecord latestRecord(const std::string &topic);
    bool isCurrent(const MessageRecord &record);
    static QJsonObject messageFields(const MessageRecord &record);
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    std::mutex recordsMutex_;
    std::map<std::string, MessageRecord> records_;
    // Transport epoch is accessed under recordsMutex_; GUI epoch is UI-thread only.
    uint64_t transportEpoch_ = 0;
    uint64_t radarFormatEpoch_ = 0;
    bool transportConnected_ = false;
    uint64_t connectionEpoch_ = 0;
    MessageRecord ownStaticStatus_;
    QWidget *mapDock_ = nullptr, *videoDock_ = nullptr, *detailsDock_ = nullptr, *roleDock_ = nullptr;
    QWidget *allyModule_ = nullptr, *eventsModule_ = nullptr, *analysisModule_ = nullptr;
    QLabel *roleInfo_ = nullptr;
    Role role_ = Role::Unknown;
    uint number_ = 0;
    int side_ = -1;
    QToolBar *toolbar_ = nullptr;
    QSplitter *workspace_ = nullptr, *sidebar_ = nullptr;
    QSplitter *primaryColumn_ = nullptr, *bottomRow_ = nullptr;
    QList<QWidget *> sidebarModules_, defaultSidebar_;
    QList<QWidget *> bottomModules_, defaultBottom_;
    QWidget *metricsPage_ = nullptr;
    bool demoMode_ = false;
    bool videoPriority_ = false;   // 数据视图默认：地图占主视图，F2 可临时换成图传
    QWidget *details_ = nullptr;
    QListWidget *topics_ = nullptr;
    QPlainTextEdit *messageDetails_ = nullptr;
    std::unique_ptr<rm2027::Client> client_;
    std::unique_ptr<rm2027::VideoReceiver> video_;
    QLabel *connection_ = nullptr, *scoreRed_ = nullptr, *scoreBlue_ = nullptr, *alert_ = nullptr;
    QLabel *round_ = nullptr, *clock_ = nullptr, *baseRed_ = nullptr, *baseBlue_ = nullptr, *economy_ = nullptr;
    QLabel *damage_ = nullptr, *videoStatus_ = nullptr, *dataStatus_ = nullptr;
    QListWidget *events_ = nullptr, *ally_ = nullptr, *enemy_ = nullptr, *situation_ = nullptr;
    QLabel *position_ = nullptr, *radar_ = nullptr;
    QLabel *analysis_ = nullptr;
    QLabel *topBar_ = nullptr;
    QWidget *modulePanel_ = nullptr;
    FloatingPanel *modulePanelDock_ = nullptr;
    std::array<QLabel *, 11> moduleDots_{};
    LargeSkewedHealthBar *baseRedBar_ = nullptr, *baseBlueBar_ = nullptr;
    VideoView *videoView_ = nullptr;
    QLabel *videoLink_ = nullptr;
    std::array<QLabel *, 4> localStatus_{};
    QString lastStage_;
    bool gotVideo_ = false;
    Map *map_ = nullptr;
    QTimer *timer_ = nullptr;
    QElapsedTimer gameAge_, unitAge_, economyAge_, frameAge_;
    QElapsedTimer positionAge_, radarAge_;
    QElapsedTimer maxClock_;
    std::array<uint32_t, 8> maxHealth_{};
    std::array<qint64, 8> maxHealthAt_{{-1, -1, -1, -1, -1, -1, -1, -1}};
    std::array<uint32_t, 8> observedRobotMax_{};
    uint32_t observedBaseMax_ = 0;
    uint32_t observedOutpostMax_ = 0;
    std::vector<uint32_t> health_;
    int currentStage_ = -1;
    int currentRound_ = -1;
    int ownSide_ = -1;
    bool connected_ = false;
    QString mechanismBanner_;
    uint64_t videoSequence_ = 0;
    std::vector<uint8_t> frame_;
    QImage latestVideoFrame_;
    std::atomic<bool> videoPending_{false};

    // ---- 作战视图 v4（全屏图传 + 悍匠左上角徽标 + 半透明悬浮消息流 + 右下角小地图）----
    CombatView *combat_ = nullptr;
    Crosshair *crosshair_ = nullptr;
    AimReadout *aimReadout_ = nullptr;
    QWidget *hudAmmoHeatRow_ = nullptr;
    QAction *crosshairAction_ = nullptr;
    QStackedWidget *mainStack_ = nullptr;
    QWidget *dataPage_ = nullptr;
    GlassCanvas *dataCanvas_ = nullptr;
    Map *mapHud_ = nullptr;
    Map *combatFullMap_ = nullptr;
    VideoView *combatVideo_ = nullptr;
    LargeSkewedHealthBar *hudAllyBigBar_ = nullptr, *hudEnemyBigBar_ = nullptr;
    HudCard *hudClockCard_ = nullptr, *hudTacticalStripCard_ = nullptr;
    HudCard *hudSelfCard_ = nullptr, *hudSelfHpCard_ = nullptr, *hudMapCard_ = nullptr;
    QLabel *hudTacticalStrip_ = nullptr;
    HudCard *hudEconPanel_ = nullptr, *hudTelemetryPanel_ = nullptr;
    HudCard *hudMechPanel_ = nullptr, *hudShortcutPanel_ = nullptr;
    std::array<QLabel *, 3> hudComparisons_{};
    QLabel *hudTelemetryBody_ = nullptr, *hudMechBody_ = nullptr;
    TacticalBar *hudCpBar_ = nullptr, *hudDmgBar_ = nullptr, *hudTeamHpBar_ = nullptr;
    TacticalBar *hudSelfHeatBar_ = nullptr, *hudSelfBufferBar_ = nullptr;
    QLabel *hudSelfHeatLbl_ = nullptr, *hudSelfAmmoLbl_ = nullptr, *hudSelfBuffLbl_ = nullptr;
    QLabel *hudSelfLevelLbl_ = nullptr, *hudSelfBufferLbl_ = nullptr, *hudSelfSupplyLbl_ = nullptr;
    std::array<QLabel *, 4> hudAllyAmmo_{}, hudEnemyAmmo_{};
    FloatingMessageFeed *hudFeed_ = nullptr;
    VignetteOverlay *vignette_ = nullptr;
    ModuleStrip *hudModuleStrip_ = nullptr;
    DeathOverlay *deathOverlay_ = nullptr;
    EventAlertOverlay *eventAlert_ = nullptr;
    struct ActiveBuff {
        int type = 0;
        int level = 0;
        qint64 leftSec = 0;
        qint64 tick = 0;
    };
    std::map<int, ActiveBuff> ownBuffs_;
    int lastSelfHp_ = -1;
    uint64_t previousRoundDynamicCount_ = 0;
    int lastAmmo_ = -1;
    bool wasDead_ = false;
    bool deathKillerLogged_ = false;
    bool lowHpAlerted_ = false;
    int lastRuneStatus_ = -1;
    int lastDartOpen_ = -1;
    std::array<int, 10> lastModuleStates_{{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1}};
    bool focusMode_ = false;
    QLabel *hudClock_ = nullptr, *hudStage_ = nullptr, *hudLeftScore_ = nullptr, *hudRightScore_ = nullptr;
    HudCard *hudOutpostAllyCard_ = nullptr, *hudOutpostEnemyCard_ = nullptr;
    QLabel *hudOutpostAllyTitle_ = nullptr, *hudOutpostEnemyTitle_ = nullptr;
    QLabel *hudOutpostAlly_ = nullptr, *hudOutpostEnemy_ = nullptr;
    QLabel *hudOutpostAllyPct_ = nullptr, *hudOutpostEnemyPct_ = nullptr;
    TacticalBar *hudOutpostAllyBar_ = nullptr, *hudOutpostEnemyBar_ = nullptr;
    QLabel *hudSelfHp_ = nullptr, *hudSelfHpPct_ = nullptr;
    QLabel *hudSelfHpTag_ = nullptr;
    QLabel *hudLegend_ = nullptr;
    TacticalBar *hudSelfBar_ = nullptr;
    QWidget *hudAllySquad_ = nullptr, *hudEnemySquad_ = nullptr;
    std::array<QLabel *, 4> hudAllyName_{}, hudEnemyName_{};
    std::array<QLabel *, 4> hudAllyHp_{}, hudEnemyHp_{};
    std::array<TacticalBar *, 4> hudAllyHpBar_{}, hudEnemyHpBar_{};
    QVector<HudCard *> hudCards_;
    QVector<QPair<QLabel *, int>> hudFonts_;
    QRectF lastHudContent_;
    int hudBuffRows_ = 0;
    int hudMechRows_ = 0;
    qreal hudScale_ = 1.0;
    int minimapMode_ = 0;   // 0=右下角小地图, 1=展开战术大地图, 2=收起隐藏（M 键切换）
    std::atomic<bool> refreshPending_{false};

    // 兑换面板（O 键）
    QWidget *exchangePanel_ = nullptr;
    FloatingPanel *detailsPanel_ = nullptr;
    QLabel *exchangeKind_ = nullptr, *exchangeOwned_ = nullptr, *exchangeLimit_ = nullptr;
    QLabel *exchangeGold_ = nullptr, *exchangeHint_ = nullptr;
    QLabel *exchangeStatus_ = nullptr;
    QSpinBox *exchangeQty_ = nullptr;
    class QCheckBox *exchangeRemote_ = nullptr;
    std::array<QPushButton *, 3> exchangePresets_{};
    QPushButton *respawnButton_ = nullptr;
    qint64 respawnSentAt_ = -1;
    uint64_t respawnEpoch_ = 0;
    QTimer *exchangeStatusTimer_ = nullptr;
    int exchangeCmdType_ = 0;
    int lastHudFontPx_ = -1;
};
