#pragma once
#include <QColor>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace Lyrics {
class LyricStyle : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppFacade")
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY changed)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY changed)
    Q_PROPERTY(int fontWeight READ fontWeight WRITE setFontWeight NOTIFY changed)
    Q_PROPERTY(QColor activeColor READ activeColor WRITE setActiveColor NOTIFY changed)
    Q_PROPERTY(QColor inactiveColor READ inactiveColor WRITE setInactiveColor NOTIFY changed)
    Q_PROPERTY(QColor translationColor READ translationColor WRITE setTranslationColor NOTIFY changed)
    Q_PROPERTY(bool translationVisible READ translationVisible WRITE setTranslationVisible NOTIFY changed)
    Q_PROPERTY(bool shadowEnabled READ shadowEnabled WRITE setShadowEnabled NOTIFY changed)
    Q_PROPERTY(QColor shadowColor READ shadowColor WRITE setShadowColor NOTIFY changed)
    Q_PROPERTY(qreal shadowOpacity READ shadowOpacity WRITE setShadowOpacity NOTIFY changed)
    Q_PROPERTY(qreal shadowBlur READ shadowBlur WRITE setShadowBlur NOTIFY changed)
    Q_PROPERTY(qreal shadowOffsetX READ shadowOffsetX WRITE setShadowOffsetX NOTIFY changed)
    Q_PROPERTY(qreal shadowOffsetY READ shadowOffsetY WRITE setShadowOffsetY NOTIFY changed)
    Q_PROPERTY(QString effectiveFontFamily READ effectiveFontFamily NOTIFY changed)
    Q_PROPERTY(bool fontMissing READ fontMissing NOTIFY changed)
  public:
    explicit LyricStyle(const QString &view, QObject *parent = nullptr);
    static bool migrate();
    QString persistenceError() const {
        return m_error;
    }
    QString effectiveFontFamily() const;
    bool fontMissing() const;
    Q_INVOKABLE void reset();
    QString fontFamily() const {
        return m_values.value(QStringLiteral("fontFamily")).toString();
    }
    void setFontFamily(QString value);
    int fontSize() const {
        return m_values.value(QStringLiteral("fontSize")).toInt();
    }
    void setFontSize(int value);
    int fontWeight() const {
        return m_values.value(QStringLiteral("fontWeight")).toInt();
    }
    void setFontWeight(int value);
    QColor activeColor() const {
        return m_values.value(QStringLiteral("activeColor")).value<QColor>();
    }
    void setActiveColor(QColor value);
    QColor inactiveColor() const {
        return m_values.value(QStringLiteral("inactiveColor")).value<QColor>();
    }
    void setInactiveColor(QColor value);
    QColor translationColor() const {
        return m_values.value(QStringLiteral("translationColor")).value<QColor>();
    }
    void setTranslationColor(QColor value);
    bool translationVisible() const {
        return m_values.value(QStringLiteral("translationVisible")).toBool();
    }
    void setTranslationVisible(bool value);
    bool shadowEnabled() const {
        return m_values.value(QStringLiteral("shadowEnabled")).toBool();
    }
    void setShadowEnabled(bool value);
    QColor shadowColor() const {
        return m_values.value(QStringLiteral("shadowColor")).value<QColor>();
    }
    void setShadowColor(QColor value);
    qreal shadowOpacity() const {
        return m_values.value(QStringLiteral("shadowOpacity")).toDouble();
    }
    void setShadowOpacity(qreal value);
    qreal shadowBlur() const {
        return m_values.value(QStringLiteral("shadowBlur")).toDouble();
    }
    void setShadowBlur(qreal value);
    qreal shadowOffsetX() const {
        return m_values.value(QStringLiteral("shadowOffsetX")).toDouble();
    }
    void setShadowOffsetX(qreal value);
    qreal shadowOffsetY() const {
        return m_values.value(QStringLiteral("shadowOffsetY")).toDouble();
    }
    void setShadowOffsetY(qreal value);
  signals:
    void changed();
    void persistenceChanged();

  private:
    static QVariantMap defaults(bool window);
    static QVariant validated(const QString &key, const QVariant &value, const QVariant &fallback);
    void set(const QString &key, const QVariant &value);
    void persist();
    const bool m_window;
    QString m_prefix;
    QVariantMap m_values;
    QString m_error;
};
} // namespace Lyrics
