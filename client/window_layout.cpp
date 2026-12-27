#include "window.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QSettings>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace {
class ModuleTitle final : public QLabel {
public:
    explicit ModuleTitle(const QString &title) : QLabel(title) {
        setObjectName("moduleTitle");
        setCursor(Qt::OpenHandCursor);
        setAcceptDrops(true);
        setToolTip(QStringLiteral("拖到另一个模块的标题栏"));
    }

    std::function<bool(QWidget *)> canDrop;
    std::function<void(QWidget *)> dropped;

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) press_ = event->pos();
        QLabel::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (!(event->buttons() & Qt::LeftButton) ||
            (event->pos() - press_).manhattanLength() < QApplication::startDragDistance())
            return;
        QDrag drag(this);
        auto *data = new QMimeData;
        data->setData("application/x-hj-module", QByteArray());
        drag.setMimeData(data);
        drag.exec(Qt::MoveAction);
    }
    void dragEnterEvent(QDragEnterEvent *event) override {
        auto *title = dynamic_cast<ModuleTitle *>(event->source());
        if (!title || !canDrop(title->parentWidget())) return;
        setStyleSheet(QStringLiteral(
            "background:rgba(232,163,61,115);border:1px solid #ffc971;border-radius:9px;color:#fff4dc;"));
        event->acceptProposedAction();
    }
    void dragLeaveEvent(QDragLeaveEvent *) override { setStyleSheet({}); }
    void dropEvent(QDropEvent *event) override {
        setStyleSheet({});
        auto *title = dynamic_cast<ModuleTitle *>(event->source());
        if (!title || !canDrop(title->parentWidget())) return;
        dropped(title->parentWidget());
        event->acceptProposedAction();
    }

private:
    QPoint press_;
};

QList<int> defaultSidebarSizes(int count) {
    return count == 3 ? QList<int>{440, 380, 180} : QList<int>{520, 480};
}

void setSplitterSizes(QSplitter *splitter, const QList<int> &sizes, const QList<int> &fallback) {
    if (sizes.size() == splitter->count() &&
        std::all_of(sizes.cbegin(), sizes.cend(), [](int size) { return size > 0; })) {
        splitter->setSizes(sizes);
    } else {
        splitter->setSizes(fallback);
    }
}

QStringList moduleOrder(const QList<QWidget *> &modules) {
    QStringList order;
    for (const auto *module : modules) order << module->objectName();
    return order;
}

QList<QWidget *> restoreModuleOrder(const QStringList &order, const QList<QWidget *> &defaults) {
    if (order.size() != defaults.size()) return defaults;
    QList<QWidget *> restored;
    for (const auto &name : order) {
        const auto match = std::find_if(defaults.cbegin(), defaults.cend(), [&name](QWidget *module) {
            return module->objectName() == name;
        });
        if (match == defaults.cend() || restored.contains(*match)) return defaults;
        restored.append(*match);
    }
    return restored;
}

QList<int> savedSplitterSizes(const QSettings &settings, const QString &key) {
    QList<int> sizes;
    for (const auto &entry : settings.value(key).toList()) {
        bool ok = false;
        const int size = entry.toInt(&ok);
        if (!ok || size <= 0) return {};
        sizes.append(size);
    }
    return sizes;
}

void saveSplitterSizes(QSettings &settings, const QString &key, const QSplitter *splitter) {
    QVariantList sizes;
    for (int size : splitter->sizes()) {
        if (size <= 0) return;
        sizes.append(size);
    }
    settings.setValue(key, sizes);
}
} // namespace

QWidget *Window::addModule(const char *id, const QString &title, QWidget *content) {
    // QSplitter 会自动接管直接子控件，先挂到数据页，按槽位排列时再插入。
    auto *module = new QWidget(dataPage_);
    module->setObjectName(QString::fromLatin1(id));
    auto *layout = new QVBoxLayout(module);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    auto *handle = new ModuleTitle(title);
    layout->addWidget(handle);
    layout->addWidget(content, 1);
    if (auto *heading = content->findChild<QWidget *>("panelTitle")) heading->hide();
    if (auto *rule = content->findChild<QWidget *>("goldRule")) rule->hide();
    handle->canDrop = [this, module](QWidget *source) {
        return canMoveModule(source, module);
    };
    handle->dropped = [this, module](QWidget *source) { moveModule(source, module); };
    return module;
}

void Window::arrangeModules() {
    // 比例属于槽位而非模块：换位后保留用户调节过的宽高。
    const auto workspaceSizes = workspace_->sizes();
    const auto primarySizes = primaryColumn_->sizes();
    const auto sidebarSizes = sidebar_->sizes();
    const auto bottomSizes = bottomRow_->sizes();

    for (int index = 0; index < sidebarModules_.size(); ++index) {
        QWidget *module = sidebarModules_.at(index);
        sidebar_->insertWidget(index, module);
        module->show();
    }
    for (int index = 0; index < bottomModules_.size(); ++index) {
        QWidget *module = bottomModules_.at(index);
        bottomRow_->insertWidget(index, module);
        module->show();
    }
    QWidget *primaryView = videoPriority_ ? videoDock_ : mapDock_;
    primaryColumn_->insertWidget(0, primaryView);
    primaryColumn_->insertWidget(1, bottomRow_);
    primaryView->show();
    bottomRow_->show();

    setSplitterSizes(workspace_, workspaceSizes, {600, 400});
    setSplitterSizes(primaryColumn_, primarySizes, {640, 360});
    setSplitterSizes(sidebar_, sidebarSizes, defaultSidebarSizes(sidebarModules_.size()));
    setSplitterSizes(bottomRow_, bottomSizes, {500, 500});
}

void Window::applyDefaultLayout() {
    videoPriority_ = false;
    sidebarModules_ = defaultSidebar_;
    bottomModules_ = defaultBottom_;
    if (detailsDock_) detailsDock_->hide();
    arrangeModules();
    workspace_->setSizes({600, 400});
    primaryColumn_->setSizes({640, 360});
    sidebar_->setSizes(defaultSidebarSizes(sidebarModules_.size()));
    bottomRow_->setSizes({500, 500});
}

bool Window::canMoveModule(QWidget *source, QWidget *target) const {
    if (!source || !target || source == target) return false;
    const QWidget *primary = videoPriority_ ? videoDock_ : mapDock_;
    if (source == primary || target == primary) {
        return (source == mapDock_ || source == videoDock_) &&
               (target == mapDock_ || target == videoDock_);
    }
    return (sidebarModules_.contains(source) && sidebarModules_.contains(target)) ||
           (bottomModules_.contains(source) && bottomModules_.contains(target));
}

void Window::moveModule(QWidget *source, QWidget *target) {
    if (!canMoveModule(source, target)) return;
    auto *primary = videoPriority_ ? videoDock_ : mapDock_;
    if (source == primary || target == primary) {
        focusPrimaryView();
        return;
    }
    auto &modules = sidebarModules_.contains(source) ? sidebarModules_ : bottomModules_;
    modules.move(modules.indexOf(source), modules.indexOf(target));
    arrangeModules();
}

void Window::focusPrimaryView() {
    auto *primary = videoPriority_ ? videoDock_ : mapDock_;
    auto *alternate = videoPriority_ ? mapDock_ : videoDock_;
    const int alternateIndex = sidebarModules_.indexOf(alternate);
    if (alternateIndex == -1) return;
    sidebarModules_[alternateIndex] = primary;
    videoPriority_ = !videoPriority_;
    arrangeModules();
}

bool Window::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Resize) {
        const bool narrow = static_cast<QResizeEvent *>(event)->size().width() < 460;
        if (watched == detailsDock_) {
            if (auto *split = detailsDock_->findChild<QSplitter *>())
                split->setOrientation(narrow ? Qt::Vertical : Qt::Horizontal);
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void Window::closeEvent(QCloseEvent *event) {
    auto settings = preferences();
    settings.setValue("view/fullScreen", isFullScreen());
    // 带角色信息的布局和默认布局槽位数不同，分别保存。
    settings.beginGroup(roleDock_ ? "view/dataLayout/role" : "view/dataLayout/standard");
    settings.setValue("videoPriority", videoPriority_);
    settings.setValue("sidebarOrder", moduleOrder(sidebarModules_));
    settings.setValue("bottomOrder", moduleOrder(bottomModules_));
    saveSplitterSizes(settings, "workspaceSizes", workspace_);
    saveSplitterSizes(settings, "primarySizes", primaryColumn_);
    saveSplitterSizes(settings, "sidebarSizes", sidebar_);
    saveSplitterSizes(settings, "bottomSizes", bottomRow_);
    settings.endGroup();
    QMainWindow::closeEvent(event);
}

void Window::applyWindowPreferences() {
    auto settings = preferences();
    if (settings.value("view/fullScreen", false).toBool())
        setWindowState(windowState() | Qt::WindowFullScreen);
    settings.beginGroup(roleDock_ ? "view/dataLayout/role" : "view/dataLayout/standard");
    videoPriority_ = settings.value("videoPriority", false).toBool();
    sidebarModules_ = defaultSidebar_;
    if (videoPriority_) {
        const int videoIndex = sidebarModules_.indexOf(videoDock_);
        if (videoIndex >= 0) sidebarModules_[videoIndex] = mapDock_;
    }
    sidebarModules_ = restoreModuleOrder(settings.value("sidebarOrder").toStringList(), sidebarModules_);
    bottomModules_ = restoreModuleOrder(settings.value("bottomOrder").toStringList(), defaultBottom_);
    arrangeModules();
    setSplitterSizes(workspace_, savedSplitterSizes(settings, "workspaceSizes"), {600, 400});
    setSplitterSizes(primaryColumn_, savedSplitterSizes(settings, "primarySizes"), {640, 360});
    setSplitterSizes(sidebar_, savedSplitterSizes(settings, "sidebarSizes"),
                     defaultSidebarSizes(sidebarModules_.size()));
    setSplitterSizes(bottomRow_, savedSplitterSizes(settings, "bottomSizes"), {500, 500});
    settings.endGroup();
}
