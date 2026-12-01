#pragma once

#include <functional>
#include <memory>

class QString;
class QWidget;

class X11PointerCapture {
public:
    using MotionHandler = std::function<void(double, double)>;

    explicit X11PointerCapture(MotionHandler handler);
    ~X11PointerCapture();

    X11PointerCapture(const X11PointerCapture &) = delete;
    X11PointerCapture &operator=(const X11PointerCapture &) = delete;

    bool start(QWidget &surface, QString *error = nullptr);
    void stop();
    bool active() const;
    static bool isSupported();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
