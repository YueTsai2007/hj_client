#pragma once

#include <memory>

class QString;
class QWidget;

namespace rm2027 {
class Client;
}

class KeyboardControl {
public:
    explicit KeyboardControl(rm2027::Client &client);
    ~KeyboardControl();

    static bool isSupported();
    static bool handlesKey(int qtKey);
    bool start(QWidget &video, QString *error);
    void stop();
    void disconnected();

    void keyPress(int qtKey);
    void keyRelease(int qtKey);
    void heartbeat();

    bool active() const;
    bool releasePending() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
