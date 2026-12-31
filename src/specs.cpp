#include "specs.h"

#include "performance.h"
#include "host.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTextDocumentFragment>

#include <cmath>

using namespace Qt::StringLiterals;

namespace {

QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString plain(const QString &html) { return QTextDocumentFragment::fromHtml(html).toPlainText().simplified(); }

// The same thing has many names
QString keyOf(const QString &label)
{
    static const std::pair<const char *, QRegularExpression> known[] = {
        { "os", QRegularExpression(u"^(os|operating system)( version)?$"_s) },
        { "processor", QRegularExpression(u"^(processor|cpu)$"_s) },
        { "memory", QRegularExpression(u"^((system )?(memory|ram))$"_s) },
        { "graphics", QRegularExpression(u"^(graphics|video|gpu)( card)?$"_s) },
        { "directx", QRegularExpression(u"^directx( version)?$"_s) },
        { "storage", QRegularExpression(u"^(storage|hard (disk|drive)( space)?|hdd|disk space)$"_s) },
        { "network", QRegularExpression(u"^network$"_s) },
        { "sound", QRegularExpression(u"^sound( card)?$"_s) },
        { "vr", QRegularExpression(u"^vr support$"_s) },
        { "notes", QRegularExpression(u"^additional( notes)?$"_s) },
    };
    const QString l = label.toLower().remove(u'®').remove(u'™').simplified();
    for (const auto &[key, names] : known)
        if (names.match(l).hasMatch())
            return QLatin1String(key);
    return label;
}

QString nameOf(const QString &key)
{
    if (key == "os"_L1) return Specs::tr("System");
    if (key == "processor"_L1) return Specs::tr("Processor");
    if (key == "memory"_L1) return Specs::tr("Memory");
    if (key == "graphics"_L1) return Specs::tr("Graphics");
    if (key == "directx"_L1) return u"DirectX"_s;
    if (key == "storage"_L1) return Specs::tr("Storage");
    if (key == "network"_L1) return Specs::tr("Network");
    if (key == "sound"_L1) return Specs::tr("Sound");
    if (key == "vr"_L1) return u"VR"_s;
    if (key == "notes"_L1) return Specs::tr("Notes");
    return key;
}

QJsonArray rows(QString html)
{
    static const QRegularExpression item(u"</?(li|ul|ol|p|h\\d|div)\\b[^>]*>"_s, QRegularExpression::CaseInsensitiveOption),
        line(u"<br\\b[^>]*>"_s, QRegularExpression::CaseInsensitiveOption),
        labelled(u"^\\s*<(strong|b)\\b[^>]*>([^<]{1,60})</\\1>(.*)$"_s, QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption),
        ends(u"[\\s:*]+$"_s), starts(u"^[\\s:*]+"_s);
    QJsonArray out;
    html.replace(item, u"\n"_s);
    // What's on several lines of one point belongs together
    for (const QString &point : html.split(u'\n')) {
        bool within = false;
        for (const QString &part : QString(point).replace(line, u"\x01"_s).split(u'\x01')) {
            const auto m = labelled.match(part);
            QString label = plain(m.captured(2)).remove(ends).remove(starts), text = plain(m.hasMatch() ? m.captured(3) : part).remove(QRegularExpression(u"^[\\s:]+"_s));
            if (label.compare("minimum"_L1, Qt::CaseInsensitive) == 0 || label.compare("recommended"_L1, Qt::CaseInsensitive) == 0)
                label.clear();
            // Every game says these, and no computer that runs this lacks it
            if (text.isEmpty() || text.startsWith("Requires a 64-bit"_L1) || text.contains("Steam Client will only support"_L1))
                continue;
            if (within && label.isEmpty()) {
                const QJsonArray last = out.last().toArray();
                out.removeLast();
                out << QJsonArray{ last.at(0), QString(last.at(1).toString() + u'\n' + text) };
                continue;
            }
            out << QJsonArray{ keyOf(label), text };
            within = !label.isEmpty();
        }
    }
    return out;
}

// "8 GB RAM" → 8; 0 when there's no such number
double gigabytes(const QString &text)
{
    static const QRegularExpression size(u"(\\d+(?:[.,]\\d+)?)\\s*(TB|GB|MB)\\b"_s, QRegularExpression::CaseInsensitiveOption);
    const auto m = size.match(text);
    if (!m.hasMatch())
        return 0;
    const double v = m.captured(1).replace(u',', u'.').toDouble();
    const QString unit = m.captured(2).toUpper();
    return unit == "TB"_L1 ? v * 1000 : unit == "MB"_L1 ? v / 1000 : v;
}

// What a graphics card is called, from the list of all of them that every distribution has
QString cardName(const QString &root, const QByteArray &vendor, const QByteArray &device)
{
    for (const QString &path : { root + "/usr/share/hwdata/pci.ids"_L1, root + "/usr/share/misc/pci.ids"_L1, root + "/usr/share/pci.ids"_L1, Host::named("PELIHALLI_PCI_IDS") }) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        bool there = false;
        while (!f.atEnd()) {
            const QByteArray l = f.readLine();
            if (l.startsWith('#') || l.trimmed().isEmpty() || l.startsWith("\t\t"))
                continue;
            if (l[0] != '\t') {
                if (there)
                    break;
                there = l.startsWith(vendor + ' ');
            } else if (there && l.startsWith('\t' + device + ' ')) {
                const QString name = QString::fromUtf8(l.mid(device.size() + 1)).trimmed();
                const qsizetype a = name.indexOf(u'['), b = name.lastIndexOf(u']'); // "GM107GLM [Quadro M1200 Mobile]"
                return a >= 0 && b > a ? name.mid(a + 1, b - a - 1) : name;
            }
        }
    }
    return {};
}

} // namespace

QJsonObject Specs::parse(const QJsonObject &app)
{
    static const QRegularExpression better(u"<(strong|b)\\b[^>]*>\\s*Recommended\\s*:?\\s*</\\1>"_s, QRegularExpression::CaseInsensitiveOption);
    QJsonObject out;
    for (const auto &[system, field] : { std::pair("windows"_L1, "pc_requirements"_L1), std::pair("linux"_L1, "linux_requirements"_L1) }) {
        const QJsonObject o = app.value(field).toObject(); // an empty list when there are none
        QString least = o.value("minimum"_L1).toString(), good = o.value("recommended"_L1).toString();
        // Old games have both in one
        if (const auto m = better.match(least); m.hasMatch()) {
            if (good.isEmpty())
                good = least.mid(m.capturedEnd());
            least.truncate(m.capturedStart());
        }
        QJsonObject both;
        if (const QJsonArray r = rows(least); !r.isEmpty())
            both.insert("minimum"_L1, r);
        if (const QJsonArray r = rows(good); !r.isEmpty())
            both.insert("recommended"_L1, r);
        if (!both.isEmpty())
            out.insert(system, both);
    }
    return out;
}

QVariantMap Specs::hardware(const QString &root)
{
    QVariantMap out;
    for (const QByteArray &l : contents(root + "/etc/os-release"_L1).split('\n'))
        if (l.startsWith("PRETTY_NAME="))
            out[u"os"_s] = QString::fromUtf8(l.mid(12)).remove(u'"').trimmed();
    for (const QByteArray &l : contents(root + "/proc/cpuinfo"_L1).split('\n'))
        if (l.startsWith("model name")) {
            static const QRegularExpression noise(u"\\((R|TM|tm)\\)|\\bCPU\\b|\\b\\d+-Core Processor\\b"_s);
            out[u"processor"_s] = QString::fromUtf8(l.mid(l.indexOf(':') + 1)).remove(noise).simplified();
            break;
        }
    for (const QByteArray &l : contents(root + "/proc/meminfo"_L1).split('\n'))
        if (l.startsWith("MemTotal:"))
            out[u"memory"_s] = std::ceil(l.mid(9).simplified().split(' ').first().toDouble() / 1024 / 1024); // some of it is the system's

    // The one that games use: NVIDIA's or AMD's before Intel's, then the one with more memory
    const QDir cards(root + "/sys/class/drm"_L1);
    double best = -1;
    for (const QString &c : cards.entryList({ u"card?"_s }, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString at = cards.filePath(c) + "/device/"_L1;
        const QByteArray vendor = contents(at + "vendor"_L1).trimmed().mid(2), device = contents(at + "device"_L1).trimmed().mid(2);
        const QString maker = vendor == "10de" ? u"NVIDIA"_s : vendor == "1002" ? u"AMD"_s : vendor == "8086" ? u"Intel"_s : QString();
        const double memory = contents(at + "mem_info_vram_total"_L1).trimmed().toDouble() / 1024 / 1024 / 1024;
        const double rank = (vendor == "10de" ? 2000 : vendor == "1002" ? 1000 : 0) + memory;
        if (device.isEmpty() || rank <= best)
            continue;
        QString name = cardName(root, vendor, device);
        if (name.isEmpty() && vendor == "10de") {
            const QDir gpus(root + "/proc/driver/nvidia/gpus"_L1);
            for (const QString &g : gpus.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                for (const QByteArray &l : contents(gpus.filePath(g) + "/information"_L1).split('\n'))
                    if (name.isEmpty() && l.startsWith("Model:"))
                        name = QString::fromUtf8(l.mid(6)).trimmed();
        }
        best = rank;
        out[u"graphics"_s] = name.startsWith(maker, Qt::CaseInsensitive) ? name : QString(maker + u' ' + name).trimmed();
        out.remove(u"vram"_s);
        if (memory > 0)
            out[u"vram"_s] = memory;
    }
    if (best >= 2000 && root.isEmpty()) {
        const QVariantMap n = Performance::nvidia();
        if (n.contains(u"vramTotal"_s))
            out[u"vram"_s] = n[u"vramTotal"_s];
    }
    return out;
}

void Specs::look()
{
    if (m_pool.activeThreadCount())
        return;
    m_pool.start([this, places = folders ? folders() : QStringList(), known = m_computer] {
        QVariantMap found = known.isEmpty() ? hardware({}) : known;
        qint64 most = 0;
        for (const QString &p : places)
            most = qMax(most, QStorageInfo(p).bytesAvailable());
        found[u"free"_s] = most;
        QMetaObject::invokeMethod(this, [this, found] {
            m_computer = found;
            emit changed();
        });
    });
}

QVariantList Specs::table(const QVariantMap &needs, const QVariantMap &pc, bool installed)
{
    struct Row { QString key, least, good; };
    QList<Row> all;
    for (const auto &[name, text] : { std::pair("minimum"_L1, &Row::least), std::pair("recommended"_L1, &Row::good) })
        for (const QVariant &v : needs.value(name).toList()) {
            const QVariantList pair = v.toList();
            const QString key = pair.value(0).toString();
            auto it = std::find_if(all.begin(), all.end(), [&](const Row &r) { return r.key == key; });
            if (it == all.end())
                it = all.insert(all.end(), Row{ key, {}, {} });
            (*it).*text += (((*it).*text).isEmpty() ? QString() : u"\n"_s) + pair.value(1).toString();
        }
    // Loose remarks go last
    std::stable_partition(all.begin(), all.end(), [](const Row &r) { return !r.key.isEmpty() && r.key != "notes"_L1; });

    QVariantList out;
    for (const Row &r : std::as_const(all)) {
        QString own, state;
        double have = 0;
        if (r.key == "os"_L1 || r.key == "processor"_L1) {
            own = pc.value(r.key).toString();
        } else if (r.key == "graphics"_L1) {
            own = pc.value(r.key).toString();
            if (const double v = pc.value(u"vram"_s).toDouble(); !own.isEmpty() && v >= 0.5)
                own += u'\n' + tr("%1 GB of memory").arg(qRound(v));
        } else if (r.key == "memory"_L1) {
            have = pc.value(r.key).toDouble();
            own = have > 0 ? tr("%1 GB").arg(have) : QString();
        } else if (r.key == "storage"_L1 && installed) {
            own = tr("Installed");
            state = u"enough"_s;
        } else if (r.key == "storage"_L1) {
            have = pc.value(u"free"_s).toDouble() / 1e9;
            own = have > 0 ? tr("%1 free").arg(QLocale().formattedDataSize(qint64(have * 1e9), 0, QLocale::DataSizeSIFormat)) : QString();
        }
        if (have > 0 && state.isEmpty()) {
            const double least = gigabytes(r.least), good = gigabytes(r.good);
            if (least > 0 || good > 0)
                state = have < least ? u"short"_s : have < good ? u"minimum"_s : u"enough"_s;
        }
        out << QVariantMap{ { u"label"_s, nameOf(r.key) }, { u"minimum"_s, r.least }, { u"recommended"_s, r.good }, { u"own"_s, own }, { u"state"_s, state } };
    }
    return out;
}
