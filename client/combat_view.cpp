#include "combat_view.h"
#include "brand.h"
#include "ui_theme.h"
#include "video_view.h"
#include "window_helpers.h"

#include <QDateTime>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QVariantAnimation>
#include <QtMath>
#include <algorithm>
#include <cmath>

CombatView::CombatView(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground, false);
    setAutoFillBackground(false);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName("combatStack");
    hud_ = new QWidget(this);
    hud_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hud_->setAttribute(Qt::WA_NoSystemBackground, true);
}

void CombatView::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    content_ = QRectF(rect());
    stack_->setGeometry(rect());
    hud_->setGeometry(rect());
    hud_->raise();
    if (handler_) handler_(content_);
}

void CombatView::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.fillRect(rect(), ui_theme::kBgDeep);
}

namespace {
void drawWarnIcon(QPainter &p, const QRectF &r, const QColor &fill) {
    QPainterPath triangle;
    triangle.moveTo(r.center().x(), r.top());
    triangle.lineTo(r.right(), r.bottom());
    triangle.lineTo(r.left(), r.bottom());
    triangle.closeSubpath();
    p.save();
    p.fillPath(triangle, fill);
    p.setPen(QPen(QColor(20, 12, 4), qMax(1.2, r.width() * 0.13), Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(r.center().x(), r.top() + r.height() * 0.38), QPointF(r.center().x(), r.top() + r.height() * 0.64));
    p.drawPoint(QPointF(r.center().x(), r.top() + r.height() * 0.84));
    p.restore();
}
// 准星两侧的分段弧形仪表，自下而上填充；warnFrom 之后的空段用淡橙标出危险区，ratio 到 ghostTo 之间填 ghost
void drawGaugeArc(QPainter &p, const QPointF &center, qreal radius, qreal width, bool leftSide,
                  qreal ratio, const QColor &fill, qreal warnFrom = 2.0,
                  qreal ghostTo = 0.0, const QColor &ghost = QColor()) {
    constexpr int segments = 10;
    constexpr qreal span = 90.0;
    constexpr qreal gap = 2.6;
    const QRectF box(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0);
    const qreal start = leftSide ? 225.0 : -45.0;
    const qreal direction = leftSide ? -1.0 : 1.0;
    const qreal step = span / segments;
    const auto arc = [&](qreal from, qreal length, const QColor &color, qreal penWidth) {
        p.setPen(QPen(color, penWidth, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(box, qRound((start + direction * from) * 16.0), qRound(direction * length * 16.0));
    };
    p.save();
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < segments; ++i) {
        const qreal from = i * step + gap * 0.5;
        const qreal length = step - gap;
        arc(from - 0.8, length + 1.6, QColor(4, 9, 16, 110), width + 2.0);
        const qreal safe = qBound(0.0, warnFrom * segments - i, 1.0) * length;
        if (safe > 0.0) arc(from, safe, QColor(255, 255, 255, 70), width);
        if (safe < length) arc(from + safe, length - safe, QColor(255, 160, 80, 120), width);
        const qreal filled = qBound(0.0, ratio * segments - i, 1.0);
        const qreal ghosted = qBound(0.0, ghostTo * segments - i, 1.0);
        if (ghosted > filled) arc(from + length * filled, length * (ghosted - filled), ghost, width);
        if (filled > 0.0) arc(from, length * filled, fill, width);
    }
    p.restore();
}

QPainterPath flamePath(const QRectF &r) {
    const auto at = [&r](qreal x, qreal y) { return QPointF(r.left() + r.width() * x, r.top() + r.height() * y); };
    QPainterPath path(at(0.55, 0.0));
    path.cubicTo(at(0.60, 0.28), at(1.0, 0.42), at(0.95, 0.70));
    path.cubicTo(at(0.92, 0.90), at(0.72, 1.0), at(0.50, 1.0));
    path.cubicTo(at(0.25, 1.0), at(0.05, 0.88), at(0.05, 0.66));
    path.cubicTo(at(0.05, 0.48), at(0.20, 0.42), at(0.26, 0.28));
    path.cubicTo(at(0.34, 0.36), at(0.36, 0.42), at(0.38, 0.48));
    path.cubicTo(at(0.52, 0.34), at(0.56, 0.18), at(0.55, 0.0));
    return path;
}

QPainterPath bulletPath(const QRectF &r) {
    const qreal w = r.width() * 0.46;
    const qreal x = r.center().x() - w * 0.5;
    QPainterPath path(QPointF(x, r.top() + r.height() * 0.74));
    path.lineTo(x, r.top() + r.height() * 0.38);
    path.cubicTo(QPointF(x, r.top() + r.height() * 0.16), QPointF(r.center().x() - w * 0.2, r.top()), QPointF(r.center().x(), r.top()));
    path.cubicTo(QPointF(r.center().x() + w * 0.2, r.top()), QPointF(x + w, r.top() + r.height() * 0.16), QPointF(x + w, r.top() + r.height() * 0.38));
    path.lineTo(x + w, r.top() + r.height() * 0.74);
    path.closeSubpath();
    path.addRect(QRectF(x, r.top() + r.height() * 0.83, w, r.height() * 0.17));
    return path;
}
} // namespace

// ---------------- MotionWidget ----------------

MotionWidget::MotionWidget(QWidget *parent) : QWidget(parent) {
    motionTimer_ = new QTimer(this);
    motionTimer_->setTimerType(Qt::PreciseTimer);
    motionTimer_->setInterval(25);
    connect(motionTimer_, &QTimer::timeout, this, [this] {
        const qreal dt = qMin(0.1, motionClock_.restart() / 1000.0);
        if (!advance(dt)) motionTimer_->stop();
        update();
    });
}

void MotionWidget::hideEvent(QHideEvent *event) {
    motionTimer_->stop();
    snapToTarget();
    QWidget::hideEvent(event);
}

void MotionWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    wake();
}

void MotionWidget::wake() {
    update();
    if (!isVisible() || ui_theme::reduceMotion) {
        motionTimer_->stop();
        snapToTarget();
        return;
    }
    if (motionTimer_->isActive()) return;
    motionClock_.start();
    motionTimer_->start();
}

bool MotionWidget::approach(qreal &value, qreal target, qreal dt, qreal tau) {
    value += (target - value) * (1.0 - std::exp(-dt / tau));
    if (std::abs(target - value) >= 0.002) return true;
    value = target;
    return false;
}

// ---------------- Crosshair ----------------

Crosshair::Crosshair(QWidget *parent) : MotionWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

void Crosshair::setHealthRatio(qreal hpRatio) {
    const qreal p = hpRatio < 0 ? -1.0 : qBound(0.0, hpRatio, 1.0);
    if (qFuzzyCompare(p + 2.0, hpRatio_ + 2.0)) return;
    const bool snap = p < 0.0 || hpRatio_ < 0.0 || ui_theme::reduceMotion;
    if (p < hpRatio_) trailHold_ = 0.25;
    hpRatio_ = p;
    if (snap) snapToTarget();
    wake();
}

void Crosshair::kick() {
    if (ui_theme::reduceMotion || !isVisible()) return;
    spread_ = 1.0;
    wake();
}

void Crosshair::snapToTarget() {
    hpShown_ = hpTrail_ = hpRatio_;
    trailHold_ = 0.0;
    spread_ = 0.0;
}

bool Crosshair::advance(qreal dt) {
    bool active = approach(hpShown_, hpRatio_, dt, 0.07);
    active |= approach(spread_, 0.0, dt, 0.11);
    if (hpTrail_ <= hpShown_) {
        hpTrail_ = hpShown_;
    } else if (trailHold_ > 0.0) {
        trailHold_ -= dt;
        active = true;
    } else {
        active |= approach(hpTrail_, hpRatio_, dt, 0.22);
    }
    return active;
}

void Crosshair::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPointF center(width() / 2.0, height() / 2.0);
    const qreal side = qMin(width(), height());
    const qreal arm = side * 0.13;
    const qreal gap = side * (0.045 + 0.05 * spread_);

    painter.setPen(QPen(QColor(242, 247, 252, 170), 1.6));
    painter.drawLine(QPointF(center.x() - gap - arm, center.y()), QPointF(center.x() - gap, center.y()));
    painter.drawLine(QPointF(center.x() + gap, center.y()), QPointF(center.x() + gap + arm, center.y()));
    painter.drawLine(QPointF(center.x(), center.y() - gap - arm), QPointF(center.x(), center.y() - gap));
    painter.drawLine(QPointF(center.x(), center.y() + gap), QPointF(center.x(), center.y() + gap + arm));

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 201, 113, 235));
    painter.drawEllipse(center, 2.2, 2.2);

    const qreal arcR = side * 0.36;
    drawGaugeArc(painter, center, arcR, qMax(3.0, side * 0.024), false, hpShown_,
                 hpRatio_ < 0.30 ? ui_theme::kWarn : ui_theme::kGreen, 2.0, hpTrail_, QColor(255, 255, 255, 205));

    // 顶部与底部悍匠齿轮微刻度
    painter.setPen(QPen(QColor(232, 163, 61, 95), 1.3));
    for (int deg : {-105, -90, -75, 75, 90, 105}) {
        const qreal rad = qDegreesToRadians(qreal(deg));
        painter.drawLine(QPointF(center.x() + std::cos(rad) * (arcR - 2.0), center.y() + std::sin(rad) * (arcR - 2.0)),
                         QPointF(center.x() + std::cos(rad) * (arcR + 3.8), center.y() + std::sin(rad) * (arcR + 3.8)));
    }
}

// ---------------- AimReadout ----------------

static constexpr qreal kHeatWarnRatio = 0.78;
static constexpr qreal kDamageSeconds = 0.9;

AimReadout::AimReadout(QWidget *parent) : MotionWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

void AimReadout::setData(const QString &ammo, const QString &heat, qreal heatRatio, qreal cooldownRatio, bool lowAmmo) {
    if (ammo_ == ammo && heat_ == heat && lowAmmo_ == lowAmmo && qFuzzyCompare(heatRatio_ + 2.0, heatRatio + 2.0)
        && qFuzzyCompare(cooldownRatio_ + 2.0, cooldownRatio + 2.0)) return;
    const bool snap = heatRatio < 0.0 || heatRatio_ < 0.0 || ui_theme::reduceMotion;
    if (lowAmmo && !lowAmmo_ && !ui_theme::reduceMotion) lowAmmoFlash_ = 3.0;
    if (!lowAmmo) lowAmmoFlash_ = 0.0;
    ammo_ = ammo;
    heat_ = heat;
    heatRatio_ = heatRatio;
    cooldownRatio_ = cooldownRatio;
    lowAmmo_ = lowAmmo;
    if (snap) heatShown_ = heatRatio_;
    wake();
}

void AimReadout::kick() {
    if (ui_theme::reduceMotion || !isVisible()) return;
    recoil_ = 1.0;
    wake();
}

void AimReadout::showDamage(int amount) {
    if (amount <= 0 || ui_theme::reduceMotion || !isVisible()) return;
    // 短时间内的连击合并，不堆叠到控件边界之外。
    if (damageAge_ < 0.25) damage_ += amount;
    else damage_ = amount;
    damageAge_ = 0.0;
    wake();
}

void AimReadout::snapToTarget() {
    heatShown_ = heatRatio_;
    recoil_ = 0.0;
    lowAmmoFlash_ = 0.0;
    damage_ = 0;
    pulsePhase_ = 0.0;
}

bool AimReadout::advance(qreal dt) {
    bool active = approach(heatShown_, heatRatio_, dt, heatRatio_ > heatShown_ ? 0.045 : 0.09);
    active |= approach(recoil_, 0.0, dt, 0.09);
    const bool pulsing = heatRatio_ > kHeatWarnRatio && !ui_theme::reduceMotion;
    if (pulsing) {
        const qreal level = qBound(0.0, (heatRatio_ - kHeatWarnRatio) / (1.0 - kHeatWarnRatio), 1.0);
        pulsePhase_ = std::fmod(pulsePhase_ + dt * 2.0 * M_PI * (1.2 + 1.4 * level), 2.0 * M_PI);
        active = true;
    } else {
        pulsePhase_ = 0.0;
    }
    if (lowAmmoFlash_ > 0.0) {
        lowAmmoFlash_ = qMax(0.0, lowAmmoFlash_ - dt);
        active = true;
    }
    if (damage_ > 0) {
        damageAge_ += dt;
        if (damageAge_ >= kDamageSeconds) damage_ = 0;
    }
    return active || damage_ > 0;
}

void AimReadout::setMetrics(qreal scale, int crosshairSide) {
    scale_ = scale;
    crosshairSide_ = crosshairSide;
    update();
}

void AimReadout::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF center(width() * 0.5, height() * 0.5);
    const qreal arcR = crosshairSide_ * 0.36;
    const bool hot = heatRatio_ > kHeatWarnRatio;
    const QColor heatColor = hot ? ui_theme::kWarn : heatRatio_ > 0.50 ? ui_theme::kGoldLight : ui_theme::kCyan;
    const qreal pulse = 0.5 - 0.5 * std::cos(pulsePhase_);
    const QColor arcColor = hot ? heatColor.lighter(100 + qRound(45.0 * pulse)) : heatColor;
    QColor cooling = arcColor;
    cooling.setAlpha(125);
    drawGaugeArc(p, center, arcR, qMax(3.0, crosshairSide_ * 0.024) * (1.0 + 0.35 * pulse), true,
                 qMax(0.0, heatShown_ - cooldownRatio_), arcColor, kHeatWarnRatio, heatShown_, cooling);

    QFont font = p.font();
    font.setPixelSize(qMax(15, qRound(20.0 * scale_)));
    font.setWeight(QFont::DemiBold);
    const QFontMetricsF fm(font);
    const qreal digitH = fm.tightBoundingRect(QStringLiteral("0")).height();
    const qreal baseline = center.y() + digitH * 0.5;
    const qreal icon = digitH * 1.05;
    const qreal iconY = center.y() - icon * 0.5;
    const qreal offset = arcR + qMax(8.0, 11.0 * scale_);
    const qreal spacing = qMax(3.0, 4.0 * scale_);

    // 无底板：细柔描边代替厚描边，亮画面上仍可辨认
    const auto drawShape = [&p](const QPainterPath &path, const QColor &color) {
        p.strokePath(path, QPen(QColor(4, 9, 16, 95), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.strokePath(path, QPen(QColor(4, 9, 16, 150), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.fillPath(path, color);
    };
    const auto drawValue = [&](qreal x, const QString &text, const QColor &color) {
        QPainterPath path;
        path.addText(QPointF(x, baseline), font, text);
        drawShape(path, color);
    };

    const qreal heatX = center.x() - offset - fm.horizontalAdvance(heat_);
    const QRectF heatIcon(heatX - spacing - icon, iconY, icon, icon);
    drawValue(heatX, heat_, hot ? ui_theme::kWarn : ui_theme::kTextPrimary);
    if (hot) drawWarnIcon(p, heatIcon, ui_theme::kWarn);
    else drawShape(flamePath(heatIcon.adjusted(icon * 0.1, 0, -icon * 0.1, 0)), heatColor);

    const QRectF ammoIcon(center.x() + offset, iconY, icon * 0.8, icon);
    const qreal flash = 0.5 - 0.5 * std::cos(lowAmmoFlash_ * 2.0 * M_PI * 1.5);
    const QColor ammoColor = lowAmmo_ ? ui_theme::kWarn : ui_theme::kGoldLight;
    p.setOpacity(1.0 - 0.7 * flash);
    drawShape(bulletPath(ammoIcon.translated(0, icon * 0.38 * recoil_)), ammoColor);
    p.setOpacity(1.0);
    drawValue(ammoIcon.right() + spacing, ammo_, lowAmmo_ ? ui_theme::kWarn : ui_theme::kTextPrimary);

    if (damage_ > 0) {
        const qreal t = damageAge_ / kDamageSeconds;
        const qreal rise = (1.0 - (1.0 - t) * (1.0 - t)) * arcR * 0.45;
        p.setOpacity(t < 0.6 ? 1.0 : (1.0 - t) / 0.4);
        QPainterPath path;
        const qreal y = qMax(digitH + 2.0, center.y() - arcR * 0.72 - rise);
        path.addText(QPointF(center.x() + arcR * 0.86, y), font, QStringLiteral("-%1").arg(damage_));
        drawShape(path, ui_theme::kWarn);
    }
    p.setOpacity(1.0);
}

// ---------------- HudCard (Liquid Glass) ----------------

HudCard::HudCard(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
}

void HudCard::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    QPainterPath path;
    path.addRoundedRect(r, cut_, cut_);

    QImage backdrop;
    QSizeF vpSize;
    QPointF posInVp;
    ui_theme::resolveWidgetBackdrop(
        this,
        backdropSource_,
        backdropSource_ ? backdropSource_->blurredBackdrop() : QImage(),
        nullptr,
        QImage(),
        backdrop, vpSize, posInVp);
    const QColor accent = accent_.isValid() ? accent_ : ui_theme::kGold;

    ui_theme::drawLiquidGlass(painter, path, r, backdrop, vpSize, posInVp, accent, alpha_);

    if (watermark_) {
        painter.save();
        painter.setClipPath(path);
        const int sz = qBound(42, qRound(qMin(r.width(), r.height()) * 0.85), 120);
        painter.setOpacity(0.065);
        painter.drawPixmap(QPointF(r.right() - sz * 0.82, r.bottom() - sz * 0.82),
                           brand::logo(sz, devicePixelRatioF()));
        painter.restore();
    }
}

// ---------------- LargeSkewedHealthBar (Unified HanJiang Liquid Glass Wing) ----------------

LargeSkewedHealthBar::LargeSkewedHealthBar(bool rightAligned, QWidget *parent)
    : QWidget(parent), right_(rightAligned) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);

    valueAnim_ = new QVariantAnimation(this);
    valueAnim_->setDuration(200);
    valueAnim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(valueAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        current_ = v.toReal();
        update();
    });

    trailAnim_ = new QVariantAnimation(this);
    trailAnim_->setDuration(560);
    trailAnim_->setEasingCurve(QEasingCurve::OutQuad);
    connect(trailAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        trail_ = v.toReal();
        update();
    });
}

void LargeSkewedHealthBar::setHanjiangEmblem(bool enabled, const QString &roleSub) {
    hanjiangEmblem_ = enabled;
    roleSub_ = roleSub;
    update();
}

void LargeSkewedHealthBar::setStatusBadge(const QString &topText, const QString &bottomText) {
    if (badgeTop_ == topText && badgeBottom_ == bottomText) return;
    badgeTop_ = topText;
    badgeBottom_ = bottomText;
    update();
}

void LargeSkewedHealthBar::setAccent(const QColor &color) {
    if (accent_ == color) return;
    accent_ = color;
    update();
}

void LargeSkewedHealthBar::setTitle(const QString &title) {
    if (title_ == title) return;
    title_ = title;
    update();
}

void LargeSkewedHealthBar::setHealth(const QString &hpText, qreal ratio, bool valid) {
    if (hpText_ == hpText && valid_ == valid && (!valid || qFuzzyCompare(qBound(0.0, ratio, 1.0) + 1.0, target_ + 1.0)))
        return;
    hpText_ = hpText;
    if (!valid) {
        valid_ = false;
        target_ = current_ = trail_ = 0.0;
        valueAnim_->stop();
        trailAnim_->stop();
        update();
        return;
    }
    const qreal clamped = qBound(0.0, ratio, 1.0);
    if (!valid_) {
        valid_ = true;
        target_ = current_ = trail_ = clamped;
        update();
        return;
    }
    if (qFuzzyCompare(clamped + 1.0, target_ + 1.0)) {
        update();
        return;
    }
    if (ui_theme::reduceMotion) {
        valueAnim_->stop();
        trailAnim_->stop();
        target_ = current_ = trail_ = clamped;
        update();
        return;
    }
    const qreal prev = current_;
    target_ = clamped;
    valueAnim_->stop();
    valueAnim_->setStartValue(current_);
    valueAnim_->setEndValue(target_);
    valueAnim_->start();

    if (target_ < prev) {
        trailAnim_->stop();
        trailAnim_->setStartValue(qMax(trail_, prev));
        trailAnim_->setEndValue(target_);
        trailAnim_->start();
    } else {
        trailAnim_->stop();
        trail_ = target_;
    }
}

void LargeSkewedHealthBar::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    const qreal cut = qMin(r.height() * 0.44, 28.0 * scale_);
    const qreal outerCut = qMin(r.height() * 0.22, 12.0 * scale_);

    // 一体化大斜切翼外框
    QPolygonF poly;
    if (!right_) {
        poly << r.topLeft()
             << QPointF(r.right() - cut, r.top())
             << r.bottomRight()
             << QPointF(r.left() + outerCut, r.bottom())
             << QPointF(r.left(), r.bottom() - outerCut);
    } else {
        poly << QPointF(r.left() + cut, r.top())
             << r.topRight()
             << QPointF(r.right(), r.bottom() - outerCut)
             << QPointF(r.right() - outerCut, r.bottom())
             << r.bottomLeft();
    }
    QPainterPath shape;
    shape.addPolygon(poly);
    shape.closeSubpath();

    // 1. 整体液态玻璃折射底盘（支持作战视图图传与数据视图环境光画布）
    QImage backdrop;
    QSizeF vpSize;
    QPointF posInVp;
    ui_theme::resolveWidgetBackdrop(
        this,
        backdropSource_,
        backdropSource_ ? backdropSource_->blurredBackdrop() : QImage(),
        fallbackCanvas_,
        fallbackCanvas_ ? fallbackCanvas_->blurredBackdrop() : QImage(),
        backdrop, vpSize, posInVp);
    ui_theme::drawLiquidGlass(p, shape, r, backdrop, vpSize, posInVp, accent_, 112);

    // 2. 划分「内嵌徽标翼区」与「精密血条主区」
    const bool compact = r.width() < 475;
    const qreal capW = hanjiangEmblem_ ? (compact ? 60.0 : qMin(r.width() * 0.32, 194.0 * scale_))
                     : (!badgeTop_.isEmpty() ? qMin(r.width() * 0.32, 180.0 * scale_) : 0.0);
    const qreal slant = 14.0 * scale_;
    const QRectF barZone = !right_
        ? QRectF(r.left() + capW, r.top(), r.width() - capW, r.height())
        : QRectF(r.left(), r.top(), r.width() - capW, r.height());

    // 3. 左侧内嵌悍匠齿轮徽标翼
    if (hanjiangEmblem_ && !right_) {
        p.save();
        p.setClipPath(shape);
        QLinearGradient goldGlow(r.left(), 0, r.left() + capW + slant, 0);
        goldGlow.setColorAt(0.0, QColor(232, 163, 61, 82));
        goldGlow.setColorAt(0.75, QColor(232, 163, 61, 22));
        goldGlow.setColorAt(1.0, QColor(232, 163, 61, 0));
        p.fillRect(QRectF(r.left(), r.top(), capW + slant, r.height()), goldGlow);

        const qreal badgeR = qMin(r.height() * 0.36, 25.0 * scale_);
        const QPointF c(r.left() + 14.0 * scale_ + badgeR, r.center().y());
        QRadialGradient halo(c, badgeR * 1.25);
        halo.setColorAt(0.0, QColor(232, 163, 61, 118));
        halo.setColorAt(0.75, QColor(18, 13, 6, 190));
        halo.setColorAt(1.0, QColor(8, 12, 18, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(c, badgeR * 1.15, badgeR * 1.15);

        p.save();
        p.translate(c);
        QPen dash(QColor(255, 201, 113, 225), qMax(1.6, 2.0 * scale_), Qt::CustomDashLine);
        dash.setDashPattern({2.2, 2.6});
        p.setPen(dash);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(0, 0), badgeR, badgeR);
        p.restore();

        const int logoPx = qMax(16, qRound(badgeR * 1.38));
        const QPixmap pm = brand::logo(logoPx, devicePixelRatioF());
        if (!pm.isNull())
            p.drawPixmap(QPointF(c.x() - logoPx / 2.0, c.y() - logoPx / 2.0), pm);

        const QRectF txtBox(c.x() + badgeR + 9.0 * scale_, r.top() + 8.0 * scale_,
                            capW - (badgeR * 2.0 + 20.0 * scale_), r.height() - 16.0 * scale_);
        QFont fTitle = p.font();
        fTitle.setPixelSize(qMax(11, qRound(15.0 * scale_)));
        fTitle.setBold(true);
        p.setFont(fTitle);
        p.setPen(ui_theme::kGoldLight);
        if (!compact) p.drawText(txtBox, Qt::AlignLeft | Qt::AlignTop, QStringLiteral("悍匠 · HJ"));

        QFont fSub = p.font();
        fSub.setPixelSize(qMax(12, qRound(14.0 * scale_)));
        fSub.setBold(false);
        p.setFont(fSub);
        p.setPen(ui_theme::kTextSecondary);
        if (!compact) p.drawText(txtBox, Qt::AlignLeft | Qt::AlignBottom, roleSub_);

        p.setPen(QPen(QColor(255, 201, 113, 215), 2.0));
        p.drawLine(QPointF(barZone.left() + slant, r.top() + 2),
                   QPointF(barZone.left() - slant * 0.35, r.bottom() - 2));
        p.restore();
    }

    // 4. 右侧对称内嵌在线信号/FPS 微翼
    if (right_ && !badgeTop_.isEmpty()) {
        p.save();
        p.setClipPath(shape);
        const QRectF rightCap(barZone.right() + 4.0 * scale_, r.top() + 8.0 * scale_,
                              capW - 18.0 * scale_, r.height() - 16.0 * scale_);
        QFont fTop = p.font();
        fTop.setPixelSize(qMax(13, qRound(15.0 * scale_)));
        fTop.setBold(true);
        p.setFont(fTop);
        p.setPen(ui_theme::kCyan);
        p.drawText(rightCap, Qt::AlignRight | Qt::AlignTop, badgeTop_);

        QFont fBot = p.font();
        fBot.setPixelSize(qMax(12, qRound(14.0 * scale_)));
        fBot.setBold(false);
        p.setFont(fBot);
        p.setPen(ui_theme::kTextSecondary);
        p.drawText(rightCap, Qt::AlignRight | Qt::AlignBottom,
                   p.fontMetrics().elidedText(badgeBottom_, Qt::ElideRight, int(rightCap.width())));

        p.setPen(QPen(QColor(60, 232, 255, 165), 1.8));
        p.drawLine(QPointF(barZone.right() - slant, r.top() + 2),
                   QPointF(barZone.right() + slant * 0.35, r.bottom() - 2));
        p.restore();
    }

    // 5. 精密双层结构血条区：上半部标题 + 大号发光数值 + 百分比；下半部 10 格独立斜切能量装甲槽！
    const qreal padL = !right_ ? slant + 16.0 * scale_ : cut + 14.0 * scale_;
    const qreal padR = !right_ ? cut + 14.0 * scale_ : slant + 16.0 * scale_;
    const QRectF inner(barZone.left() + padL, r.top() + 6.0 * scale_,
                       barZone.width() - padL - padR, r.height() - 12.0 * scale_);

    // 上半部：标题与大数值
    const qreal headerH = inner.height() * 0.54;
    const QRectF headerRect(inner.left(), inner.top(), inner.width(), headerH);
    const QString pctText = valid_ ? QStringLiteral("%1%").arg(qRound(current_ * 100.0)) : QStringLiteral("--%");

    QFont capFont = p.font();
    capFont.setPixelSize(qMax(12, qRound(14.0 * scale_)));
    capFont.setBold(true);
    p.setFont(capFont);
    p.setPen(ui_theme::kTextSecondary);
    if (headerRect.width() >= 255)
        p.drawText(headerRect, (right_ ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter, title_);

    // 中间/内侧大号发光 HP 读数
    QFont hpFont = p.font();
    hpFont.setPixelSize(qMax(21, qRound(27.0 * scale_)));
    hpFont.setBold(true);
    p.setFont(hpFont);
    const Qt::Alignment hpAlign = (right_ ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter;
    const QString hpDisplay = hpText_ + QStringLiteral(" HP") + (headerRect.width() >= 205 && valid_ ? "  " + pctText : QString());
    p.setPen(QColor(0, 0, 0, 140));
    p.drawText(headerRect.translated(1.0, 1.2), hpAlign, hpDisplay);
    p.setPen(ui_theme::kTextPrimary);
    p.drawText(headerRect, hpAlign, hpDisplay);

    // 下半部：精密 10 段斜切装甲能量槽（每格 = 500 HP，带凹槽纹理、掉血残影与白热前沿光斑）
    const qreal trackH = qMax(10.0, inner.height() * 0.36);
    const QRectF trackRect(inner.left(), inner.bottom() - trackH, inner.width(), trackH);
    const qreal segSkew = trackH * 0.45;
    const int segments = 10;
    const qreal segGap = qMax(2.0, 3.0 * scale_);
    const qreal segW = (trackRect.width() - segSkew - segGap * (segments - 1)) / segments;

    auto makeSkewPath = [&](qreal x0, qreal x1) {
        QPainterPath sp;
        if (!right_) {
            sp.moveTo(x0 + segSkew, trackRect.top());
            sp.lineTo(x1 + segSkew, trackRect.top());
            sp.lineTo(x1, trackRect.bottom());
            sp.lineTo(x0, trackRect.bottom());
        } else {
            sp.moveTo(x0, trackRect.top());
            sp.lineTo(x1, trackRect.top());
            sp.lineTo(x1 + segSkew, trackRect.bottom());
            sp.lineTo(x0 + segSkew, trackRect.bottom());
        }
        sp.closeSubpath();
        return sp;
    };

    // 绘制 10 格独立斜切槽
    for (int i = 0; i < segments; ++i) {
        // left bar: 0..9 从左向右填充；right bar: 0..9 从右向左填充
        const int logicalIdx = right_ ? (segments - 1 - i) : i;
        const qreal x0 = trackRect.left() + i * (segW + segGap);
        const qreal x1 = x0 + segW;
        const QPainterPath segPath = makeSkewPath(x0, x1);

        // 凹槽深色玻璃底 + 极细冰透内边框
        p.fillPath(segPath, QColor(6, 12, 22, 140));
        p.strokePath(segPath, QPen(QColor(210, 232, 255, 58), 0.9));

        if (!valid_) continue;
        const qreal segStart = logicalIdx / qreal(segments);
        const qreal segEnd = (logicalIdx + 1) / qreal(segments);
        const qreal segFill = qBound(0.0, (current_ - segStart) / (segEnd - segStart), 1.0);
        const qreal segTrail = qBound(0.0, (trail_ - segStart) / (segEnd - segStart), 1.0);

        p.save();
        p.setClipPath(segPath);

        // 掉血金色/白热残影（沿斜切平行四边形边缘裁切）
        if (segTrail > segFill + 0.01) {
            const qreal tx0 = right_ ? (x1 - segW * segTrail) : x0;
            const qreal tx1 = right_ ? x1 : (x0 + segW * segTrail);
            p.fillPath(makeSkewPath(tx0, tx1), QColor(255, 224, 163, 210));
        }

        // 主能量格填充（平行四边形斜切填充 + 顶部液态高光）
        if (segFill > 0.005) {
            const qreal fx0 = right_ ? (x1 - segW * segFill) : x0;
            const qreal fx1 = right_ ? x1 : (x0 + segW * segFill);
            const QPainterPath fillPath = makeSkewPath(fx0, fx1);
            QLinearGradient g(QPointF(0, trackRect.top()), QPointF(0, trackRect.bottom()));
            g.setColorAt(0.0, accent_.lighter(135));
            g.setColorAt(0.45, accent_);
            g.setColorAt(1.0, accent_.darker(130));
            p.fillPath(fillPath, g);

            // 顶部细高光条
            p.save();
            p.setClipPath(fillPath, Qt::IntersectClip);
            p.fillRect(QRectF(x0, trackRect.top(), segW + segSkew, trackH * 0.30), QColor(255, 255, 255, 78));
            p.restore();

            // 如果这是正在消耗的边缘格，绘制平行于斜边的白热光刃前沿
            if (segFill > 0.02 && segFill < 0.99) {
                const qreal edgeW = qMin(2.5, fx1 - fx0);
                const QPainterPath edgePath = right_
                    ? makeSkewPath(fx0, fx0 + edgeW)
                    : makeSkewPath(fx1 - edgeW, fx1);
                p.fillPath(edgePath, QColor(255, 255, 255, 235));
            }
        }
        p.restore();
    }

    // 6. 统一外描边（左翼：悍匠金渐变向阵营色；右翼：阵营色渐变向战术青）
    QLinearGradient borderGrad(r.left(), 0, r.right(), 0);
    if (!right_ && hanjiangEmblem_) {
        borderGrad.setColorAt(0.0, ui_theme::kGoldLight);
        borderGrad.setColorAt(0.28, ui_theme::kGold);
        borderGrad.setColorAt(0.45, accent_);
        borderGrad.setColorAt(1.0, accent_.lighter(120));
    } else if (right_ && !badgeTop_.isEmpty()) {
        borderGrad.setColorAt(0.0, accent_.lighter(120));
        borderGrad.setColorAt(0.65, accent_);
        borderGrad.setColorAt(1.0, ui_theme::kCyan);
    } else {
        borderGrad.setColorAt(0.0, accent_);
        borderGrad.setColorAt(1.0, accent_.lighter(120));
    }
    p.strokePath(shape, QPen(QBrush(borderGrad), 1.6));
}

// ---------------- TacticalBar ----------------

TacticalBar::TacticalBar(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMinimumHeight(4);

    valueAnim_ = new QVariantAnimation(this);
    valueAnim_->setDuration(180);
    valueAnim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(valueAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        current_ = v.toReal();
        update();
    });

    trailAnim_ = new QVariantAnimation(this);
    trailAnim_->setDuration(520);
    trailAnim_->setEasingCurve(QEasingCurve::OutQuad);
    connect(trailAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        trail_ = v.toReal();
        update();
    });
}

void TacticalBar::setAccent(const QColor &color) {
    if (accent_ == color) return;
    accent_ = color;
    update();
}

void TacticalBar::reset() {
    if (!valid_ && qFuzzyIsNull(target_) && qFuzzyIsNull(current_) && qFuzzyIsNull(trail_)) return;
    valid_ = false;
    target_ = current_ = trail_ = 0.0;
    valueAnim_->stop();
    trailAnim_->stop();
    update();
}

void TacticalBar::setRatio(qreal ratio) {
    const qreal clamped = qBound(0.0, ratio, 1.0);
    if (!valid_) {
        valid_ = true;
        target_ = current_ = trail_ = clamped;
        update();
        return;
    }
    if (qFuzzyCompare(clamped + 1.0, target_ + 1.0)) return;
    if (ui_theme::reduceMotion) {
        valueAnim_->stop();
        trailAnim_->stop();
        target_ = current_ = trail_ = clamped;
        update();
        return;
    }
    const qreal prev = current_;
    target_ = clamped;

    valueAnim_->stop();
    valueAnim_->setStartValue(current_);
    valueAnim_->setEndValue(target_);
    valueAnim_->start();

    if (target_ < prev) {
        trailAnim_->stop();
        trailAnim_->setStartValue(qMax(trail_, prev));
        trailAnim_->setEndValue(target_);
        trailAnim_->start();
    } else {
        trailAnim_->stop();
        trail_ = target_;
    }
}

void TacticalBar::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r(rect());
    const qreal sk = qMin(skew_, r.height() * 0.8);

    auto skewedRect = [&](qreal w) {
        QPainterPath path;
        const qreal rw = qBound(0.0, w, r.width());
        if (rw <= 0.5) return path;
        path.moveTo(r.left() + sk, r.top());
        path.lineTo(r.left() + rw, r.top());
        path.lineTo(r.left() + qMax(0.0, rw - sk), r.bottom());
        path.lineTo(r.left(), r.bottom());
        path.closeSubpath();
        return path;
    };

    p.fillPath(skewedRect(r.width()), QColor(255, 255, 255, 28));
    if (!valid_) return;

    if (trail_ > current_ + 0.004) {
        p.fillPath(skewedRect(r.width() * trail_), QColor(255, 224, 163, 185));
    }

    if (current_ > 0.002) {
        const qreal fw = r.width() * current_;
        const QPainterPath fp = skewedRect(fw);
        QLinearGradient grad(r.left(), 0, r.left() + fw, 0);
        grad.setColorAt(0.0, accent_.darker(125));
        grad.setColorAt(0.80, accent_);
        grad.setColorAt(1.0, accent_.lighter(145));
        p.fillPath(fp, grad);
        // 顶部液态高光 + 末端白热光刃
        p.save();
        p.setClipPath(fp);
        p.fillRect(QRectF(r.left(), r.top(), fw, r.height() * 0.35), QColor(255, 255, 255, 65));
        if (fw > 4.0) p.fillRect(QRectF(r.left() + fw - sk - 2.0, r.top(), 2.5, r.height()), QColor(255, 255, 255, 215));
        p.restore();
    }
    // 4 段精密微刻度
    p.setPen(QPen(QColor(5, 10, 18, 120), 1.0));
    for (int i = 1; i < 4; ++i) {
        const qreal x = r.left() + r.width() * i / 4.0;
        p.drawLine(QPointF(x + sk * 0.4, r.top()), QPointF(x - sk * 0.4, r.bottom()));
    }
}

// ---------------- FloatingMessageFeed (Liquid Glass Toasts) ----------------

FloatingMessageFeed::FloatingMessageFeed(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    fadeTimer_ = new QTimer(this);
    fadeTimer_->setInterval(250);
    connect(fadeTimer_, &QTimer::timeout, this, [this] {
        if (toasts_.isEmpty()) return;
        for (int i = toasts_.size() - 1; i >= 0; --i)
            if (toasts_[i].age.elapsed() >= (toasts_[i].sticky ? 15000 : 10000))
                toasts_.removeAt(i);
        update();
    });
    fadeTimer_->start();
}

void FloatingMessageFeed::pushMessage(const QString &timeStr, const QString &text, const QColor &accent, bool sticky) {
    if (text.isEmpty()) return;
    if (!toasts_.isEmpty() && toasts_.first().text == text) return;
    Toast t;
    t.timeStr = timeStr;
    t.text = text;
    t.accent = accent;
    t.sticky = sticky;
    t.age.start();
    toasts_.prepend(t);
    while (toasts_.size() > 3) toasts_.removeLast();
    update();
}

void FloatingMessageFeed::setMechanismBanner(const QString &text, const QColor &accent) {
    if (mechanismText_ == text && mechanismAccent_ == accent) return;
    mechanismText_ = text;
    mechanismAccent_ = accent;
    update();
}

void FloatingMessageFeed::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    QImage backdrop;
    QSizeF vpSize;
    QPointF posInVp;
    ui_theme::resolveWidgetBackdrop(
        this,
        backdropSource_,
        backdropSource_ ? backdropSource_->blurredBackdrop() : QImage(),
        nullptr,
        QImage(),
        backdrop, vpSize, posInVp);
    const qreal rowH = qMax(24.0, 27.0 * scale_);
    const qreal gap = qMax(3.5, 4.5 * scale_);
    qreal y = height();

    auto drawPill = [&](const QString &prefix, const QString &body, const QColor &accent, qreal opacity) {
        if (opacity <= 0.02 || y - rowH < 0) return;
        y -= rowH;
        const QRectF r(0.5, y + 0.5, width() - 1.0, rowH - 1.0);
        p.save();
        p.setOpacity(opacity);

        QPainterPath path;
        const qreal pillRad = rowH * 0.36;
        path.addRoundedRect(r, pillRad, pillRad);
        ui_theme::drawLiquidGlass(p, path, r, backdrop, vpSize, posInVp, accent, 108);

        // 左侧圆润语义发光竖条
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(r.left() + 6.0, r.top() + 5.0, 3.0, r.height() - 10.0), 1.5, 1.5);

        QFont f = p.font();
        f.setPixelSize(qMax(13, qRound(15.0 * scale_)));
        f.setBold(true);
        p.setFont(f);
        p.setPen(accent.lighter(125));
        const QRectF prefixRect(r.left() + 15.0 * qMax(0.85, scale_), r.top(), qMax(72.0, 85.0 * scale_), r.height());
        p.drawText(prefixRect, Qt::AlignVCenter | Qt::AlignLeft, prefix);

        f.setBold(false);
        p.setFont(f);
        p.setPen(ui_theme::kTextPrimary);
        const QRectF textRect(prefixRect.right() + 6.0 * scale_, r.top(), r.width() - prefixRect.width() - 24.0 * scale_, r.height());
        const QString elided = p.fontMetrics().elidedText(body, Qt::ElideRight, qRound(textRect.width()));
        p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);

        p.restore();
        y -= gap;
    };

    if (!mechanismText_.isEmpty()) {
        drawPill(QStringLiteral("赛况"), mechanismText_, mechanismAccent_, 0.98);
    }

    for (const auto &toast : toasts_) {
        const qint64 elapsed = toast.age.elapsed();
        const int duration = toast.sticky ? 15000 : 10000;
        qreal opacity = 0.95;
        if (elapsed < 220) {
            opacity = 0.95 * (elapsed / 220.0);
        } else if (elapsed > duration - 2000) {
            opacity = qMax(0.0, (duration - elapsed) / 2000.0) * 0.95;
        }
        drawPill(toast.timeStr, toast.text, toast.accent, opacity);
    }
}

// ---------------- VignetteOverlay (Low-HP / Hit Edge Pulse) ----------------

VignetteOverlay::VignetteOverlay(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    animTimer_ = new QTimer(this);
    animTimer_->setInterval(40);
    connect(animTimer_, &QTimer::timeout, this, [this] {
        bool active = false;
        if (hitFlash_ > 0.01) {
            hitFlash_ = qMax(0.0, hitFlash_ - 0.08);
            active = true;
        }
        if (lowHpIntensity_ > 0.01 && !ui_theme::reduceMotion) {
            phase_ += 0.14;
            if (phase_ > 628.318) phase_ -= 628.318;
            active = true;
        }
        if (active) update();
        else animTimer_->stop();
    });
}

void VignetteOverlay::setLowHealthRatio(qreal hpRatio) {
    const qreal next = (hpRatio >= 0.0 && hpRatio < 0.30) ? qBound(0.15, (0.30 - hpRatio) / 0.30, 1.0) : 0.0;
    if (next > 0.01 && !ui_theme::reduceMotion && !animTimer_->isActive()) animTimer_->start();
    if (qFuzzyCompare(next + 1.0, lowHpIntensity_ + 1.0)) return;
    lowHpIntensity_ = next;
    update();
}

void VignetteOverlay::triggerHitFlash() {
    hitFlash_ = 1.0;
    if (!animTimer_->isActive()) animTimer_->start();
    update();
}

void VignetteOverlay::reset() {
    lowHpIntensity_ = 0.0;
    hitFlash_ = 0.0;
    phase_ = 0.0;
    if (animTimer_) animTimer_->stop();
    update();
}

void VignetteOverlay::paintEvent(QPaintEvent *) {
    const qreal pulse = lowHpIntensity_ * (ui_theme::reduceMotion ? 0.55 : 0.55 + 0.45 * std::sin(phase_));
    const qreal strength = qMax(pulse * 0.65, hitFlash_ * 0.90);
    if (strength <= 0.01) return;

    QPainter p(this);
    const qreal w = width();
    const qreal h = height();
    const qreal edgeV = qMax(64.0, h * 0.16);
    const qreal edgeH = qMax(64.0, w * 0.12);
    const int peak = qRound(150 * strength);
    const int mid = qRound(48 * strength);

    auto drawEdge = [&](const QPointF &from, const QPointF &to, const QRectF &box) {
        QLinearGradient g(from, to);
        g.setColorAt(0.0, QColor(255, 45, 65, peak));
        g.setColorAt(0.42, QColor(255, 45, 65, mid));
        g.setColorAt(1.0, QColor(255, 45, 65, 0));
        p.fillRect(box, g);
    };
    drawEdge(QPointF(0, 0), QPointF(0, edgeV), QRectF(0, 0, w, edgeV));
    drawEdge(QPointF(0, h), QPointF(0, h - edgeV), QRectF(0, h - edgeV, w, edgeV));
    drawEdge(QPointF(0, 0), QPointF(edgeH, 0), QRectF(0, 0, edgeH, h));
    drawEdge(QPointF(w, 0), QPointF(w - edgeH, 0), QRectF(w - edgeH, 0, edgeH, h));

    p.setPen(QPen(QColor(255, 60, 80, qRound(175 * strength)), 2.5));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(rect()).adjusted(1.25, 1.25, -1.25, -1.25));
}

// ---------------- ModuleStrip (Embedded 11 Micro-Capsules, 2 Rows) ----------------

ModuleStrip::ModuleStrip(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    blinkTimer_ = new QTimer(this);
    blinkTimer_->setInterval(450);
    connect(blinkTimer_, &QTimer::timeout, this, [this] {
        bool hasFault = false;
        for (int s : states_) if (s == 0) hasFault = true;
        if (!hasFault) return;
        blinkOn_ = ui_theme::reduceMotion || !blinkOn_;
        update();
    });
    blinkTimer_->start();
}

void ModuleStrip::setStates(const std::array<int, 11> &states) {
    if (states_ == states) return;
    states_ = states;
    update();
}

int ModuleStrip::rowCount() const {
    return std::count(states_.begin(), states_.end(), 0) > 4 ? 2 : 1;
}

void ModuleStrip::paintEvent(QPaintEvent *) {
    static const char *labels[11] = {"电源", "主控", "电容", "图传", "装甲", "RFID",
                                     "灯带", "小发", "大发", "UWB", "42mm"};
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const int rows = rowCount();
    const qreal colGap = qMax(3.0, 4.0 * scale_);
    const qreal rowGap = colGap;
    const qreal rowH = (height() - rowGap * (rows - 1) - 1.0) / rows;

    QFont f = p.font();
    f.setPixelSize(qMax(10, qRound(12.0 * scale_)));
    f.setBold(true);
    p.setFont(f);

    QVector<int> faults;
    int normal = 0, unknown = 0;
    for (int i = 0; i < static_cast<int>(states_.size()); ++i) {
        const int st = states_[static_cast<size_t>(i)];
        if (st == 0) faults.append(i);
        else if (st == 1) ++normal;
        else ++unknown;
    }

    QString summary;
    if (normal > 0 && unknown > 0) summary = QStringLiteral("%1 正常 · %2 无数据").arg(normal).arg(unknown);
    else if (normal > 0) summary = faults.isEmpty() ? QStringLiteral("自检正常") : QStringLiteral("其余 %1 项正常").arg(normal);
    else if (unknown > 0) summary = faults.isEmpty() ? QStringLiteral("自检 --") : QStringLiteral("%1 项无数据").arg(unknown);

    const auto drawFault = [&](const QRectF &cell, const QString &text) {
        ui_theme::drawGlassPill(p, cell, 4.5, QColor(255, 138, 31, blinkOn_ ? 120 : 55), QColor(255, 160, 70, 240), true);
        const qreal icon = p.fontMetrics().ascent() * 0.85;
        const qreal content = icon + 3.0 + p.fontMetrics().horizontalAdvance(text);
        const qreal x = cell.center().x() - content * 0.5;
        drawWarnIcon(p, QRectF(x, cell.center().y() - icon * 0.5, icon, icon), QColor("#ffd0a0"));
        p.setPen(QColor(255, 246, 236));
        p.drawText(QRectF(x + icon + 3.0, cell.top(), cell.right() - x - icon - 3.0, cell.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
    };
    const auto drawRow = [&](int start, int count, bool withSummary, qreal y) {
        constexpr qreal summaryWeight = 1.8;
        const int cells = count + (withSummary ? 1 : 0);
        if (cells == 0) return;
        const qreal unit = (width() - colGap * (cells - 1)) / (count + (withSummary ? summaryWeight : 0.0));
        qreal x = 0.0;
        for (int i = start; i < start + count; ++i) {
            drawFault(QRectF(x, y, unit, rowH), QString::fromUtf8(labels[faults[i]]));
            x += unit + colGap;
        }
        if (!withSummary) return;
        const bool ok = unknown == 0;
        const QRectF cell(x, y, width() - x, rowH);
        ui_theme::drawGlassPill(p, cell, 4.5,
                                ok ? QColor(92, 230, 160, 44) : QColor(255, 255, 255, 22),
                                ok ? QColor(92, 230, 160, 138) : QColor(185, 214, 242, 68), true);
        p.setPen(ok ? QColor(168, 248, 206, 230) : QColor(178, 196, 214, 220));
        p.drawText(cell, Qt::AlignCenter, summary);
    };
    const int firstRow = rows == 1 ? faults.size() : (faults.size() + 1) / 2;
    drawRow(0, firstRow, rows == 1 && !summary.isEmpty(), 0.5);
    if (rows == 2) drawRow(firstRow, faults.size() - firstRow, !summary.isEmpty(), 0.5 + rowH + rowGap);
}

// ---------------- DeathOverlay (Translucent Liquid Glass Card) ----------------

DeathOverlay::DeathOverlay(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    animTimer_ = new QTimer(this);
    animTimer_->setInterval(50);
    connect(animTimer_, &QTimer::timeout, this, [this] {
        if (ui_theme::reduceMotion) return;
        pulsePhase_ += 0.14;
        if (pulsePhase_ > 6.2831853) pulsePhase_ -= 6.2831853;
        update();
    });
    hide();
}

void DeathOverlay::setState(const State &state) {
    if (state_ == state) return;
    state_ = state;
    setVisible(state_.active);
    if (state_.active) {
        if (!ui_theme::reduceMotion && !animTimer_->isActive()) animTimer_->start();
        if (ui_theme::reduceMotion) animTimer_->stop();
        raise();
    } else {
        animTimer_->stop();
    }
    update();
}

void DeathOverlay::paintEvent(QPaintEvent *) {
    if (!state_.active || width() <= 0 || height() <= 0) return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF box = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
    const qreal radius = qMax(14.0, 18.0 * scale_);
    QPainterPath path;
    path.addRoundedRect(box, radius, radius);

    QImage backdrop;
    QSizeF targetSize;
    QPointF originInVideo;
    ui_theme::resolveWidgetBackdrop(
        this,
        backdropSource_,
        backdropSource_ ? backdropSource_->blurredBackdrop() : QImage(),
        nullptr,
        QImage(),
        backdrop, targetSize, originInVideo);
    ui_theme::drawLiquidGlass(p, path, box, backdrop, targetSize, originInVideo, ui_theme::kRed, 128);

    // Subtle animated crimson pulse rim
    const qreal pulse = ui_theme::reduceMotion ? 0.75 : 0.55 + 0.45 * std::sin(pulsePhase_);
    QColor rim = ui_theme::kRed;
    rim.setAlpha(qRound(115 + 75 * pulse));
    p.setPen(QPen(rim, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);

    const qreal padX = qMax(16.0, 22.0 * scale_);
    const qreal padY = qMax(12.0, 16.0 * scale_);
    const qreal innerW = box.width() - padX * 2.0;

    // Header badge + Status title
    QFont badgeFont = p.font();
    badgeFont.setPixelSize(qMax(12, qRound(13.0 * scale_)));
    badgeFont.setBold(true);
    p.setFont(badgeFont);

    const QString badgeText = state_.isPendingRespawn ? QStringLiteral("等待复活") : QStringLiteral("本机已阵亡");
    const qreal badgeW = qMax(88.0, 96.0 * scale_);
    const qreal badgeH = qMax(24.0, 26.0 * scale_);
    const QRectF badgeRect(box.left() + padX, box.top() + padY, badgeW, badgeH);
    ui_theme::drawGlassPill(p, badgeRect, 8.0, QColor(255, 70, 85, 86), QColor(255, 110, 125, 190), true);
    p.setPen(QColor("#ffe5e8"));
    p.drawText(badgeRect, Qt::AlignCenter, badgeText);

    QFont titleFont = p.font();
    titleFont.setPixelSize(qMax(16, qRound(20.0 * scale_)));
    titleFont.setBold(true);
    p.setFont(titleFont);
    p.setPen(ui_theme::kTextPrimary);
    const QRectF killerRect(badgeRect.right() + 12.0 * scale_, box.top() + padY - 1.0,
                            innerW - badgeW - 12.0 * scale_, badgeH + 2.0);
    const QString killerLabel = state_.killerText.isEmpty()
        ? QStringLiteral("击毁来源：待裁判统计")
        : QStringLiteral("被 %1 击毁").arg(state_.killerText);
    p.drawText(killerRect, Qt::AlignLeft | Qt::AlignVCenter, killerLabel);

    // Damage breakdown line
    QFont subFont = p.font();
    subFont.setPixelSize(qMax(12, qRound(13.0 * scale_)));
    subFont.setBold(false);
    p.setFont(subFont);
    p.setPen(ui_theme::kTextSecondary);
    auto fmtDmg = [](int v) { return v >= 0 ? QString::number(v) : QStringLiteral("--"); };
    const QString dmgLine = QStringLiteral("战损统计：总伤 %1  ·  小弹丸 %2  ·  大弹丸 %3  ·  判罚 %4")
        .arg(fmtDmg(state_.totalDamage), fmtDmg(state_.smallDamage),
             fmtDmg(state_.largeDamage), fmtDmg(state_.penaltyDamage));
    const qreal dmgY = badgeRect.bottom() + 12.0 * scale_;
    const qreal dmgH = qMax(20.0, 22.0 * scale_);
    p.drawText(QRectF(box.left() + padX, dmgY, innerW, dmgH), Qt::AlignLeft | Qt::AlignVCenter, dmgLine);

    // Respawn progress row
    const qreal barLabelY = dmgY + dmgH + 10.0 * scale_;
    const qreal barLabelH = qMax(18.0, 20.0 * scale_);
    subFont.setBold(true);
    p.setFont(subFont);
    const bool hasProgress = state_.totalProgress > 0 && state_.currentProgress >= 0;
    const qreal ratio = hasProgress ? qBound(0.0, static_cast<qreal>(state_.currentProgress) / state_.totalProgress, 1.0) : 0.0;
    const QString progLeft = state_.isPendingRespawn ? QStringLiteral("复活读条进度") : QStringLiteral("复活状态");
    const QString progRight = hasProgress
        ? QStringLiteral("%1 / %2 (%3%)").arg(state_.currentProgress).arg(state_.totalProgress).arg(qRound(ratio * 100.0))
        : QStringLiteral("--");
    p.setPen(ui_theme::kTextSecondary);
    p.drawText(QRectF(box.left() + padX, barLabelY, innerW * 0.55, barLabelH), Qt::AlignLeft | Qt::AlignVCenter, progLeft);
    p.setPen(hasProgress && ratio >= 0.99 ? ui_theme::kGreen : ui_theme::kGoldLight);
    p.drawText(QRectF(box.left() + padX + innerW * 0.45, barLabelY, innerW * 0.55, barLabelH), Qt::AlignRight | Qt::AlignVCenter, progRight);

    const qreal barY = barLabelY + barLabelH + 6.0 * scale_;
    const qreal barH = qMax(10.0, 12.0 * scale_);
    const QRectF trackRect(box.left() + padX, barY, innerW, barH);
    ui_theme::drawGlassPill(p, trackRect, barH * 0.5, QColor(14, 24, 36, 170), QColor(180, 212, 245, 72), false);
    if (ratio > 0.0) {
        const qreal fillW = qMax(barH, innerW * ratio);
        const QRectF fillRect(trackRect.left(), trackRect.top(), qMin(innerW, fillW), barH);
        QPainterPath fillPath;
        fillPath.addRoundedRect(fillRect, barH * 0.5, barH * 0.5);
        QLinearGradient grad(fillRect.topLeft(), fillRect.topRight());
        grad.setColorAt(0.0, ui_theme::kGold);
        grad.setColorAt(1.0, ui_theme::kGreen);
        p.fillPath(fillPath, grad);
    }

    // Bottom prompt pill
    const qreal pillH = qMax(28.0, 32.0 * scale_);
    const QRectF pillRect(box.left() + padX, box.bottom() - padY - pillH, innerW, pillH);
    QString actionText;
    QColor pillBg, pillBorder, pillTxt;
    if (state_.canFreeRespawn) {
        actionText = QStringLiteral("✓ 可免费复活 · 等待系统放行");
        pillBg = QColor(92, 230, 160, 48);
        pillBorder = QColor(92, 230, 160, 165);
        pillTxt = QColor("#c6ffe1");
    } else if (state_.canPayRespawn) {
        const QString goldStr = state_.payGold >= 0 ? QString::number(state_.payGold) : QStringLiteral("--");
        actionText = QStringLiteral("按 [O] 立即买活 · 消耗 %1 金币").arg(goldStr);
        pillBg = QColor(232, 160, 62, 62);
        pillBorder = QColor(255, 201, 113, 210);
        pillTxt = ui_theme::kGoldLight;
    } else {
        const QString goldStr = state_.payGold >= 0 ? QStringLiteral("买活需 %1 金币 · 暂不可买活").arg(state_.payGold)
                                                    : QStringLiteral("买活状态待更新 · 暂不可买活");
        actionText = goldStr;
        pillBg = QColor(255, 255, 255, 24);
        pillBorder = QColor(180, 208, 236, 75);
        pillTxt = ui_theme::kTextSecondary;
    }
    ui_theme::drawGlassPill(p, pillRect, 9.0, pillBg, pillBorder, true);
    QFont pillFont = p.font();
    pillFont.setPixelSize(qMax(13, qRound(14.0 * scale_)));
    pillFont.setBold(true);
    p.setFont(pillFont);
    p.setPen(pillTxt);
    p.drawText(pillRect, Qt::AlignCenter, actionText);
}

// ---------------- EventAlertOverlay (Top-Center Banner) ----------------

EventAlertOverlay::EventAlertOverlay(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    fadeTimer_ = new QTimer(this);
    fadeTimer_->setInterval(50);
    connect(fadeTimer_, &QTimer::timeout, this, [this] {
        const qint64 now = monotonicMs();
        bool fading = false;
        for (int i = alerts_.size() - 1; i >= 0; --i) {
            if (now >= alerts_[i].expiresAt) {
                const AlertItem expired = alerts_.takeAt(i);
                if (dismissed_) dismissed_(expired.timeStr, expired.message, expired.accent);
            } else if (alerts_[i].expiresAt - now < 650) {
                fading = true;
            }
        }
        if (alerts_.isEmpty()) {
            fadeTimer_->stop();
            hide();
            return;
        }
        fadeTimer_->setInterval(fading ? 50 : 200);
        update();
    });
    hide();
}

void EventAlertOverlay::pushAlert(const QString &tag, const QString &message, const QColor &accent, int durationMs) {
    if (message.trimmed().isEmpty()) return;
    const qint64 now = monotonicMs();
    const QString sig = tag + QLatin1Char('|') + message;
    if (sig == lastSignature_ && now - lastPushMs_ < 1200) return;
    lastSignature_ = sig;
    lastPushMs_ = now;

    AlertItem item;
    item.timeStr = QDateTime::currentDateTime().toString("HH:mm:ss");
    item.tag = tag;
    item.message = message;
    item.accent = accent;
    item.durationMs = qMax(1500, durationMs);
    item.expiresAt = now + item.durationMs;
    alerts_.prepend(item);
    while (alerts_.size() > 2) {
        const AlertItem displaced = alerts_.takeLast();
        if (dismissed_) dismissed_(displaced.timeStr, displaced.message, displaced.accent);
    }

    show();
    raise();
    if (!fadeTimer_->isActive()) fadeTimer_->start();
    update();
}

void EventAlertOverlay::clear() {
    alerts_.clear();
    lastSignature_.clear();
    lastPushMs_ = 0;
    fadeTimer_->stop();
    hide();
    update();
}

void EventAlertOverlay::paintEvent(QPaintEvent *) {
    if (alerts_.isEmpty() || width() <= 0 || height() <= 0) return;
    const qint64 now = monotonicMs();

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    QImage backdrop;
    QSizeF targetSize;
    QPointF originInVideo;
    ui_theme::resolveWidgetBackdrop(
        this,
        backdropSource_,
        backdropSource_ ? backdropSource_->blurredBackdrop() : QImage(),
        nullptr,
        QImage(),
        backdrop, targetSize, originInVideo);

    const qreal pillH = qMax(32.0, 36.0 * scale_);
    const qreal gap = qMax(5.0, 7.0 * scale_);

    for (int i = 0; i < alerts_.size(); ++i) {
        const auto &a = alerts_.at(i);
        const qint64 rem = a.expiresAt - now;
        if (rem <= 0) continue;
        const qreal opacity = rem < 650 ? qBound(0.0, rem / 650.0, 1.0) : 1.0;

        p.save();
        p.setOpacity(opacity);

        const QRectF rowBox(2.0, i * (pillH + gap) + 1.0, width() - 4.0, pillH);
        const qreal radius = pillH * 0.44;
        QPainterPath path;
        path.addRoundedRect(rowBox, radius, radius);
        ui_theme::drawLiquidGlass(p, path, rowBox, backdrop, targetSize, originInVideo, a.accent, 118);

        // Left category tag pill
        QFont tagFont = p.font();
        tagFont.setPixelSize(qMax(12, qRound(13.0 * scale_)));
        tagFont.setBold(true);
        p.setFont(tagFont);
        const QFontMetrics fmTag(tagFont);
        const qreal tagW = qMax(52.0, fmTag.horizontalAdvance(a.tag) + 18.0 * scale_);
        const QRectF tagRect(rowBox.left() + 8.0 * scale_, rowBox.top() + 5.0 * scale_,
                             tagW, rowBox.height() - 10.0 * scale_);
        QColor tagBg = a.accent;
        tagBg.setAlpha(72);
        QColor tagBorder = a.accent;
        tagBorder.setAlpha(200);
        ui_theme::drawGlassPill(p, tagRect, 7.0, tagBg, tagBorder, true);
        p.setPen(QColor("#f5f9ff"));
        p.drawText(tagRect, Qt::AlignCenter, a.tag);

        // Message body
        QFont msgFont = p.font();
        msgFont.setPixelSize(qMax(13, qRound(14.5 * scale_)));
        msgFont.setBold(true);
        p.setFont(msgFont);
        p.setPen(ui_theme::kTextPrimary);
        const QRectF msgRect(tagRect.right() + 12.0 * scale_, rowBox.top(),
                             rowBox.right() - tagRect.right() - 22.0 * scale_, rowBox.height());
        const QString elided = QFontMetrics(msgFont).elidedText(a.message, Qt::ElideRight, qRound(msgRect.width()));
        p.drawText(msgRect, Qt::AlignLeft | Qt::AlignVCenter, elided);

        p.restore();
    }
}
