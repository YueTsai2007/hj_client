#pragma once

#include <QJsonObject>
#include <QLabel>

namespace hud {
inline QString number(const QJsonObject &object, const char *key, const QString &fallback) {
    const auto value = object.value(QLatin1String(key));
    if (value.isDouble()) return QString::number(value.toDouble(), 'g', 15);
    return value.isString() ? value.toString() : fallback;
}

inline void setHudLabelColor(QLabel *lbl, const QColor &c) {
    if (!lbl) return;
    const QString hex = c.name();
    if (lbl->property("hudColor").toString() == hex) return;
    lbl->setProperty("hudColor", hex);
    const int px = lbl->font().pixelSize() > 0 ? lbl->font().pixelSize() : 14;
    lbl->setStyleSheet(QStringLiteral("color:%1;background:transparent;font-size:%2px;").arg(hex).arg(px));
}
} // namespace hud
