#pragma once

#include <QString>
#include <QVariantMap>

// Reads the plain kind of YAML that Lutris and Bottles write: nested maps, lists, quoted and
// wrapped text. Values stay text ("true", "5"). Not for YAML in general.
namespace Yaml {
QVariantMap parse(const QString &text);
QVariantMap read(const QString &path);
}
