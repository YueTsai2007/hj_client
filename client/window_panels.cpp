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

void Window::buildExchangePanel() {
    auto *panel = new FloatingPanel(QStringLiteral("弹丸兑换"), this);
    panel->setBackdropSource(combatVideo_);
    exchangePanel_ = panel;
    panel->hide();
    panel->resize(520, 390);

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
    exchangeQty_->setSingleStep(10);
    exchangeQty_->setValue(100);
    exchangeQty_->setSuffix(QStringLiteral(" 发"));
    exchangeQty_->setStyleSheet(QStringLiteral("QSpinBox{background:#131c26;color:#eaf1f7;border:1px solid #3a4656;"
                                               "border-radius:6px;padding:4px 8px;font-size:14px;}"));
    qtyRow->addWidget(qtyLabel);
    qtyRow->addWidget(exchangeQty_, 1);
    layout->addLayout(qtyRow);
    // 一键快捷弹量胶囊按钮（赛场免微调）
    auto *quickRow = new QHBoxLayout;
    quickRow->setSpacing(6);
    for (int preset : {50, 100, 200}) {
        auto *btn = new QPushButton(QStringLiteral("+%1 发").arg(preset), panel);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton{background:rgba(232,163,61,32);color:#ffc971;border:1px solid rgba(232,163,61,130);"
            "border-radius:6px;padding:4px 10px;font-size:12px;font-weight:700;}"
            "QPushButton:hover{background:rgba(232,163,61,72);}"));
        connect(btn, &QPushButton::clicked, this, [this, preset] {
            if (exchangeQty_) exchangeQty_->setValue(preset);
        });
        quickRow->addWidget(btn);
    }
    quickRow->addStretch();
    layout->addLayout(quickRow);
    exchangeRemote_ = new QCheckBox(QStringLiteral("远程兑换（协议 cmd_type 5 / 6）"), panel);
    exchangeRemote_->setStyleSheet(QStringLiteral("color:#8da0b3;font-size:13px;"));
    layout->addWidget(exchangeRemote_);
    exchangeHint_ = new QLabel(QStringLiteral("数量须为 10 的倍数；发送后由客户端上行"), exchangePanel_);
    exchangeHint_->setStyleSheet(QStringLiteral("color:#ffc46a;font-size:13px;"));
    layout->addWidget(exchangeHint_);
    exchangeStatus_ = new QLabel(exchangePanel_);
    exchangeStatus_->setStyleSheet(QStringLiteral("color:#7fe0a8;font-size:14px;font-weight:700;"));
    layout->addWidget(exchangeStatus_);
    layout->addStretch();
    auto *buttons = new QHBoxLayout;
    auto *close = new QPushButton(QStringLiteral("关闭"), exchangePanel_);
    auto *send = new QPushButton(QStringLiteral("发送兑换"), exchangePanel_);
    send->setStyleSheet(QStringLiteral("QPushButton{background:#e8a33d;color:#1a1206;font-weight:700;"
                                       "border:none;border-radius:7px;padding:8px 18px;}"));
    close->setStyleSheet(QStringLiteral("QPushButton{background:#131c26;color:#eaf1f7;border:1px solid #3a4656;"
                                        "border-radius:7px;padding:8px 18px;}"));
    connect(close, &QPushButton::clicked, exchangePanel_, &QWidget::hide);
    connect(send, &QPushButton::clicked, this, &Window::sendExchange);
    auto *respawn = new QPushButton(QStringLiteral("立即买活"), exchangePanel_);
    respawn->setStyleSheet(QStringLiteral("QPushButton{background:#2b3a4d;color:#ffd9a0;border:1px solid #4a5c70;"
                                          "border-radius:7px;padding:8px 14px;}"));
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
        : QStringLiteral("类型：%1 弹丸（普通 cmd_type %2 / 远程 %3）")
              .arg(kind)
              .arg(exchangeCmdType_ == 2 ? 2 : 1)
              .arg(exchangeCmdType_ == 2 ? 6 : 5));
    const auto number = [](const QJsonObject &object, const char *key) {
        const auto value = object.value(QLatin1String(key));
        return value.isDouble() ? QString::number(value.toInt()) : QStringLiteral("--");
    };
    exchangeOwned_->setText(number(messageFields("RobotDynamicStatus"), "remainingAmmo"));
    exchangeLimit_->setText(number(messageFields("Buff"), "buffLevel"));
    exchangeGold_->setText(number(messageFields("GlobalLogisticsStatus"), "remainingEconomy"));
    exchangeQty_->setEnabled(exchangeCmdType_ != 0);
    if (exchangeCmdType_ == 0) exchangeHint_->setText(QStringLiteral("英雄=42mm，步兵=17mm；其他兵种不支持"));
    // 刷新只更新数值，不覆盖提示/结果（避免“发送成功”被立刻刷掉）
}

void Window::sendExchange() {
    if (!exchangePanel_ || exchangeCmdType_ == 0) return;
    if (!client_) {
        exchangeHint_->setText(QStringLiteral("未连接，无法发送"));
        return;
    }
    const int quantity = exchangeQty_->value();
    if (quantity <= 0 || quantity % 10 != 0) {
        exchangeHint_->setText(QStringLiteral("数量必须是 10 的正整数倍"));
        return;
    }
    auto command = std::make_unique<rm2027::CommonCommand>();
    // 协议 cmd_type：1=兑换17mm 2=兑换42mm 5=远程兑换发弹量 6=远程兑换血量
    int cmdType = exchangeCmdType_;
    if (exchangeRemote_ && exchangeRemote_->isChecked()) cmdType = exchangeCmdType_ == 2 ? 6 : 5;
    command->cmd_type = static_cast<uint32_t>(cmdType);
    command->param = static_cast<uint32_t>(quantity);
    if (client_->send(std::move(command))) {
        // 协议中 CommonCommand 没有结果回执消息，这里只确认“已发送”
        if (exchangeStatus_) {
            exchangeStatus_->setStyleSheet(QStringLiteral("color:#7fe0a8;font-size:14px;font-weight:700;"));
            exchangeStatus_->setText(QStringLiteral("✔ 已发送：兑换 %1 发 %2")
                                         .arg(quantity)
                                         .arg(exchangeCmdType_ == 2 ? QStringLiteral("42mm") : QStringLiteral("17mm")));
            QTimer::singleShot(4000, this, [this] { if (exchangeStatus_) exchangeStatus_->clear(); });
        }
        addEvent(QStringLiteral("兑换请求：%1 发（%2）").arg(quantity).arg(exchangeCmdType_ == 2 ? QStringLiteral("42mm") : QStringLiteral("17mm")));
    } else if (exchangeStatus_) {
        exchangeStatus_->setStyleSheet(QStringLiteral("color:#ff8a93;font-size:14px;font-weight:700;"));
        exchangeStatus_->setText(QStringLiteral("✘ 发送失败（未连接或被限流）"));
        QTimer::singleShot(4000, this, [this] { if (exchangeStatus_) { exchangeStatus_->clear(); exchangeStatus_->setStyleSheet(QStringLiteral("color:#7fe0a8;font-size:14px;font-weight:700;")); } });
    }
}

void Window::buildModulePanelDock() {
    modulePanelDock_ = new FloatingPanel(QStringLiteral("状态检测"), this);
    modulePanelDock_->setBackdropSource(combatVideo_);
    modulePanelDock_->body()->addWidget(modulePanel_);
    modulePanelDock_->resize(360, 200);
    modulePanelDock_->hide();
}

void Window::sendRespawn() {
    if (!client_) return;
    auto command = std::make_unique<rm2027::CommonCommand>();
    command->cmd_type = 4;   // TODO: 以官方协议表核对“立即复活”的 cmd_type
    command->param = 0;
    if (client_->send(std::move(command))) {
        addEvent(QStringLiteral("买活请求已发送"));
        if (exchangeStatus_) {
            exchangeStatus_->setStyleSheet(QStringLiteral("color:#7fe0a8;font-size:14px;font-weight:700;"));
            exchangeStatus_->setText(QStringLiteral("✔ 已发送：兑换立即复活（cmd_type=4）"));
            QTimer::singleShot(4000, this, [this] { if (exchangeStatus_) exchangeStatus_->clear(); });
        }
    } else if (exchangeStatus_) {
        exchangeStatus_->setText(QStringLiteral("✘ 买活发送失败（未连接）"));
        QTimer::singleShot(4000, this, [this] { if (exchangeStatus_) exchangeStatus_->clear(); });
    }
}
