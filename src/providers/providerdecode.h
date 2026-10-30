#pragma once

#include "domain/types.h"
#include <QJsonObject>

namespace Lyrics::ProviderDecode {
ProviderError invalid(const QString &message);
std::optional<QJsonObject> object(const QByteArray &bytes, std::optional<ProviderError> &error,
                                  const QByteArray &jsonpCallback = {});
bool status(const QJsonObject &object, int expected, std::optional<ProviderError> &error);
QString numericId(const QJsonValue &value);
std::optional<QString> base64(const QJsonValue &value, std::optional<ProviderError> &error);
QString entities(const QString &value);
void markInstrumental(LyricDocument &document);
} // namespace Lyrics::ProviderDecode
