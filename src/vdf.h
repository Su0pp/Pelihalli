#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <utility>

// Valve's text KeyValues format, used by Steam's .vdf and .acf files.
// Names are matched without regard to case, because Steam itself isn't consistent
// ("apps" in one version, "Apps" in another).
struct Vdf
{
    QString name;
    QString value;        // empty for a section
    QList<Vdf> children;  // empty for a plain value

    // The child with this name, or an empty node when there is none, so lookups can be chained.
    const Vdf &operator[](QStringView key) const &;
    // Of a temporary, a copy: a reference into it would outlive it, as in `for (… : load(path)[key].children)`
    Vdf operator[](QStringView key) && { return std::as_const(*this)[key]; }
    bool isNull() const { return name.isEmpty() && children.isEmpty(); }
    qint64 number(QStringView key) const { return (*this)[key].value.toLongLong(); }
    QString text(QStringView key) const { return (*this)[key].value; }

    // The returned node holds the file's top-level entries. Broken input gives what could be read.
    static Vdf parse(const QByteArray &data);
    static Vdf load(const QString &path);
    static bool whole(const QByteArray &data); // every section that's opened is closed as well
    // Puts a value at `path` in the text form and leaves every other byte as it is. What's missing on the way is
    // added, but only inside the first `known` sections, which have to be there. False when they aren't.
    static bool put(QByteArray &data, const QStringList &path, qsizetype known, const QString &value);
    // The binary form, as in Steam's appcache/stats. Numbers become text.
    static Vdf parseBinary(const QByteArray &data);
    static Vdf loadBinary(const QString &path);
};
