#pragma once

#include <QDate>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace equilorien::application {
class Workspace;
}
namespace equilorien::desktop {
class ApplicationWorkspaceFacade;
}

namespace equilorien::demo {

struct SeedResult {
    bool ok = false;
    QString error;
    QJsonObject summary;
};

// Every persona is synthetic and deterministic: fixed text, fixed anchor date
// and offsets from it, no personal data. A running workspace must already be
// open on an empty database.
[[nodiscard]] SeedResult seedDataset(const QString &name,
                                     desktop::ApplicationWorkspaceFacade &facade,
                                     application::Workspace &workspace,
                                     const QDate &anchor);

[[nodiscard]] QStringList datasetNames();

} // namespace equilorien::demo
