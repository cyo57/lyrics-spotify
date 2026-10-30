#include "lyricstyle.h"
#include <QFontDatabase>
#include <QGuiApplication>
#include <QSettings>
#include <cmath>

namespace Lyrics {
QVariantMap LyricStyle::defaults(bool window) {
    return {{QStringLiteral("fontFamily"), QString()},
            {QStringLiteral("fontSize"), window ? 38 : 28},
            {QStringLiteral("fontWeight"), window ? 700 : 600},
            {QStringLiteral("activeColor"), QColor(window ? "#ffffff" : "#f0d68a")},
            {QStringLiteral("inactiveColor"), QColor("#b6becb")},
            {QStringLiteral("translationColor"), QColor("#d6dce5")},
            {QStringLiteral("translationVisible"), true},
            {QStringLiteral("shadowEnabled"), true},
            {QStringLiteral("shadowColor"), QColor(Qt::black)},
            {QStringLiteral("shadowOpacity"), 0.65},
            {QStringLiteral("shadowBlur"), 0.35},
            {QStringLiteral("shadowOffsetX"), 0.0},
            {QStringLiteral("shadowOffsetY"), 2.0}};
}
QVariant LyricStyle::validated(const QString &key, const QVariant &value, const QVariant &fallback) {
    if (key.endsWith(QStringLiteral("Color"))) {
        const QColor color = value.value<QColor>();
        return color.isValid() ? QVariant(color) : fallback;
    }
    if (key == QStringLiteral("fontFamily"))
        return value.metaType().id() == QMetaType::QString ? value.toString().trimmed().left(256) : fallback;
    if (key == QStringLiteral("translationVisible") || key == QStringLiteral("shadowEnabled")) {
        const QString text = value.toString().toLower();
        if (text == QStringLiteral("true") || text == QStringLiteral("1"))
            return true;
        if (text == QStringLiteral("false") || text == QStringLiteral("0"))
            return false;
        return fallback;
    }
    bool ok = false;
    const double number = value.toDouble(&ok);
    if (!ok || !std::isfinite(number))
        return fallback;
    if (key == QStringLiteral("fontSize"))
        return qBound(12, int(qBound(12.0, number, 72.0)), 72);
    if (key == QStringLiteral("fontWeight"))
        return int(qBound(100.0, number, 900.0));
    if (key == QStringLiteral("shadowOpacity") || key == QStringLiteral("shadowBlur"))
        return qBound(0.0, number, 1.0);
    return qBound(-24.0, number, 24.0);
}
bool LyricStyle::migrate() {
    QSettings settings;
    if (settings.value(QStringLiteral("view/appearanceSchemaVersion")).toInt() >= 1)
        return true;
    const QMap<QString, QString> legacy{{QStringLiteral("fontSize"), QStringLiteral("view/fontSize")},
                                        {QStringLiteral("activeColor"), QStringLiteral("view/color")},
                                        {QStringLiteral("translationVisible"), QStringLiteral("view/translation")}};
    for (const QString &view : {QStringLiteral("window"), QStringLiteral("desktop")}) {
        const auto base = defaults(view == QStringLiteral("window"));
        const QString prefix = QStringLiteral("view/") + view + u'/';
        for (auto it = base.cbegin(); it != base.cend(); ++it) {
            if (settings.contains(prefix + it.key()))
                continue;
            const QVariant old =
                legacy.contains(it.key()) ? settings.value(legacy.value(it.key()), it.value()) : it.value();
            settings.setValue(prefix + it.key(), validated(it.key(), old, it.value()));
        }
    }
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    settings.setValue(QStringLiteral("view/appearanceSchemaVersion"), 1);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        settings.remove(QStringLiteral("view/appearanceSchemaVersion"));
        return false;
    }
    return true;
}
LyricStyle::LyricStyle(const QString &view, QObject *parent)
    : QObject(parent), m_window(view == QStringLiteral("window")), m_prefix(QStringLiteral("view/") + view + u'/'),
      m_values(defaults(m_window)) {
    if (!migrate())
        m_error = QStringLiteral("外观设置未能保存，请检查配置目录权限");
    QSettings settings;
    for (auto it = m_values.begin(); it != m_values.end(); ++it)
        it.value() = validated(it.key(), settings.value(m_prefix + it.key(), it.value()), it.value());
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &LyricStyle::changed);
}
bool LyricStyle::fontMissing() const {
    return !fontFamily().isEmpty() && !QFontDatabase::families().contains(fontFamily(), Qt::CaseInsensitive);
}
QString LyricStyle::effectiveFontFamily() const {
    return fontFamily().isEmpty() || fontMissing() ? QGuiApplication::font().family() : fontFamily();
}
void LyricStyle::persist() {
    QSettings settings;
    for (auto it = m_values.cbegin(); it != m_values.cend(); ++it)
        settings.setValue(m_prefix + it.key(), it.value());
    settings.sync();
    const QString error =
        settings.status() == QSettings::NoError ? QString() : QStringLiteral("外观设置未能保存，请检查配置目录权限");
    if (error != m_error) {
        m_error = error;
        emit persistenceChanged();
    }
}
void LyricStyle::set(const QString &key, const QVariant &value) {
    const auto next = validated(key, value, m_values.value(key));
    if (m_values.value(key) == next)
        return;
    m_values[key] = next;
    persist();
    emit changed();
}
void LyricStyle::reset() {
    m_values = defaults(m_window);
    persist();
    emit changed();
}
void LyricStyle::setFontFamily(QString value) {
    set(QStringLiteral("fontFamily"), value);
}
void LyricStyle::setFontSize(int value) {
    set(QStringLiteral("fontSize"), value);
}
void LyricStyle::setFontWeight(int value) {
    set(QStringLiteral("fontWeight"), value);
}
void LyricStyle::setActiveColor(QColor value) {
    set(QStringLiteral("activeColor"), value);
}
void LyricStyle::setInactiveColor(QColor value) {
    set(QStringLiteral("inactiveColor"), value);
}
void LyricStyle::setTranslationColor(QColor value) {
    set(QStringLiteral("translationColor"), value);
}
void LyricStyle::setTranslationVisible(bool value) {
    set(QStringLiteral("translationVisible"), value);
}
void LyricStyle::setShadowEnabled(bool value) {
    set(QStringLiteral("shadowEnabled"), value);
}
void LyricStyle::setShadowColor(QColor value) {
    set(QStringLiteral("shadowColor"), value);
}
void LyricStyle::setShadowOpacity(qreal value) {
    set(QStringLiteral("shadowOpacity"), value);
}
void LyricStyle::setShadowBlur(qreal value) {
    set(QStringLiteral("shadowBlur"), value);
}
void LyricStyle::setShadowOffsetX(qreal value) {
    set(QStringLiteral("shadowOffsetX"), value);
}
void LyricStyle::setShadowOffsetY(qreal value) {
    set(QStringLiteral("shadowOffsetY"), value);
}
} // namespace Lyrics
