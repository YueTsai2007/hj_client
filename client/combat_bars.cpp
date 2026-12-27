#include "combat_view.h"
#include "ui_theme.h"
#include "brand.h"
#include "video_view.h"
#include <QVariantAnimation>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QtMath>
#include <cmath>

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
