#include "x11_pointer_capture.h"

#include <QString>
#include <utility>

#ifdef HJ_HAS_XINPUT2
#include <QEvent>
#include <QPointer>
#include <QSocketNotifier>
#include <QWidget>
#include <QX11Info>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <unordered_map>
#endif

namespace {
bool reportError(QString *error, const QString &message) {
    if (error) *error = message;
    return false;
}
}

#ifdef HJ_HAS_XINPUT2
struct X11PointerCapture::Impl : QObject {
    explicit Impl(MotionHandler handler) : onMotion(std::move(handler)) {}

    struct Axes {
        int x = -1;
        int y = -1;
    };

    MotionHandler onMotion;
    Display *inputDisplay = nullptr;
    Display *qtDisplay = nullptr;
    QSocketNotifier *notifier = nullptr;
    QPointer<QWidget> surface;
    QPointer<QWidget> window;
    QMetaObject::Connection surfaceDestroyed;
    int extensionOpcode = 0;
    std::unordered_map<int, Axes> relativeAxes;

    bool start(QWidget &target, QString *error);
    void stop();
    void loadRelativeAxes();
    void drain();
    bool eventFilter(QObject *watched, QEvent *event) override;
};

bool X11PointerCapture::Impl::start(QWidget &target, QString *error) {
    if (notifier && surface == &target) return true;
    stop();

    if (!target.isVisible() || !target.window()->isActiveWindow()) {
        return reportError(error, QStringLiteral("请先激活并显示鼠标捕获区域。"));
    }
    if (QWidget::mouseGrabber()) {
        return reportError(error, QStringLiteral("已有窗口正在捕获鼠标。"));
    }

    Display *display = QX11Info::display();
    inputDisplay = XOpenDisplay(DisplayString(display));
    if (!inputDisplay) {
        return reportError(error, QStringLiteral("无法打开 X11 输入连接。"));
    }
    int firstEvent = 0;
    int firstError = 0;
    int major = 2;
    int minor = 1;
    // 独立连接需要 XI 2.1，才能在 Qt 连接捕获指针时接收原始事件。
    if (!XQueryExtension(inputDisplay, "XInputExtension", &extensionOpcode, &firstEvent, &firstError) ||
        XIQueryVersion(inputDisplay, &major, &minor) != Success ||
        major < 2 || (major == 2 && minor < 1)) {
        stop();
        return reportError(error, QStringLiteral("当前 X11 服务需要支持 XInput2 2.1 或更高版本。"));
    }

    QWidget *topLevel = target.window();
    // 只使用顶层窗口原有的 XID，避免把图传子控件变成独立的原生窗口。
    const ::Window targetId = topLevel->winId();
    XWindowAttributes attributes{};
    if (!XGetWindowAttributes(display, targetId, &attributes)) {
        stop();
        return reportError(error, QStringLiteral("无法读取鼠标捕获区域的 X11 窗口信息。"));
    }

    const char emptyBitmap[] = {0};
    const Pixmap bitmap = XCreateBitmapFromData(display, targetId, emptyBitmap, 1, 1);
    XColor color{};
    const Cursor invisible = bitmap ? XCreatePixmapCursor(display, bitmap, bitmap, &color, &color, 0, 0) : None;
    if (bitmap) XFreePixmap(display, bitmap);
    if (!invisible) {
        stop();
        return reportError(error, QStringLiteral("无法创建隐藏指针。"));
    }

    // 捕获期间只读取原始位移，阻止隐藏指针触发界面里的鼠标操作。
    const int grab = XGrabPointer(display, targetId, False, 0,
                                  GrabModeAsync, GrabModeAsync, targetId, invisible, CurrentTime);
    XFreeCursor(display, invisible);
    if (grab != GrabSuccess) {
        stop();
        return reportError(error, QStringLiteral("X11 无法捕获鼠标（状态 %1）。").arg(grab));
    }
    qtDisplay = display;

    int pointerId = 0;
    if (!XIGetClientPointer(display, None, &pointerId)) {
        stop();
        return reportError(error, QStringLiteral("无法定位当前窗口的 X11 指针设备。"));
    }
    unsigned char pointerEvents[XIMaskLen(XI_RawMotion)]{};
    unsigned char hierarchyEvents[XIMaskLen(XI_HierarchyChanged)]{};
    XISetMask(pointerEvents, XI_RawMotion);
    XISetMask(hierarchyEvents, XI_HierarchyChanged);
    XIEventMask masks[] = {
        {pointerId, sizeof(pointerEvents), pointerEvents},
        {XIAllDevices, sizeof(hierarchyEvents), hierarchyEvents},
    };
    if (XISelectEvents(inputDisplay, attributes.root, masks, 2) != Success) {
        stop();
        return reportError(error, QStringLiteral("无法订阅 XInput2 相对位移。"));
    }
    loadRelativeAxes();

    surface = &target;
    window = topLevel;
    target.installEventFilter(this);
    if (window != surface) window->installEventFilter(this);
    surfaceDestroyed = connect(&target, &QObject::destroyed, this, [this] { stop(); });
    notifier = new QSocketNotifier(ConnectionNumber(inputDisplay), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, [this] { drain(); });
    // 设备查询可能已经把事件读入 Xlib 的缓冲区。
    QSocketNotifier *source = notifier;
    QMetaObject::invokeMethod(source, [this, source] {
        if (source == notifier) drain();
    }, Qt::QueuedConnection);
    return true;
}

void X11PointerCapture::Impl::stop() {
    if (notifier) {
        notifier->setEnabled(false);
        notifier->deleteLater();
        notifier = nullptr;
    }
    if (surface) surface->removeEventFilter(this);
    if (window && window != surface) window->removeEventFilter(this);
    disconnect(surfaceDestroyed);
    surface = nullptr;
    window = nullptr;

    if (inputDisplay) {
        XCloseDisplay(inputDisplay);
        inputDisplay = nullptr;
    }
    if (qtDisplay) {
        XUngrabPointer(qtDisplay, CurrentTime);
        XFlush(qtDisplay);
        qtDisplay = nullptr;
    }
    relativeAxes.clear();
}

void X11PointerCapture::Impl::loadRelativeAxes() {
    relativeAxes.clear();
    const Atom relativeX = XInternAtom(inputDisplay, "Rel X", True);
    const Atom relativeY = XInternAtom(inputDisplay, "Rel Y", True);
    int count = 0;
    XIDeviceInfo *devices = XIQueryDevice(inputDisplay, XIAllDevices, &count);
    if (!devices) return;

    for (int i = 0; i < count; ++i) {
        const XIDeviceInfo &device = devices[i];
        if (device.use != XISlavePointer) continue;
        Axes axes;
        for (int j = 0; j < device.num_classes; ++j) {
            const XIAnyClassInfo *entry = device.classes[j];
            if (entry->type != XIValuatorClass) continue;
            const auto *axis = reinterpret_cast<const XIValuatorClassInfo *>(entry);
            if (axis->mode != XIModeRelative) continue;
            if (axis->label ? axis->label == relativeX : axis->number == 0) axes.x = axis->number;
            if (axis->label ? axis->label == relativeY : axis->number == 1) axes.y = axis->number;
        }
        if (axes.x >= 0 || axes.y >= 0) relativeAxes.emplace(device.deviceid, axes);
    }
    XIFreeDeviceInfo(devices);
}

void X11PointerCapture::Impl::drain() {
    if (!notifier) return;
    if (!surface || !window || !window->isActiveWindow()) {
        stop();
        return;
    }
    double x = 0;
    double y = 0;
    constexpr int eventBudget = 256;
    for (int i = 0; i < eventBudget && XPending(inputDisplay); ++i) {
        XEvent event;
        XNextEvent(inputDisplay, &event);
        auto &cookie = event.xcookie;
        if (cookie.type != GenericEvent || cookie.extension != extensionOpcode ||
            !XGetEventData(inputDisplay, &cookie)) continue;

        if (cookie.evtype == XI_RawMotion) {
            const auto &motion = *static_cast<const XIRawEvent *>(cookie.data);
            const auto axes = relativeAxes.find(motion.sourceid);
            if (axes != relativeAxes.end()) {
                const double *value = motion.raw_values;
                for (int j = 0; j < motion.valuators.mask_len * 8; ++j) {
                    if (!XIMaskIsSet(motion.valuators.mask, j)) continue;
                    if (j == axes->second.x) x += *value;
                    if (j == axes->second.y) y += *value;
                    ++value;
                }
            }
        } else if (cookie.evtype == XI_HierarchyChanged) {
            loadRelativeAxes();
        }
        XFreeEventData(inputDisplay, &cookie);
    }
    if (XEventsQueued(inputDisplay, QueuedAlready)) {
        QSocketNotifier *source = notifier;
        source->setEnabled(false);
        QMetaObject::invokeMethod(source, [this, source] {
            if (source != notifier) return;
            source->setEnabled(true);
            drain();
        }, Qt::QueuedConnection);
    }
    if ((x != 0 || y != 0) && onMotion) onMotion(x, y);
}

bool X11PointerCapture::Impl::eventFilter(QObject *watched, QEvent *event) {
    if (watched == surface || watched == window) {
        switch (event->type()) {
        case QEvent::Close:
        case QEvent::Hide:
        case QEvent::WindowDeactivate:
        case QEvent::WinIdChange:
            stop();
            break;
        default:
            break;
        }
    }
    return false;
}
#else
struct X11PointerCapture::Impl {
    explicit Impl(MotionHandler) {}
};
#endif

X11PointerCapture::X11PointerCapture(MotionHandler handler)
    : impl_(std::make_unique<Impl>(std::move(handler))) {}

X11PointerCapture::~X11PointerCapture() { stop(); }

bool X11PointerCapture::start(QWidget &surface, QString *error) {
#ifdef HJ_HAS_XINPUT2
    if (isSupported()) return impl_->start(surface, error);
#else
    (void)surface;
#endif
    return reportError(error, QStringLiteral("当前平台不支持 X11 相对鼠标捕获。"));
}

void X11PointerCapture::stop() {
#ifdef HJ_HAS_XINPUT2
    impl_->stop();
#endif
}

bool X11PointerCapture::active() const {
#ifdef HJ_HAS_XINPUT2
    return impl_->notifier != nullptr;
#else
    return false;
#endif
}

bool X11PointerCapture::isSupported() {
#ifdef HJ_HAS_XINPUT2
    return QX11Info::isPlatformX11() && QX11Info::display();
#else
    return false;
#endif
}
