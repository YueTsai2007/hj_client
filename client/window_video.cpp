#include "window.h"
#include "window_helpers.h"
#include "combat_view.h"
#include "video_view.h"
#include <QMetaObject>
#include <QThread>
#include <QStackedWidget>
#include <QTimer>

void Window::startVideo(quint16 videoPort) {
    Window *self = this;
    std::string error;
    rm2027::VideoReceiverOptions videoOptions;
    videoOptions.port = videoPort;
    video_ = std::make_unique<rm2027::VideoReceiver>(videoOptions);
    video_->setFrameHandler([self](const rm2027::VideoFrame &) {
        if (!self->isAlive()) return;
        if (!self->videoPending_.exchange(true, std::memory_order_acq_rel)) {
            QMetaObject::invokeMethod(self, [self] {
                if (!self->isAlive()) return;
                self->videoPending_.store(false, std::memory_order_release);
                self->updateVideo();
            }, Qt::QueuedConnection);
        }
    });
    if (!video_->start(&error)) {
        videoStatus_->setText(QStringLiteral("启动失败：") + QString::fromStdString(error));
        videoLink_->setText(QStringLiteral("图传 · 启动失败"));
        videoView_->setPlaceholder(QStringLiteral("图传启动失败"));
        if (combatVideo_) combatVideo_->setPlaceholder(QStringLiteral("图传启动失败"));
    }
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &Window::updateVideo);
    timer_->start(250);
}

void Window::updateVideo() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!video_ || !video_->running()) {
        if (frameAge_.isValid() || !latestVideoFrame_.isNull()) {
            frameAge_.invalidate();
            latestVideoFrame_ = {};
            videoView_->setPlaceholder(QStringLiteral("图传接收已停止"));
            if (combatVideo_) combatVideo_->setPlaceholder(QStringLiteral("图传接收已停止"));
            videoLink_->setText(QStringLiteral("图传 · 已停止"));
            videoStatus_->setText(QStringLiteral("图传接收器未运行"));
            syncOverlayVisibility();
        }
        return;
    }
    rm2027::VideoFrame info;
    if (video_->getLatestFrame(&videoSequence_, &frame_, &info) && info.width > 0 && info.height > 0 &&
        info.stride >= static_cast<qint64>(info.width) * 3 &&
        frame_.size() >= static_cast<size_t>(info.stride) * info.height) {
        const QImage raw(frame_.data(), info.width, info.height, info.stride, QImage::Format_BGR888);
        const QImage owned = raw.convertToFormat(QImage::Format_RGB32);
        if (!owned.isNull()) {
            const bool hadFrame = frameAge_.isValid();
            latestVideoFrame_ = owned;
            const bool combatActive = !mainStack_ || mainStack_->currentWidget() == combat_;
            if (combatVideo_ && combatActive) combatVideo_->setFrame(owned);
            if (videoView_ && !combatActive) videoView_->setFrame(owned);
            frameAge_.restart();
            gotVideo_ = true;
            if (!hadFrame) syncOverlayVisibility();
            const auto vs = video_->stats();
            const double fps = vs.decodeFps > 0.5 ? vs.decodeFps
                : (combatVideo_ && combatVideo_->videoFps() > 0.5 ? combatVideo_->videoFps() : videoView_->videoFps());
            if (vs.waitingKeyframe) {
                videoLink_->setText(QStringLiteral("图传 · 重同步"));
                videoStatus_->setText(QStringLiteral("等待关键帧 · %1 × %2").arg(info.width).arg(info.height));
            } else {
                videoLink_->setText(QStringLiteral("图传 · 正常"));
                QString st = QStringLiteral("接收中 · %1 × %2").arg(info.width).arg(info.height);
                if (fps > 0.5) st += QStringLiteral(" · %1 FPS").arg(qRound(fps));
                if (vs.rxMbps >= 0.05) st += QStringLiteral(" · %1 Mbps").arg(vs.rxMbps, 0, 'f', 1);
                videoStatus_->setText(st);
            }
            return;
        }
    }
    const auto vs = video_->stats();
    if (frameAge_.isValid() && frameAge_.elapsed() > 2000) {
        latestVideoFrame_ = {};
        videoView_->setPlaceholder(QStringLiteral("图传已中断"));
        if (combatVideo_) combatVideo_->setPlaceholder(QStringLiteral("图传已中断"));
        videoLink_->setText(QStringLiteral("图传 · 中断"));
        videoStatus_->setText(QStringLiteral("等待恢复"));
        frameAge_.invalidate();
        syncOverlayVisibility();
    } else if (!frameAge_.isValid() && vs.decodeErrors > 0) {
        videoStatus_->setText(QStringLiteral("图传解码错误（%1），等待关键帧").arg(vs.decodeErrors));
        videoLink_->setText(QStringLiteral("图传 · 解码异常"));
    }
}
