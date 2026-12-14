#pragma once

#include <QJsonArray>
#include <QString>

namespace DocumentExporter {

bool exportDocuments(const QJsonArray& documents,
                     const QString& format,
                     const QString& outputPath,
                     QString* errorOut = nullptr);

} // namespace DocumentExporter
