#include "combat_view.h"
#include "ui_theme.h"
#include "brand.h"
#include "video_view.h"
#include <QResizeEvent>
#include <QStackedWidget>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QtMath>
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
