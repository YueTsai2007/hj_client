#include "window.h"
#include "window_helpers.h"
#include "floating_panel.h"
#include "video_view.h"
#include "ui_theme.h"
#include "rm2027/api/messages.h"
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>
#include <QMessageBox>

void Window::buildExchangePanel() {
    auto *panel = new FloatingPanel(QStringLiteral("弹丸兑换 / 买活"), this);
    panel->setBackdropSource(combatVideo_);
    exchangePanel_ = panel;
    panel->hide();
    panel->resize(520, 445);

    auto *layout = panel->body();
    layout->setContentsMargins(4, 0, 4, 0);
    layout->setSpacing(10);
    exchangeKind_ = new QLabel(panel);
    exchangeKind_->setStyleSheet(QStringLiteral("color:#eaf1f7;font-size:16px;"));
    layout->addWidget(exchangeKind_);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    const auto addRow = [&](int row, const QString &key, QLabel *&value) {
        auto *k = new QLabel(key, exchangePanel_);
        k->setStyleSheet(QStringLiteral("color:#8da0b3;font-size:12px;"));
        value = new QLabel(QStringLiteral("--"), exchangePanel_);
        value->setStyleSheet(QStringLiteral("color:#eaf1f7;font-size:15px;font-weight:700;"));
        grid->addWidget(k, row, 0);
        grid->addWidget(value, row, 1);
    };
    addRow(0, QStringLiteral("已有弹量"), exchangeOwned_);
    addRow(1, QStringLiteral("可兑换上限"), exchangeLimit_);
    addRow(2, QStringLiteral("当前金币"), exchangeGold_);
    layout->addLayout(grid);
    auto *qtyRow = new QHBoxLayout;
    auto *qtyLabel = new QLabel(QStringLiteral("兑换数量"), exchangePanel_);
    qtyLabel->setStyleSheet(QStringLiteral("color:#8da0b3;font-size:12px;"));
    exchangeQty_ = new QSpinBox(exchangePanel_);
    exchangeQty_->setRange(0, 1000);
    exchangeQty_->setSingleStep(role_ == Role::Infantry ? 10 : 1);
    exchangeQty_->setValue(100);
    exchangeQty_->setSuffix(QStringLiteral(" 发"));
    exchangeQty_->setStyleSheet(QStringLiteral(
        "QSpinBox{background:rgba(255,255,255,20);color:#eaf1f7;border:1px solid rgba(195,222,250,72);"
        "border-radius:9px;padding:5px 10px;font-size:14px;}"
        "QSpinBox:hover,QSpinBox:focus{border-color:#ffc971;background:rgba(255,255,255,30);}"));
    qtyRow->addWidget(qtyLabel);
    qtyRow->addWidget(exchangeQty_, 1);
    layout->addLayout(qtyRow);
    // 一键快捷弹量胶囊按钮（赛场免微调）
    auto *quickRow = new QHBoxLayout;
    quickRow->setSpacing(6);
    for (int preset : {50, 100, 200}) {
        auto *btn = new QPushButton(QStringLiteral("+%1 发").arg(preset), panel);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton{background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 rgba(255,255,255,34),stop:1 rgba(232,163,61,42));"
            "color:#ffc971;border:1px solid rgba(255,201,113,120);border-radius:9px;padding:5px 12px;font-size:12px;font-weight:700;}"
            "QPushButton:hover{background:rgba(232,163,61,88);border-color:#ffd9a0;}"));
        connect(btn, &QPushButton::clicked, this, [this, preset] {
            if (exchangeQty_) exchangeQty_->setValue(qMin(exchangeQty_->maximum(), exchangeQty_->value() + preset));
        });
        quickRow->addWidget(btn);
    }
    quickRow->addStretch();
    layout->addLayout(quickRow);
    exchangeRemote_ = new QCheckBox(QStringLiteral("远程兑换允许发弹量"), panel);
    connect(exchangeRemote_, &QCheckBox::toggled, this, [this](bool remote) {
        exchangeQty_->setSingleStep(!remote && role_ == Role::Infantry ? 10 : 1);
    });
    exchangeRemote_->setStyleSheet(QStringLiteral("color:#8da0b3;font-size:13px;"));
    layout->addWidget(exchangeRemote_);
    exchangeHint_ = new QLabel(QStringLiteral("普通 17mm 兑换数量须为 10 的倍数"), exchangePanel_);
    exchangeHint_->setStyleSheet(QStringLiteral("color:#ffc46a;font-size:13px;"));
    layout->addWidget(exchangeHint_);
    exchangeStatus_ = new QLabel(exchangePanel_);
    exchangeStatus_->setStyleSheet(QStringLiteral("color:#7fe0a8;font-size:14px;font-weight:700;"));
    layout->addWidget(exchangeStatus_);
    layout->addStretch();
    auto *buttons = new QHBoxLayout;
    auto *close = new QPushButton(QStringLiteral("关闭"), exchangePanel_);
    auto *send = new QPushButton(QStringLiteral("发送兑换"), exchangePanel_);
    send->setStyleSheet(QStringLiteral(
        "QPushButton{background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #ffd58a,stop:1 #e8a33d);"
        "color:#1a1206;font-weight:700;border:1px solid rgba(255,255,255,160);border-radius:10px;padding:8px 20px;}"
        "QPushButton:hover{background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #ffe2ad,stop:1 #ffc971);}"));
    close->setStyleSheet(QStringLiteral(
        "QPushButton{background:rgba(255,255,255,18);color:#eaf1f7;border:1px solid rgba(195,222,250,65);"
        "border-radius:10px;padding:8px 18px;}"
        "QPushButton:hover{background:rgba(255,255,255,34);border-color:rgba(255,255,255,115);}"));
    connect(close, &QPushButton::clicked, exchangePanel_, &QWidget::hide);
    connect(send, &QPushButton::clicked, this, &Window::sendExchange);
    auto *respawn = new QPushButton(QStringLiteral("立即买活"), exchangePanel_);
    respawnButton_ = respawn;
    respawn->setStyleSheet(QStringLiteral(
        "QPushButton{background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 rgba(255,255,255,28),stop:1 rgba(43,58,77,150));"
        "color:#ffd9a0;border:1px solid rgba(232,163,61,110);border-radius:10px;padding:8px 14px;}"
        "QPushButton:hover{background:rgba(232,163,61,68);border-color:#ffc971;}"
        "QPushButton:disabled{color:#98a6b5;background:#222e3a;border-color:#40505e;}"));
    connect(respawn, &QPushButton::clicked, this, &Window::sendRespawn);
    buttons->addWidget(respawn);
    buttons->addStretch();
    buttons->addWidget(close);
    buttons->addWidget(send);
    layout->addLayout(buttons);

    auto *shortcut = new QShortcut(QKeySequence(Qt::Key_O), this);
    connect(shortcut, &QShortcut::activated, this, &Window::toggleExchangePanel);
    if (qEnvironmentVariableIntValue("HJ_OPEN_EXCHANGE") == 1)
        QTimer::singleShot(500, this, [this] { toggleExchangePanel(); });
}

void Window::toggleExchangePanel() {
    if (!exchangePanel_) return;
    if (exchangePanel_->isVisible()) {
        exchangePanel_->hide();
        return;
    }
    updateExchangePanel();
    exchangePanel_->move((width() - exchangePanel_->width()) / 2, (height() - exchangePanel_->height()) / 2);
    if (auto *fp = dynamic_cast<FloatingPanel *>(exchangePanel_)) fp->showAnimated();
    else { exchangePanel_->show(); exchangePanel_->raise(); }
}

void Window::updateExchangePanel() {
    if (!exchangePanel_) return;
    switch (role_) {
    case Role::Hero: exchangeCmdType_ = 2; break;
    case Role::Infantry: exchangeCmdType_ = 1; break;
    default: exchangeCmdType_ = 0; break;
    }
    const QString kind = exchangeCmdType_ == 2 ? QStringLiteral("42mm") : exchangeCmdType_ == 1 ? QStringLiteral("17mm") : QString();
    exchangeKind_->setText(exchangeCmdType_ == 0
        ? QStringLiteral("当前兵种不支持兑换")
        : QStringLiteral("类型：%1 弹丸").arg(kind));
    const auto number = [](const QJsonObject &object, const char *key) {
        const auto value = object.value(QLatin1String(key));
        return value.isDouble() ? QString::number(value.toInt()) : QStringLiteral("--");
    };
    exchangeOwned_->setText(number(messageFields("RobotDynamicStatus"), "remainingAmmo"));
    // 下行 23 条消息没有独立的“可兑换上限”字段，避免误用 Buff.buffLevel。
    exchangeLimit_->setText(QStringLiteral("--"));
    exchangeGold_->setText(number(messageFields("GlobalLogisticsStatus"), "remainingEconomy"));
    exchangeQty_->setEnabled(exchangeCmdType_ != 0);
    if (exchangeCmdType_ == 0) exchangeHint_->setText(QStringLiteral("英雄=42mm，步兵=17mm；其他兵种不支持"));
    QString reason;
    const int cost = respawnCost(reason);
    respawnButton_->setEnabled(cost >= 0);
    respawnButton_->setText(cost >= 0 ? QStringLiteral("立即买活 · %1 金币").arg(cost) : reason);
    // 刷新只更新数值，不覆盖提示/结果（避免“发送成功”被立刻刷掉）
}

void Window::sendExchange() {
    if (!exchangePanel_ || exchangeCmdType_ == 0) return;
    if (!client_) {
        exchangeHint_->setText(QStringLiteral("未连接，无法发送"));
        return;
    }
    const int quantity = exchangeQty_->value();
    const int cmdType = exchangeRemote_->isChecked() ? 5 : exchangeCmdType_;
    if (quantity <= 0 || (cmdType == 1 && quantity % 10 != 0)) {
        exchangeHint_->setText(quantity <= 0 ? QStringLiteral("数量必须为正整数")
                                            : QStringLiteral("普通 17mm 兑换数量须为 10 的倍数"));
        return;
    }
    auto command = std::make_unique<rm2027::CommonCommand>();
    command->cmd_type = static_cast<uint32_t>(cmdType);
    command->param = static_cast<uint32_t>(quantity);
    if (client_->send(std::move(command))) {
        // 协议中 CommonCommand 没有结果回执消息，这里只确认“已发送”
        showExchangeStatus(QStringLiteral("✔ 已发送：兑换 %1 发 %2")
                               .arg(quantity)
                               .arg(exchangeCmdType_ == 2 ? QStringLiteral("42mm") : QStringLiteral("17mm")),
                           QColor("#7fe0a8"));
        addEvent(QStringLiteral("兑换请求：%1 发（%2）").arg(quantity).arg(exchangeCmdType_ == 2 ? QStringLiteral("42mm") : QStringLiteral("17mm")));
    } else {
        showExchangeStatus(QStringLiteral("✘ 发送失败（未连接或被限流）"), QColor("#ff8a1f"));
    }
}

void Window::buildModulePanelDock() {
    modulePanelDock_ = new FloatingPanel(QStringLiteral("状态检测"), this);
    modulePanelDock_->setBackdropSource(combatVideo_);
    modulePanelDock_->body()->addWidget(modulePanel_);
    modulePanelDock_->resize(360, 200);
    modulePanelDock_->hide();
}

int Window::respawnCost(QString &reason) {
    const auto status = messageFields("RobotRespawnStatus");
    const auto pending = status.value("isPendingRespawn");
    const int cost = status.value("goldCostForRespawn").toInt(-1);
    if (!client_ || !connected_) reason = QStringLiteral("买活 · 未连接");
    else if (respawnSentAt_ >= 0) reason = QStringLiteral("等待复活确认");
    else if (!pending.isBool()) reason = QStringLiteral("等待复活状态");
    else if (!pending.toBool()) reason = QStringLiteral("无需买活");
    else if (status.value("canFreeRespawn").toBool()) reason = QStringLiteral("可免费复活");
    else if (!status.value("canPayForRespawn").toBool()) reason = QStringLiteral("暂不允许买活");
    else if (cost < 0) reason = QStringLiteral("等待买活费用");
    else return cost;
    return -1;
}

void Window::checkRespawnResult() {
    if (respawnSentAt_ < 0) return;
    QString result;
    bool revived = false;
    if (!connected_ || connectionEpoch_ != respawnEpoch_) {
        result = QStringLiteral("连接变化，买活结果未知");
    } else if (latestRecord("RobotRespawnStatus").receivedTick > respawnSentAt_ &&
               latestRecord("RobotDynamicStatus").receivedTick > respawnSentAt_ &&
               !messageFields("RobotRespawnStatus").value("isPendingRespawn").toBool(true) &&
               messageFields("RobotDynamicStatus").value("currentHealth").toInt() > 0) {
        revived = true;
        result = QStringLiteral("已复活 · 服务器状态已更新");
    } else if (monotonicMs() - respawnSentAt_ >= 5000) {
        result = QStringLiteral("尚未确认复活，请核对状态");
    } else {
        return;
    }
    respawnSentAt_ = -1;
    addEvent(result);
    showExchangeStatus(result, QColor(revived ? "#7fe0a8" : "#ff8a1f"));
}

void Window::sendRespawn() {
    const auto epoch = connectionEpoch_;
    QString reason;
    const int gold = respawnCost(reason);
    if (gold < 0) {
        showExchangeStatus(reason, QColor("#ff8a1f"));
        return;
    }
    const QString prompt = QStringLiteral("确认花费 %1 金币立即买活？").arg(gold);
    if (QMessageBox::question(this, QStringLiteral("买活确认"), prompt,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    if (connectionEpoch_ != epoch || respawnCost(reason) != gold) {
        showExchangeStatus(QStringLiteral("买活状态或费用已变化，请重新确认"), QColor("#ff8a1f"));
        return;
    }
    auto command = std::make_unique<rm2027::CommonCommand>();
    command->cmd_type = 4;   // 协议：兑换立即复活
    command->param = 0;
    if (client_->send(std::move(command))) {
        respawnSentAt_ = monotonicMs();
        respawnEpoch_ = epoch;
        updateExchangePanel();
        addEvent(QStringLiteral("买活请求已发送"));
        showExchangeStatus(QStringLiteral("买活请求已发送，等待复活确认"), QColor("#ffc46a"));
    } else {
        showExchangeStatus(QStringLiteral("买活发送失败，请检查连接或发送频率"), QColor("#ff8a1f"));
    }
}
