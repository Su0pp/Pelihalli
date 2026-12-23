#include "appinfo.h"

#include <QFile>
#include <QList>
#include <QtEndian>

namespace {

// Reads forward through the file and never past `end`; after a bad read `ok` stays false.
struct Reader
{
    const uchar *p, *end;
    bool ok = true;

    template <typename T> T number()
    {
        if (end - p < qsizetype(sizeof(T))) {
            ok = false;
            return 0;
        }
        const T v = qFromLittleEndian<T>(p);
        p += sizeof(T);
        return v;
    }
    void skip(qsizetype n)
    {
        if (n < 0 || end - p < n)
            ok = false;
        else
            p += n;
    }
    QByteArrayView text()
    {
        const uchar *from = p;
        while (p < end && *p)
            ++p;
        if (p >= end) {
            ok = false;
            return {};
        }
        return QByteArrayView(from, p++ - from);
    }
};

struct Keys
{
    QList<QByteArrayView> table; // newer files keep the names in one table at the end
    bool useTable = false;

    QByteArrayView read(Reader &r) const
    {
        if (!useTable)
            return r.text();
        const quint32 i = r.number<quint32>();
        return i < quint32(table.size()) ? table.at(i) : QByteArrayView();
    }
};

// Looks for common/name and common/type, and stops as soon as it has both.
void readSection(Reader &r, const Keys &keys, AppInfo::App &app, bool common, int depth)
{
    while (r.ok && (app.name.isEmpty() || app.type.isEmpty())) {
        const quint8 type = r.number<quint8>();
        if (type == 8 || !r.ok) // end of section
            return;
        const QByteArrayView key = keys.read(r);
        switch (type) {
        case 0:
            if (depth > 32) {
                r.ok = false;
                return;
            }
            readSection(r, keys, app, depth == 1 && key == "common", depth + 1);
            break;
        case 1: {
            const QByteArrayView value = r.text();
            if (common && key == "name")
                app.name = QString::fromUtf8(value);
            else if (common && key == "type")
                app.type = QString::fromUtf8(value).toLower();
            break;
        }
        case 2: case 3: case 4: case 6:
            r.skip(4);
            break;
        case 7: case 10:
            r.skip(8);
            break;
        default:
            r.ok = false;
        }
    }
}

} // namespace

QHash<QString, AppInfo::App> AppInfo::load(const QString &path)
{
    QHash<QString, App> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() < 16)
        return out;
    const uchar *data = f.map(0, f.size());
    if (!data)
        return out;
    Reader r{ data, data + f.size() };

    const quint32 magic = r.number<quint32>();
    const int version = int(magic & 0xff) - 0x27 + 27; // 0x07564427, …28, …29
    if ((magic >> 8) != 0x075644 || version < 27 || version > 29)
        return out;
    r.skip(4); // universe
    Keys keys;
    if (version >= 29) {
        const qint64 at = r.number<qint64>();
        if (at < 16 || at >= f.size())
            return out;
        Reader t{ data + at, data + f.size() };
        const quint32 count = t.number<quint32>();
        for (quint32 i = 0; i < count && t.ok; ++i)
            keys.table << t.text();
        keys.useTable = true;
        r.end = data + at;
    }

    while (r.ok) {
        const quint32 id = r.number<quint32>();
        if (!id)
            break;
        const quint32 size = r.number<quint32>();
        if (!r.ok || r.end - r.p < qsizetype(size))
            break;
        Reader entry{ r.p, r.p + size };
        r.skip(size);
        // state, updated, token, SHA-1, change number, and since version 28 a second SHA-1
        entry.skip(4 + 4 + 8 + 20 + 4 + (version >= 28 ? 20 : 0));
        App app;
        readSection(entry, keys, app, false, 0);
        if (!app.name.isEmpty())
            out.insert(QString::number(id), app);
    }
    return out;
}
