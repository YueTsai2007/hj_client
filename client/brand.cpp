#include "brand.h"
#include "ui_theme.h"
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QTimer>

namespace brand {
QPixmap logo(int size, qreal dpr) {
    static const QPixmap source(QStringLiteral(":/images/logo.png"));
    if (size <= 0 || source.isNull()) return {};
    const qint64 key = (static_cast<qint64>(size) << 16) ^ qRound(dpr * 100.0);
    static QHash<qint64, QPixmap> cache;
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) return *it;
    QPixmap scaled = source.scaled(QSize(size, size) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    scaled.setDevicePixelRatio(dpr);
    return cache.insert(key, scaled).value();
}
}

GlassCanvas::GlassCanvas(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent, true);
}

void GlassCanvas::paintEvent(QPaintEvent *) {
    QPainter p(this);
    ui_theme::paintAmbientCanvas(p, rect());
}

void GlassCanvas::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    blurredBackdrop_ = ui_theme::buildAmbientBackdrop(size());
}

LogoBadge::LogoBadge(int size, QWidget *parent) : QWidget(parent), size_(size) {
    setFixedSize(size, size);
    setAttribute(Qt::WA_TranslucentBackground, true);
    spinTimer_ = new QTimer(this);
    spinTimer_->setInterval(50);
    connect(spinTimer_, &QTimer::timeout, this, [this] {
        if (!isVisible() || ui_theme::reduceMotion) return;
        angle_ += 0.6;
        if (angle_ >= 360.0) angle_ -= 360.0;
        update();
    });
    spinTimer_->start();
}

void LogoBadge::setBadgeSize(int size) {
    const int clamped = qMax(24, size);
    if (size_ == clamped) return;
    size_ = clamped;
    setFixedSize(size_, size_);
    update();
}

void LogoBadge::setAnimated(bool on) {
    if (!spinTimer_) return;
    if (on) spinTimer_->start();
    else spinTimer_->stop();
}

void LogoBadge::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
    const QPointF c = r.center();
    const qreal radius = qMin(r.width(), r.height()) / 2.0;

    // 锻造琥珀金光晕底盘
    QRadialGradient glow(c, radius);
    glow.setColorAt(0.0, QColor(232, 163, 61, 115));
    glow.setColorAt(0.68, QColor(24, 17, 8, 200));
    glow.setColorAt(1.0, QColor(7, 11, 18, 225));
    p.setPen(Qt::NoPen);
    p.setBrush(glow);
    p.drawEllipse(c, radius - 3.0, radius - 3.0);

    // 内圈冰透细线
    p.setPen(QPen(QColor(255, 220, 155, 165), 1.1));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, radius - 4.0, radius - 4.0);

    // 动态旋转齿轮虚线环
    p.save();
    p.translate(c);
    p.rotate(angle_);
    QPen dash(QColor(255, 201, 113, 215), qMax(1.6, radius * 0.08), Qt::CustomDashLine);
    dash.setDashPattern({2.2, 2.8});
    dash.setCapStyle(Qt::FlatCap);
    p.setPen(dash);
    const qreal rr = radius - 1.2;
    p.drawEllipse(QRectF(-rr, -rr, rr * 2.0, rr * 2.0));
    p.restore();

    // 悍匠 Logo
    const int inner = qMax(12, qRound(radius * 1.32));
    const QPixmap pm = brand::logo(inner, devicePixelRatioF());
    p.drawPixmap(QPointF(c.x() - inner / 2.0, c.y() - inner / 2.0), pm);

    // 徽标顶部玻璃球面反光弧
    QRadialGradient glassDome(QPointF(c.x() - radius * 0.25, c.y() - radius * 0.35), radius * 0.95);
    glassDome.setColorAt(0.0, QColor(255, 255, 255, 58));
    glassDome.setColorAt(0.45, QColor(255, 255, 255, 12));
    glassDome.setColorAt(1.0, QColor(255, 255, 255, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(glassDome);
    p.drawEllipse(c, radius - 4.0, radius - 4.0);
}

GoldFrame::GoldFrame(QWidget *parent) : QFrame(parent) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
}

void GoldFrame::setAccent(const QColor &color) {
    accent_ = color;
    update();
}

void GoldFrame::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    QPainterPath path;
    path.addRoundedRect(r, radius_, radius_);

    const GlassCanvas *canvas = canvas_;
    if (!canvas) {
        for (const QWidget *w = parentWidget(); w; w = w->parentWidget()) {
            if (const auto *found = dynamic_cast<const GlassCanvas *>(w)) {
                canvas = found;
                break;
            }
        }
    }

    QImage backdrop;
    QSizeF vpSize;
    QPointF posInVp;
    ui_theme::resolveWidgetBackdrop(
        this,
        canvas,
        canvas ? canvas->blurredBackdrop() : QImage(),
        nullptr,
        QImage(),
        backdrop, vpSize, posInVp);

    const QColor accent = accent_.isValid() ? accent_ : QColor(brand::kGold);
    ui_theme::drawLiquidGlass(p, path, r, backdrop, vpSize, posInVp, accent, alpha_);

    // 淡色悍匠 Logo 水印（右下）
    if (watermark_) {
        p.save();
        p.setClipPath(path);
        const int size = qMin(width(), height()) * 3 / 4;
        p.setOpacity(0.055);
        p.drawPixmap(QPointF(width() - size - 6, height() - size - 6), brand::logo(size, devicePixelRatioF()));
        p.restore();
    }

    // 顶部流光强调线（阵营色/悍匠金，两端渐隐）
    QLinearGradient top(r.left() + 10.0, 0, r.right() - 10.0, 0);
    QColor a = accent; a.setAlpha(0);
    QColor b = accent; b.setAlpha(200);
    top.setColorAt(0.0, a);
    top.setColorAt(0.18, b);
    top.setColorAt(0.82, b);
    top.setColorAt(1.0, a);
    p.setPen(QPen(QBrush(top), 1.6));
    p.drawLine(QPointF(r.left() + radius_ + 4.0, r.top() + 1.5),
               QPointF(r.right() - radius_ - 4.0, r.top() + 1.5));
}
