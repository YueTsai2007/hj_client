#pragma once
#include <QColor>
#include <QFrame>
#include <QImage>
#include <QPixmap>
#include <QWidget>

class QResizeEvent;
class QTimer;

namespace brand {
inline const char *kGold = "#e8a33d";
inline const char *kGoldLight = "#ffc971";
// 战队 Logo（透明 PNG，橙金色），按设备像素比缩放
QPixmap logo(int size, qreal devicePixelRatio = 1.0);
}

// 数据视图（F3）环境光背景画布：绘制深海琥珀金/战术青渐变，并缓存 1/6 模糊底图供面板折射
class GlassCanvas : public QWidget {
public:
    explicit GlassCanvas(QWidget *parent = nullptr);
    const QImage &blurredBackdrop() const { return blurredBackdrop_; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QImage blurredBackdrop_;
};

// 战队徽标：金色光晕 + 动态旋转齿轮虚线环 + 玻璃球面高光 + 悍匠 Logo
class LogoBadge : public QWidget {
public:
    explicit LogoBadge(int size = 72, QWidget *parent = nullptr);
    void setBadgeSize(int size);
    void setAnimated(bool on);
    QSize sizeHint() const override { return {size_, size_}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    int size_;
    qreal angle_ = 0.0;
    QTimer *spinTimer_ = nullptr;
};

// 液态玻璃圆角面板：实时环境光折射 + 曲面高光 + 双层菲涅尔描边 + 顶部流光强调线
class GoldFrame : public QFrame {
public:
    explicit GoldFrame(QWidget *parent = nullptr);
    void setAccent(const QColor &color);   // 顶部强调线颜色（阵营色或悍匠金）
    void setWatermark(bool on) { watermark_ = on; update(); }
    void setGlassBackdrop(const GlassCanvas *canvas) { canvas_ = canvas; update(); }
    void setGlassRadius(qreal radius) { radius_ = qMax(4.0, radius); update(); }
    void setGlassAlpha(int alpha) { alpha_ = qBound(40, alpha, 225); update(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QColor accent_ = QColor(brand::kGold);
    bool watermark_ = false;
    qreal radius_ = 12.0;
    int alpha_ = 114;
    const GlassCanvas *canvas_ = nullptr;
};
