#pragma once

#include <QColor>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>
#include <QRectF>
#include <QWidget>
#include <QtMath>
#include <algorithm>
#include <vector>

namespace ui_theme {

// “减少动画”开关：开启后数值直接到位，不脉动、不后坐、不闪烁
inline bool reduceMotion = false;

// 悍匠（HanJiang）战术科技 × 液态玻璃色板
inline const QColor kBgDeep("#05090f");
inline const QColor kGlassDark(8, 14, 24, 148);
inline const QColor kGlassPanel(10, 17, 28, 200);
inline const QColor kGlassBorder(185, 212, 240, 68);
inline const QColor kGlassHighlight(255, 255, 255, 42);

inline const QColor kGold("#e8a33d");        // 悍匠锻造琥珀金（源自 Logo 主色）
inline const QColor kGoldLight("#ffc971");   // 高亮金
inline const QColor kWarn("#ff8a1f");         // 故障 / 危险橙，红蓝只表示阵营
inline const QColor kGoldDim(232, 163, 61, 110);

inline const QColor kRed("#ff4655");         // 现代电竞红
inline const QColor kBlue("#2ea8ff");        // 现代电竞蓝
inline const QColor kCyan("#3ce8ff");        // 战术青
inline const QColor kGreen("#5ce6a0");       // 状态正常绿

inline const QColor kTextPrimary("#f2f7fc");
inline const QColor kTextSecondary("#c6d5e3");
inline const QColor kTextMuted("#94a8bc");

// 45° 斜切角战术面板轮廓（右上与左下切角，呼应悍匠闪电斜线）
inline QPainterPath chamferedRect(const QRectF &r, qreal cut) {
    const qreal c = qBound(0.0, cut, qMin(r.width(), r.height()) * 0.35);
    QPainterPath path;
    path.moveTo(r.left(), r.top());
    path.lineTo(r.right() - c, r.top());
    path.lineTo(r.right(), r.top() + c);
    path.lineTo(r.right(), r.bottom());
    path.lineTo(r.left() + c, r.bottom());
    path.lineTo(r.left(), r.bottom() - c);
    path.closeSubpath();
    return path;
}

// 四角 L 型瞄准角标
inline void drawCornerBrackets(QPainter &p, const QRectF &r, qreal len, const QColor &color, qreal width = 1.5) {
    const qreal l = qBound(3.0, len, qMin(r.width(), r.height()) * 0.25);
    p.save();
    p.setPen(QPen(color, width, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.drawLine(QPointF(r.left(), r.top() + l), QPointF(r.left(), r.top()));
    p.drawLine(QPointF(r.left(), r.top()), QPointF(r.left() + l, r.top()));
    p.drawLine(QPointF(r.right() - l, r.bottom()), QPointF(r.right(), r.bottom()));
    p.drawLine(QPointF(r.right(), r.bottom()), QPointF(r.right(), r.bottom() - l));
    p.restore();
}

// 静态缓存 64x64 微磨砂颗粒纹理（消除渐变色带，增强实体玻璃磨砂感）
inline const QPixmap &frostNoiseTile() {
    static const QPixmap tile = []() {
        QImage img(64, 64, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        quint32 state = 0x9E3779B9u;
        for (int y = 0; y < 64; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < 64; ++x) {
                state = state * 1664525u + 1013904223u;
                const quint32 hi = (state >> 24) & 0xFFu;
                if (hi > 176u) {
                    const int a = 6 + static_cast<int>(hi & 3u);
                    line[x] = qRgba(a, a, a, a);
                } else if (hi < 64u) {
                    const int a = 6 + static_cast<int>(hi & 3u);
                    line[x] = qRgba(0, 0, 0, a);
                }
            }
        }
        return QPixmap::fromImage(img);
    }();
    return tile;
}

// O(1) 背景感知亮度采样（5 点平均），用于亮区自适应压暗护航
inline int sampleBackdropLuma(const QImage &backdrop, const QRectF &src) {
    if (backdrop.isNull() || src.width() < 1.0 || src.height() < 1.0) return 0;
    const int maxX = backdrop.width() - 1;
    const int maxY = backdrop.height() - 1;
    const QPointF pts[5] = {
        src.center(),
        QPointF(src.left() + src.width() * 0.25, src.top() + src.height() * 0.25),
        QPointF(src.left() + src.width() * 0.75, src.top() + src.height() * 0.25),
        QPointF(src.left() + src.width() * 0.25, src.top() + src.height() * 0.75),
        QPointF(src.left() + src.width() * 0.75, src.top() + src.height() * 0.75)
    };
    int sum = 0;
    for (const QPointF &pt : pts) {
        const int x = qBound(0, qRound(pt.x()), maxX);
        const int y = qBound(0, qRound(pt.y()), maxY);
        const QRgb c = backdrop.pixel(x, y);
        sum += (qRed(c) * 77 + qGreen(c) * 150 + qBlue(c) * 29) >> 8;
    }
    return sum / 5;
}

// 多趟可分离盒式模糊（高斯近似 + 色彩饱和微提亮，保持液态玻璃色彩通透鲜活）
inline QImage fastBlur(const QImage &input, int radius = 3, int passes = 2) {
    if (input.isNull() || radius <= 0 || passes <= 0) return input;
    QImage img = input.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width();
    const int h = img.height();
    if (w <= 2 || h <= 2) return img;
    QImage tmp(w, h, QImage::Format_ARGB32);
    const int div = radius * 2 + 1;

    for (int pass = 0; pass < passes; ++pass) {
        const bool finalPass = (pass == passes - 1);
        // 水平趟
        for (int y = 0; y < h; ++y) {
            const QRgb *src = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            QRgb *dst = reinterpret_cast<QRgb *>(tmp.scanLine(y));
            int r = 0, g = 0, b = 0;
            for (int i = -radius; i <= radius; ++i) {
                const QRgb c = src[qBound(0, i, w - 1)];
                r += qRed(c); g += qGreen(c); b += qBlue(c);
            }
            for (int x = 0; x < w; ++x) {
                dst[x] = qRgb(r / div, g / div, b / div);
                const QRgb outC = src[qBound(0, x - radius, w - 1)];
                const QRgb inC = src[qBound(0, x + radius + 1, w - 1)];
                r += qRed(inC) - qRed(outC);
                g += qGreen(inC) - qGreen(outC);
                b += qBlue(inC) - qBlue(outC);
            }
        }
        // 垂直趟改为行主序累加，避免按列扫描造成缓存失效
        std::vector<int> sumR(static_cast<size_t>(w), 0), sumG(static_cast<size_t>(w), 0), sumB(static_cast<size_t>(w), 0);
        for (int i = -radius; i <= radius; ++i) {
            const QRgb *src = reinterpret_cast<const QRgb *>(tmp.constScanLine(qBound(0, i, h - 1)));
            for (int x = 0; x < w; ++x) {
                sumR[static_cast<size_t>(x)] += qRed(src[x]);
                sumG[static_cast<size_t>(x)] += qGreen(src[x]);
                sumB[static_cast<size_t>(x)] += qBlue(src[x]);
            }
        }
        for (int y = 0; y < h; ++y) {
            QRgb *dst = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                int rr = sumR[static_cast<size_t>(x)] / div;
                int gg = sumG[static_cast<size_t>(x)] / div;
                int bb = sumB[static_cast<size_t>(x)] / div;
                if (finalPass) {
                    const int l = (rr * 77 + gg * 150 + bb * 29) >> 8;
                    rr = qBound(0, (l + ((rr - l) * 114) / 100) * 107 / 100, 255);
                    gg = qBound(0, (l + ((gg - l) * 114) / 100) * 107 / 100, 255);
                    bb = qBound(0, (l + ((bb - l) * 114) / 100) * 109 / 100, 255);
                }
                dst[x] = qRgb(rr, gg, bb);
            }
            const QRgb *outC = reinterpret_cast<const QRgb *>(tmp.constScanLine(qBound(0, y - radius, h - 1)));
            const QRgb *inC = reinterpret_cast<const QRgb *>(tmp.constScanLine(qBound(0, y + radius + 1, h - 1)));
            for (int x = 0; x < w; ++x) {
                sumR[static_cast<size_t>(x)] += qRed(inC[x]) - qRed(outC[x]);
                sumG[static_cast<size_t>(x)] += qGreen(inC[x]) - qGreen(outC[x]);
                sumB[static_cast<size_t>(x)] += qBlue(inC[x]) - qBlue(outC[x]);
            }
        }
    }
    return img;
}

// 为数据视图（F3）绘制深海暗夜环境光画布，使各面板产生自然的液态玻璃色彩透射
inline void paintAmbientCanvas(QPainter &p, const QRect &rect) {
    if (rect.isEmpty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    QLinearGradient base(rect.topLeft(), rect.bottomRight());
    base.setColorAt(0.0, QColor("#060b14"));
    base.setColorAt(0.55, QColor("#08101c"));
    base.setColorAt(1.0, QColor("#04080f"));
    p.fillRect(rect, base);

    const qreal w = rect.width();
    const qreal h = rect.height();
    const qreal span = qMax(w, h);

    // 左上：悍匠琥珀金主光斑
    QRadialGradient goldOrb(QPointF(w * 0.14, h * 0.12), span * 0.44);
    goldOrb.setColorAt(0.0, QColor(232, 163, 61, 86));
    goldOrb.setColorAt(0.45, QColor(232, 163, 61, 26));
    goldOrb.setColorAt(1.0, QColor(232, 163, 61, 0));
    p.fillRect(rect, goldOrb);

    // 右上：战术青蓝微光
    QRadialGradient blueOrb(QPointF(w * 0.86, h * 0.14), span * 0.42);
    blueOrb.setColorAt(0.0, QColor(46, 168, 255, 76));
    blueOrb.setColorAt(0.5, QColor(46, 168, 255, 22));
    blueOrb.setColorAt(1.0, QColor(46, 168, 255, 0));
    p.fillRect(rect, blueOrb);

    // 左下：战红/琥珀过渡微光
    QRadialGradient lowLeft(QPointF(w * 0.18, h * 0.86), span * 0.36);
    lowLeft.setColorAt(0.0, QColor(255, 78, 96, 48));
    lowLeft.setColorAt(0.55, QColor(232, 163, 61, 14));
    lowLeft.setColorAt(1.0, QColor(0, 0, 0, 0));
    p.fillRect(rect, lowLeft);

    // 右下：深靛青氛围光
    QRadialGradient lowRight(QPointF(w * 0.84, h * 0.85), span * 0.38);
    lowRight.setColorAt(0.0, QColor(60, 232, 255, 42));
    lowRight.setColorAt(1.0, QColor(60, 232, 255, 0));
    p.fillRect(rect, lowRight);

    p.restore();
}

// 生成数据视图 1/6 分辨率的模糊环境光底图（仅在窗口尺寸变化时重建）
inline QImage buildAmbientBackdrop(const QSize &size) {
    if (size.width() <= 0 || size.height() <= 0) return {};
    const int bw = qBound(160, size.width() / 6, 320);
    const int bh = qBound(90, size.height() / 6, 180);
    QImage sample(bw, bh, QImage::Format_ARGB32);
    QPainter sp(&sample);
    paintAmbientCanvas(sp, sample.rect());
    sp.end();
    return fastBlur(sample, 4, 2);
}

// 7 层光学级液态玻璃渲染器：凸透镜折射 + 边缘折光带 + 自适应透光膜 + 曲面高光 + 微磨砂纹理 + 柔光渗透 + 双层菲涅尔描边
inline void drawLiquidGlass(QPainter &p,
                            const QPainterPath &clip,
                            const QRectF &r,
                            const QImage &backdrop,
                            const QSizeF &viewportSize,
                            const QPointF &posInViewport,
                            const QColor &accent,
                            int darkAlpha = 112) {
    if (r.width() < 2.0 || r.height() < 2.0) return;
    p.save();
    p.setClipPath(clip);

    int luma = 0;

    // 1. 实时背景凸透镜折射采样 + 边缘 3.5px 曲面高光折光带
    if (!backdrop.isNull() && viewportSize.width() > 1.0 && viewportSize.height() > 1.0) {
        const qreal sx = backdrop.width() / viewportSize.width();
        const qreal sy = backdrop.height() / viewportSize.height();
        QRectF baseSrc((posInViewport.x() + r.left()) * sx,
                       (posInViewport.y() + r.top()) * sy,
                       r.width() * sx,
                       r.height() * sy);
        baseSrc = baseSrc.intersected(QRectF(0, 0, backdrop.width(), backdrop.height()));
        if (baseSrc.width() >= 1.0 && baseSrc.height() >= 1.0) {
            luma = sampleBackdropLuma(backdrop, baseSrc);
            QRectF innerSrc = baseSrc;
            innerSrc.adjust(innerSrc.width() * 0.024, innerSrc.height() * 0.024,
                            -innerSrc.width() * 0.024, -innerSrc.height() * 0.024);
            innerSrc = innerSrc.intersected(QRectF(0, 0, backdrop.width(), backdrop.height()));
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawImage(r, backdrop, innerSrc.width() >= 1.0 && innerSrc.height() >= 1.0 ? innerSrc : baseSrc);

            // 边缘外圈折射微亮带：模拟曲面厚玻璃边缘的聚光偏折
            const qreal rimThick = qBound(2.5, qMin(r.width(), r.height()) * 0.045, 4.5);
            const QRectF innerRect = r.adjusted(rimThick, rimThick, -rimThick, -rimThick);
            if (innerRect.width() > 4.0 && innerRect.height() > 4.0) {
                QPainterPath innerHole;
                innerHole.addRoundedRect(innerRect, qMax(2.0, rimThick * 1.4), qMax(2.0, rimThick * 1.4));
                QPainterPath rimBand = clip;
                rimBand.addPath(innerHole);
                rimBand.setFillRule(Qt::OddEvenFill);
                p.save();
                p.setClipPath(rimBand, Qt::IntersectClip);
                p.fillRect(r, QColor(235, 246, 255, 22));
                p.restore();
            }
        }
    }

    // 2. 自适应亮度透光深色染色膜（兼顾高通透感与强光底图下的文字高对比度）
    const int lumaBoost = luma > 80 ? qMin(96, (luma - 80) * 96 / 100) : 0;
    const int baseA = qBound(54, darkAlpha + lumaBoost, 205);
    QLinearGradient tint(r.topLeft(), r.bottomLeft());
    tint.setColorAt(0.0, QColor(18, 28, 44, qMax(46, baseA - 18)));
    tint.setColorAt(0.50, QColor(10, 18, 30, baseA));
    tint.setColorAt(1.0, QColor(6, 12, 22, qMin(220, baseA + 20)));
    p.fillRect(r, tint);

    // 3. 顶部液态曲面镜面高光 + 底部微妙内反射光斑
    const qreal sheenH = r.height() * 0.44;
    QLinearGradient sheen(r.topLeft(), QPointF(r.left() + r.width() * 0.12, r.top() + sheenH));
    sheen.setColorAt(0.0, QColor(255, 255, 255, 56));
    sheen.setColorAt(0.36, QColor(225, 242, 255, 18));
    sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
    p.fillRect(QRectF(r.left(), r.top(), r.width(), sheenH), sheen);

    const qreal bounceH = r.height() * 0.24;
    QColor bounceColor = accent.isValid() ? accent : kGoldLight;
    QLinearGradient bounce(QPointF(r.left(), r.bottom() - bounceH), r.bottomLeft());
    bounceColor.setAlpha(0);
    bounce.setColorAt(0.0, bounceColor);
    bounceColor.setAlpha(28);
    bounce.setColorAt(1.0, bounceColor);
    p.fillRect(QRectF(r.left(), r.bottom() - bounceH, r.width(), bounceH), bounce);

    // 4. 微磨砂颗粒纹理（消除渐变带、增添玻璃实体质感）
    p.drawTiledPixmap(r, frostNoiseTile());

    // 5. 阵营 / 悍匠金环境柔光渗透
    if (accent.isValid()) {
        QLinearGradient glow(r.topLeft(), QPointF(r.left(), r.top() + r.height() * 0.46));
        QColor c0 = accent; c0.setAlpha(38);
        QColor c1 = accent; c1.setAlpha(0);
        glow.setColorAt(0.0, c0);
        glow.setColorAt(1.0, c1);
        p.fillRect(QRectF(r.left(), r.top(), r.width(), r.height() * 0.46), glow);
    }

    // 6. 内层顶部冰透高光丝带与内凹细描边（塑造厚玻璃体倒角）
    QLinearGradient topCatch(r.topLeft(), r.topRight());
    topCatch.setColorAt(0.0, QColor(255, 255, 255, 16));
    topCatch.setColorAt(0.18, QColor(255, 255, 255, 155));
    topCatch.setColorAt(0.50, QColor(255, 255, 255, 185));
    topCatch.setColorAt(0.82, QColor(255, 255, 255, 140));
    topCatch.setColorAt(1.0, QColor(255, 255, 255, 16));
    p.setPen(QPen(QBrush(topCatch), 1.0));
    p.drawLine(QPointF(r.left() + 6.0, r.top() + 1.0), QPointF(r.right() - 6.0, r.top() + 1.0));

    p.strokePath(clip, QPen(QColor(255, 255, 255, 32), 2.2));
    p.restore();

    // 7. 外层双色菲涅尔镜面描边（左上明亮冷白 -> 中段通透冰蓝 -> 右下阵营/金反光）
    QLinearGradient rim(r.topLeft(), r.bottomRight());
    QColor bright(255, 255, 255, 178);
    QColor ice(200, 228, 255, 78);
    QColor mid(175, 205, 235, 44);
    QColor end = accent.isValid() ? accent : kGoldLight;
    end.setAlpha(142);
    rim.setColorAt(0.0, bright);
    rim.setColorAt(0.30, ice);
    rim.setColorAt(0.68, mid);
    rim.setColorAt(1.0, end);
    p.strokePath(clip, QPen(QBrush(rim), 1.25));
}

// 小尺寸玻璃胶囊渲染器（模块自检胶囊、微型状态标签）
inline void drawGlassPill(QPainter &p,
                          const QRectF &r,
                          qreal radius,
                          const QColor &bg,
                          const QColor &border,
                          bool gloss = true) {
    if (r.width() < 2.0 || r.height() < 2.0) return;
    p.save();
    QPainterPath pill;
    const qreal rad = qMin(radius, qMin(r.width(), r.height()) * 0.5);
    pill.addRoundedRect(r, rad, rad);
    p.setClipPath(pill);
    p.fillPath(pill, bg);
    if (gloss) {
        QLinearGradient sheen(r.topLeft(), QPointF(r.left(), r.top() + r.height() * 0.52));
        sheen.setColorAt(0.0, QColor(255, 255, 255, 42));
        sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.fillRect(QRectF(r.left(), r.top(), r.width(), r.height() * 0.52), sheen);
    }
    p.restore();

    QLinearGradient rim(r.topLeft(), r.bottomRight());
    QColor topC = border.lighter(135);
    topC.setAlpha(qMin(255, border.alpha() + 35));
    rim.setColorAt(0.0, topC);
    rim.setColorAt(1.0, border);
    p.strokePath(pill, QPen(QBrush(rim), 1.0));
}

// 解析当前控件在主底图（图传）或回退底图（数据视图环境光画布）中的精确坐标与尺寸
inline void resolveWidgetBackdrop(const QWidget *widget,
                                  const QWidget *primaryHost,
                                  const QImage &primaryBackdrop,
                                  const QWidget *fallbackHost,
                                  const QImage &fallbackBackdrop,
                                  QImage &outBackdrop,
                                  QSizeF &outSize,
                                  QPointF &outPos) {
    auto tryHost = [&](const QWidget *host, const QImage &img) -> bool {
        if (!widget || !host || !host->isVisible() || img.isNull() ||
            host->width() <= 1 || host->height() <= 1)
            return false;
        const QWidget *win = widget->window();
        if (!win || win != host->window()) return false;
        outBackdrop = img;
        outSize = QSizeF(host->size());
        outPos = QPointF(widget->mapTo(win, QPoint(0, 0)) - host->mapTo(win, QPoint(0, 0)));
        return true;
    };
    if (tryHost(primaryHost, primaryBackdrop)) return;
    if (tryHost(fallbackHost, fallbackBackdrop)) return;
    outBackdrop = QImage();
    outSize = QSizeF();
    outPos = QPointF();
}

} // namespace ui_theme
