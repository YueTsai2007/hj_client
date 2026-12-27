#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QRectF>
#include <QString>
#include <QVector>
#include <QWidget>
#include <array>
#include <functional>

class GlassCanvas;
class QStackedWidget;
class QTimer;
class QVariantAnimation;
class VideoView;

// 全屏无黑边作战舞台：画面层、受击暗角层与液态玻璃悬浮 HUD 层铺满整个视口。
class CombatView : public QWidget {
public:
    explicit CombatView(QWidget *parent = nullptr);

    QStackedWidget *stack() const { return stack_; }
    QWidget *hud() const { return hud_; }
    void setLayoutHandler(std::function<void(const QRectF &)> handler) { handler_ = std::move(handler); }

    QRectF contentRect() const { return content_; }
    qreal scale() const { return qMin(content_.width() / 1920.0, content_.height() / 1080.0); }

protected:
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QStackedWidget *stack_ = nullptr;
    QWidget *hud_ = nullptr;
    QRectF content_;
    std::function<void(const QRectF &)> handler_;
};

// 数据驱动的动画基类：仅在动画未结束时运行定时器，静止时不产生重绘。
class MotionWidget : public QWidget {
public:
    explicit MotionWidget(QWidget *parent = nullptr);

protected:
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void wake();
    // 推进 dt 秒，返回是否还需要下一帧
    virtual bool advance(qreal dt) = 0;
    virtual void snapToTarget() = 0;
    static bool approach(qreal &value, qreal target, qreal dt, qreal tau);

private:
    QTimer *motionTimer_ = nullptr;
    QElapsedTimer motionClock_;
};

// 扩张时只移动十字臂，瞄点不动。
class Crosshair : public MotionWidget {
public:
    explicit Crosshair(QWidget *parent = nullptr);
    void setHealthRatio(qreal hpRatio);
    void kick();
    void snapToTarget() override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool advance(qreal dt) override;

private:
    qreal hpRatio_ = -1.0;
    qreal hpShown_ = -1.0;
    qreal hpTrail_ = -1.0;
    qreal trailHold_ = 0.0;
    qreal spread_ = 0.0;
};

// 准星两侧读数：左侧分段热量弧与当前热量，右侧弹量；热量接近上限时变橙并显示警告图标。
// 热量弧的半透明段表示未来 1 秒会冷却掉的部分。
class AimReadout : public MotionWidget {
public:
    explicit AimReadout(QWidget *parent = nullptr);
    void setData(const QString &ammo, const QString &heat, qreal heatRatio, qreal cooldownRatio, bool lowAmmo);
    void kick();
    void showDamage(int amount);
    void setMetrics(qreal scale, int crosshairSide);
    void snapToTarget() override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool advance(qreal dt) override;

private:
    int damage_ = 0;
    qreal damageAge_ = 0.0;
    QString ammo_{"--"}, heat_{"--"};
    qreal heatRatio_ = -1.0;
    qreal heatShown_ = -1.0;
    qreal cooldownRatio_ = 0.0;
    qreal pulsePhase_ = 0.0;
    qreal recoil_ = 0.0;
    qreal lowAmmoFlash_ = 0.0;
    bool lowAmmo_ = false;
    qreal scale_ = 1.0;
    int crosshairSide_ = 156;
};

// 液态玻璃圆角战术卡片（HUD 容器）：实时折射模糊 + 曲面反光 + 双层菲涅尔描边。
class HudCard : public QWidget {
public:
    explicit HudCard(QWidget *parent = nullptr);
    void setRadius(qreal cut) { cut_ = cut; update(); }
    void setAccent(const QColor &color) { accent_ = color; update(); }
    void setWatermark(bool on) { watermark_ = on; update(); }
    void setOpacityAlpha(int alpha) { alpha_ = qBound(40, alpha, 235); update(); }
    void setBackdropSource(VideoView *source) { backdropSource_ = source; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    qreal cut_ = 14.0;
    int alpha_ = 108;
    QColor accent_;
    bool watermark_ = false;
    VideoView *backdropSource_ = nullptr;
};

// 经典大长条斜切基地总血条（液态玻璃外壳 + 18° 大斜切 + 每 1000 HP 刻度 + 掉血残影尾迹）。
class LargeSkewedHealthBar : public QWidget {
public:
    explicit LargeSkewedHealthBar(bool rightAligned, QWidget *parent = nullptr);
    void setAccent(const QColor &color);
    void setTitle(const QString &title);
    void setHealth(const QString &hpText, qreal ratio, bool valid);
    void setHanjiangEmblem(bool enabled, const QString &roleSub = QString());
    void setStatusBadge(const QString &topText, const QString &bottomText);
    void setScale(qreal scale) { scale_ = qBound(0.65, scale, 1.4); update(); }
    void setBackdropSource(VideoView *source) { backdropSource_ = source; }
    void setFallbackBackdrop(const GlassCanvas *canvas) { fallbackCanvas_ = canvas; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool right_ = false;
    bool hanjiangEmblem_ = false;
    QString roleSub_;
    QString badgeTop_;
    QString badgeBottom_;
    QColor accent_{"#ff4655"};
    QString title_;
    QString hpText_{"--"};
    qreal target_ = 0.0;
    qreal current_ = 0.0;
    qreal trail_ = 0.0;
    qreal scale_ = 1.0;
    bool valid_ = false;
    QVariantAnimation *valueAnim_ = nullptr;
    QVariantAnimation *trailAnim_ = nullptr;
    VideoView *backdropSource_ = nullptr;
    const GlassCanvas *fallbackCanvas_ = nullptr;
};

// 竞技级斜切残影进度条：平滑插值 + 掉血白色/金色延迟尾迹 + 末端微光。
class TacticalBar : public QWidget {
public:
    explicit TacticalBar(QWidget *parent = nullptr);
    void setAccent(const QColor &color);
    void setRatio(qreal ratio);
    void reset();
    void setSkew(qreal skew) { skew_ = skew; update(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QColor accent_{"#ff4655"};
    qreal target_ = 0.0;
    qreal current_ = 0.0;
    qreal trail_ = 0.0;
    qreal skew_ = 4.0;
    bool valid_ = false;
    QVariantAnimation *valueAnim_ = nullptr;
    QVariantAnimation *trailAnim_ = nullptr;
};

// 液态玻璃半透明悬浮战场消息流：新事件淡入上浮、带语义色条、随时间渐隐不挡画面。
class FloatingMessageFeed : public QWidget {
public:
    explicit FloatingMessageFeed(QWidget *parent = nullptr);
    void pushMessage(const QString &timeStr, const QString &text, const QColor &accent, bool sticky = false);
    void setMechanismBanner(const QString &text, const QColor &accent);
    void setScale(qreal scale) { scale_ = qBound(0.65, scale, 1.4); update(); }
    void setBackdropSource(VideoView *source) { backdropSource_ = source; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct Toast {
        QString timeStr;
        QString text;
        QColor accent;
        bool sticky = false;
        QElapsedTimer age;
    };
    QVector<Toast> toasts_;
    QString mechanismText_;
    QColor mechanismAccent_{"#e8a33d"};
    qreal scale_ = 1.0;
    QTimer *fadeTimer_ = nullptr;
    VideoView *backdropSource_ = nullptr;
};

// 低血量 / 受击边缘微暗角警示层（纯边缘柔光，绝不遮挡中心准星）。
class VignetteOverlay : public QWidget {
public:
    explicit VignetteOverlay(QWidget *parent = nullptr);
    void setLowHealthRatio(qreal hpRatio);
    void triggerHitFlash();
    void reset();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    qreal lowHpIntensity_ = 0.0;
    qreal hitFlash_ = 0.0;
    qreal phase_ = 0.0;
    QTimer *animTimer_ = nullptr;
};

// 本机卡内嵌 11 模块微胶囊自检条（2 行排布：电源/主控/电容/图传/装甲/RFID + 灯带/小发/大发/UWB/42mm）。
class ModuleStrip : public QWidget {
public:
    explicit ModuleStrip(QWidget *parent = nullptr);
    // status: -1=无数据, 0=异常(橙闪), 1=正常(绿)；只展开异常项，其余合并为一格
    void setStates(const std::array<int, 11> &states);
    int rowCount() const;
    void setScale(qreal scale) { scale_ = qBound(0.65, scale, 1.4); update(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    std::array<int, 11> states_{{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}};
    qreal scale_ = 1.0;
    bool blinkOn_ = true;
    QTimer *blinkTimer_ = nullptr;
};

// 阵亡与复活状态半透明液态玻璃浮层（仅在本机阵亡/待复活时显示，不阻断快捷键）。
class DeathOverlay : public QWidget {
public:
    struct State {
        bool active = false;
        bool isPendingRespawn = false;
        QString killerText;
        int totalDamage = -1;
        int smallDamage = -1;
        int largeDamage = -1;
        int penaltyDamage = -1;
        int currentProgress = -1;
        int totalProgress = -1;
        bool canFreeRespawn = false;
        bool canPayRespawn = false;
        int payGold = -1;
        bool operator==(const State &other) const {
            return active == other.active && isPendingRespawn == other.isPendingRespawn
                && killerText == other.killerText && totalDamage == other.totalDamage
                && smallDamage == other.smallDamage && largeDamage == other.largeDamage
                && penaltyDamage == other.penaltyDamage && currentProgress == other.currentProgress
                && totalProgress == other.totalProgress && canFreeRespawn == other.canFreeRespawn
                && canPayRespawn == other.canPayRespawn && payGold == other.payGold;
        }
    };

    explicit DeathOverlay(QWidget *parent = nullptr);
    void setState(const State &state);
    void setBackdropSource(VideoView *source) { backdropSource_ = source; }
    void setScale(qreal scale) { scale_ = qBound(0.65, scale, 1.4); update(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    State state_;
    VideoView *backdropSource_ = nullptr;
    qreal scale_ = 1.0;
    qreal pulsePhase_ = 0.0;
    QTimer *animTimer_ = nullptr;
};

// 顶部中央关键事件提示横幅（击杀、判罚、低血量、阶段切换、能量机关、基地受击等；最多叠放 2 条）。
class EventAlertOverlay : public QWidget {
public:
    explicit EventAlertOverlay(QWidget *parent = nullptr);
    void pushAlert(const QString &tag, const QString &message, const QColor &accent, int durationMs = 4500);
    void clear();
    // 提示从顶部消失时回调，用于转入底部历史
    void setDismissedHandler(std::function<void(const QString &, const QString &, const QColor &)> handler) { dismissed_ = std::move(handler); }
    void setBackdropSource(VideoView *source) { backdropSource_ = source; }
    void setScale(qreal scale) { scale_ = qBound(0.65, scale, 1.4); update(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct AlertItem {
        QString timeStr;
        QString tag;
        QString message;
        QColor accent;
        qint64 expiresAt = 0;
        int durationMs = 4500;
    };
    QVector<AlertItem> alerts_;
    std::function<void(const QString &, const QString &, const QColor &)> dismissed_;
    QString lastSignature_;
    qint64 lastPushMs_ = 0;
    VideoView *backdropSource_ = nullptr;
    qreal scale_ = 1.0;
    QTimer *fadeTimer_ = nullptr;
};
