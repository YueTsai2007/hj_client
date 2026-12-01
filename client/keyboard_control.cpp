#include "keyboard_control.h"
#include "x11_pointer_capture.h"

#include <QString>
#include <Qt>
#include <QWidget>
#include <rm2027/api/client.h>
#include <rm2027/api/messages.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <limits>
#include <mutex>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;

constexpr auto kSendInterval = std::chrono::microseconds(16667);
constexpr auto kHeartbeatTimeout = std::chrono::milliseconds(150);
constexpr auto kReleaseTimeout = std::chrono::milliseconds(100);

std::uint32_t movementBit(int qtKey) {
    switch (qtKey) {
    case Qt::Key_W: return 1u << 0;
    case Qt::Key_S: return 1u << 1;
    case Qt::Key_A: return 1u << 2;
    case Qt::Key_D: return 1u << 3;
    default: return 0;
    }
}

double accumulateAxis(double current, double delta) {
    if (!std::isfinite(delta)) return current;
    return std::clamp(current + delta, double(std::numeric_limits<std::int32_t>::min()),
                      double(std::numeric_limits<std::int32_t>::max()));
}
} // namespace

struct KeyboardControl::Impl {
    explicit Impl(rm2027::Client &connection)
        : client(connection), pointer([this](double dx, double dy) { addMotion(dx, dy); }),
          worker([this] { sendLoop(); }) {}

    ~Impl() {
        pointer.stop();
        {
            std::lock_guard<std::mutex> lock(mutex);
            disable(Clock::now());
            quitting = true;
        }
        wake.notify_one();
        worker.join();
    }

    void addMotion(double dx, double dy) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!enabled || linkLost.load()) return;
        mouseX = accumulateAxis(mouseX, dx);
        // X11 向下为正，通信协议约定向下为负。
        mouseY = accumulateAxis(mouseY, -dy);
    }

    void clearInput() {
        keys = 0;
        mouseX = 0;
        mouseY = 0;
    }

    void disable(Clock::time_point now) {
        if (!enabled) return;
        enabled = false;
        clearInput();
        needsRelease = !linkLost.load() && client.isConnected();
        releaseDeadline = now + kReleaseTimeout;
    }

    void clearDisconnected() {
        if (!linkLost.exchange(false)) return;
        enabled = false;
        needsRelease = false;
        clearInput();
    }

    void sendLoop() {
        std::unique_lock<std::mutex> lock(mutex);
        while (true) {
            clearDisconnected();
            const auto now = Clock::now();
            if (enabled && (!client.isConnected() || now >= lastHeartbeat + kHeartbeatTimeout)) {
                disable(now);
            }
            if (needsRelease && (!client.isConnected() || now >= releaseDeadline)) {
                needsRelease = false;
            }
            if (!enabled && !needsRelease) {
                if (quitting) return;
                wake.wait(lock, [this] { return quitting || enabled || needsRelease; });
                continue;
            }

            if (now < nextAttempt) {
                const auto deadline = enabled ? lastHeartbeat + kHeartbeatTimeout : releaseDeadline;
                wake.wait_until(lock, std::min(nextAttempt, deadline));
                continue;
            }

            if (linkLost.load()) continue;
            rm2027::KeyboardMouseControl message;
            if (enabled) {
                message.keyboard_value = keys;
                message.mouse_x = static_cast<std::int32_t>(mouseX);
                message.mouse_y = static_cast<std::int32_t>(mouseY);
            }
            const bool sent = client.sendKeyboardMouse(message);
            nextAttempt = Clock::now() + kSendInterval;
            if (needsRelease) {
                if (sent) needsRelease = false;
            } else if (sent) {
                mouseX -= message.mouse_x;
                mouseY -= message.mouse_y;
            } else {
                disable(Clock::now());
            }
        }
    }

    rm2027::Client &client;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::atomic<bool> linkLost{false};
    bool enabled = false;
    bool needsRelease = false;
    bool quitting = false;
    std::uint32_t keys = 0;
    double mouseX = 0;
    double mouseY = 0;
    Clock::time_point lastHeartbeat{};
    Clock::time_point nextAttempt = Clock::time_point::min();
    Clock::time_point releaseDeadline{};
    X11PointerCapture pointer;
    std::thread worker;
};

KeyboardControl::KeyboardControl(rm2027::Client &client) : impl_(std::make_unique<Impl>(client)) {}

KeyboardControl::~KeyboardControl() = default;

bool KeyboardControl::isSupported() {
    return X11PointerCapture::isSupported();
}

bool KeyboardControl::handlesKey(int qtKey) {
    return movementBit(qtKey) != 0;
}

bool KeyboardControl::start(QWidget &video, QString *error) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->clearDisconnected();
        if (impl_->enabled) return true;
        if (!impl_->client.isConnected() || impl_->needsRelease) {
            if (error) *error = QStringLiteral("请等待 MQTT 连接和上一次操控释放完成");
            return false;
        }
    }
    if (!impl_->pointer.start(video, error)) return false;

    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (!impl_->linkLost.load() && impl_->client.isConnected()) {
            impl_->clearInput();
            impl_->lastHeartbeat = Clock::now();
            impl_->enabled = true;
            impl_->wake.notify_one();
            return true;
        }
    }
    impl_->pointer.stop();
    if (error) *error = QStringLiteral("MQTT 在启用操控时断开");
    return false;
}

void KeyboardControl::stop() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->disable(Clock::now());
    }
    impl_->wake.notify_one();
    impl_->pointer.stop();
}

void KeyboardControl::disconnected() {
    impl_->linkLost.store(true);
    impl_->wake.notify_one();
}

void KeyboardControl::keyPress(int qtKey) {
    const auto bit = movementBit(qtKey);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->enabled && !impl_->linkLost.load()) impl_->keys |= bit;
}

void KeyboardControl::keyRelease(int qtKey) {
    const auto bit = movementBit(qtKey);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->keys &= ~bit;
}

void KeyboardControl::heartbeat() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->enabled) return;
    const auto now = Clock::now();
    if (!impl_->pointer.active() || now >= impl_->lastHeartbeat + kHeartbeatTimeout) {
        impl_->disable(now);
        impl_->wake.notify_one();
        return;
    }
    impl_->lastHeartbeat = now;
}

bool KeyboardControl::active() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->enabled && !impl_->linkLost.load();
}

bool KeyboardControl::releasePending() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->needsRelease && !impl_->linkLost.load();
}
