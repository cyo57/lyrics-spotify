#include "providerdecode.h"
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QStringDecoder>

namespace Lyrics::ProviderDecode {
ProviderError invalid(const QString &message) {
    return {ErrorCategory::InvalidPayload, message, {}};
}

std::optional<QJsonObject> object(const QByteArray &bytes, std::optional<ProviderError> &error,
                                  const QByteArray &jsonpCallback) {
    auto json = bytes.trimmed();
    if (!jsonpCallback.isEmpty() && json.startsWith(jsonpCallback + '(')) {
        const auto ending = json.endsWith(");") ? 2 : json.endsWith(')') ? 1 : 0;
        if (!ending) {
            error = invalid(QStringLiteral("Invalid QQ JSONP envelope"));
            return {};
        }
        json = json.mid(jsonpCallback.size() + 1, json.size() - jsonpCallback.size() - 1 - ending);
    }
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString decoded = utf8(json);
    Q_UNUSED(decoded);
    if (utf8.hasError()) {
        error = invalid(QStringLiteral("Provider JSON is not UTF-8"));
        return {};
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = invalid(QStringLiteral("Provider response is not a JSON object"));
        return {};
    }
    return document.object();
}

bool status(const QJsonObject &object, int expected, std::optional<ProviderError> &error) {
    const auto code = object.value(QStringLiteral("code"));
    if (!code.isDouble() || code.toInteger(-1) != code.toDouble()) {
        error = invalid(QStringLiteral("Missing or invalid provider status"));
        return false;
    }
    if (code.toInteger() != expected) {
        error = ProviderError{code.toInteger() == 429 ? ErrorCategory::RateLimited : ErrorCategory::ProviderRejected,
                              QStringLiteral("Provider rejected request (code %1)").arg(code.toInteger()),
                              {}};
        return false;
    }
    return true;
}

QString numericId(const QJsonValue &value) {
    if (value.isString()) {
        const auto text = value.toString();
        static const QRegularExpression id(QStringLiteral("^[1-9][0-9]*$"));
        return id.match(text).hasMatch() ? text : QString();
    }
    if (value.isDouble() && value.toInteger(-1) > 0 && value.toInteger(-1) == value.toDouble())
        return QString::number(value.toInteger());
    return {};
}

QString entities(const QString &value) {
    static const QRegularExpression entity(QStringLiteral("&(#x[0-9a-fA-F]+|#[0-9]+|amp|lt|gt|quot|apos);"));
    QString result;
    qsizetype position = 0;
    auto matches = entity.globalMatch(value);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += value.mid(position, match.capturedStart() - position);
        const auto name = match.captured(1);
        if (name.startsWith(QLatin1Char('#'))) {
            bool valid = false;
            const auto codepoint = name.mid(name.startsWith(QStringLiteral("#x")) ? 2 : 1)
                                       .toUInt(&valid, name.startsWith(QStringLiteral("#x")) ? 16 : 10);
            if (valid && codepoint <= 0x10ffff && !(codepoint >= 0xd800 && codepoint <= 0xdfff)) {
                const char32_t character = codepoint;
                result += QString::fromUcs4(&character, 1);
            } else {
                result += match.captured();
            }
        } else if (name == QStringLiteral("amp"))
            result += QLatin1Char('&');
        else if (name == QStringLiteral("lt"))
            result += QLatin1Char('<');
        else if (name == QStringLiteral("gt"))
            result += QLatin1Char('>');
        else if (name == QStringLiteral("quot"))
            result += QLatin1Char('"');
        else
            result += QLatin1Char('\'');
        position = match.capturedEnd();
    }
    result += value.mid(position);
    return result;
}

std::optional<QString> base64(const QJsonValue &value, std::optional<ProviderError> &error) {
    if (!value.isString()) {
        error = invalid(QStringLiteral("QQ lyric content is not a Base64 string"));
        return {};
    }
    const auto decoded =
        QByteArray::fromBase64Encoding(value.toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) {
        error = invalid(QStringLiteral("Invalid QQ lyric Base64"));
        return {};
    }
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(decoded.decoded);
    if (decoder.hasError()) {
        error = invalid(QStringLiteral("QQ lyric content is not UTF-8"));
        return {};
    }
    return entities(text);
}

void markInstrumental(LyricDocument &document) {
    QString content = document.plainText.trimmed();
    if (document.lines.size() == 1 && document.lines[0].original.size() == 1)
        content = document.lines[0].original[0].trimmed();
    if (content == QStringLiteral("纯音乐，请欣赏") || content == QStringLiteral("纯音乐，请您欣赏") ||
        content == QStringLiteral("此歌曲为没有填词的纯音乐，请您欣赏")) {
        document.instrumental = true;
        document.lines.clear();
        document.plainText.clear();
    }
}
} // namespace Lyrics::ProviderDecode
