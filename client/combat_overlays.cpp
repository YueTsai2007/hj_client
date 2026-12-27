#include "combat_view.h"
#include "ui_theme.h"
#include "video_view.h"
#include "window_helpers.h"
#include <QDateTime>
#include <algorithm>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QtMath>
#include <cmath>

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
    } else if (state_.isPendingRespawn && state_.canPayRespawn && state_.payGold >= 0) {
        actionText = QStringLiteral("按 [O] 打开买活面板 · %1 金币").arg(state_.payGold);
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
