#include "combat_view.h"
#include "ui_theme.h"
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QtMath>
#include <cmath>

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
