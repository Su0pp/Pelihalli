#include "calibration.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

static QString mappingFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/pelihalli/controllers.txt"_L1;
}

QStringList Calibration::saved()
{
    QFile f(mappingFile());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll()).split(u'\n', Qt::SkipEmptyParts);
}

bool Calibration::save(const QString &guid, const QString &mapping)
{
    QStringList all = saved();
    all.removeIf([&](const QString &m) { return m.startsWith(guid + u','); });
    if (!mapping.isEmpty())
        all << mapping;
    QDir().mkpath(QFileInfo(mappingFile()).path());
    QSaveFile f(mappingFile());
    return f.open(QIODevice::WriteOnly) && f.write(all.join(u'\n').toUtf8() + '\n') > 0 && f.commit();
}

const QList<Calibration::Step> &Calibration::steps()
{
    static const QList<Step> all{
        { "a", false }, { "b", false }, { "x", false }, { "y", false },
        { "dpup", false }, { "dpdown", false }, { "dpleft", false }, { "dpright", false },
        { "leftshoulder", false }, { "rightshoulder", false }, { "lefttrigger", false }, { "righttrigger", false },
        { "back", false }, { "start", false }, { "guide", false }, { "leftstick", false }, { "rightstick", false },
        { "leftx", true }, { "lefty", true }, { "rightx", true }, { "righty", true },
    };
    return all;
}

void Calibration::begin(const QList<int> &rest)
{
    *this = {};
    m_rest = rest;
}

void Calibration::button(int index, bool down, qint64 now)
{
    const QString source = u'b' + QString::number(index);
    down ? press(source, now) : letGo(source);
}

void Calibration::hat(int index, int value, qint64 now)
{
    const int before = m_hats.value(index);
    if (value == before)
        return;
    m_hats[index] = value;
    if (before)
        letGo(u"h%1.%2"_s.arg(index).arg(before));
    // Only straight directions; diagonals happen on the way to one
    if (value == 1 || value == 2 || value == 4 || value == 8)
        press(u"h%1.%2"_s.arg(index).arg(value), now);
    else
        m_hats[index] = 0;
}

// How SDL writes a push of this axis. Triggers that rest at one end use the whole axis,
// ones that rest in the middle only half; "~" turns an axis around.
QString Calibration::axisSource(int index, bool positive, bool stick) const
{
    const QString a = u'a' + QString::number(index);
    if (stick)
        return positive ? a : a + u'~';
    const int rest = m_rest.value(index);
    if (std::abs(rest) > 20000)
        return rest < 0 ? a : a + u'~';
    return (positive ? u'+' : u'-') + a;
}

void Calibration::axis(int index, int value, qint64 now)
{
    m_values[index] = value;
    const int off = value - m_rest.value(index);
    const int before = m_axes.value(index);
    const bool stick = !done() && steps().at(m_step).stick;
    if (!before && std::abs(off) > 20000) {
        m_axes[index] = off > 0 ? 1 : -1;
        press(axisSource(index, off > 0, stick), now);
    } else if (before && std::abs(off) < 9000) {
        m_axes[index] = 0;
        letGo(axisSource(index, before > 0, stick));
    }
}

void Calibration::press(const QString &source, qint64 now)
{
    if (done())
        return;
    if (m_active.isEmpty()) {
        m_since = now;
        m_seen.clear();
        m_skipped = false;
    }
    if (!m_active.contains(source))
        m_active << source;
    if (!m_seen.contains(source))
        m_seen << source;
}

void Calibration::letGo(const QString &source)
{
    if (!m_active.removeOne(source) || !m_active.isEmpty())
        return;
    if (!m_skipped)
        finish();
}

double Calibration::holding(qint64 now) const
{
    if (m_active.isEmpty() || m_skipped || done())
        return 0;
    return std::clamp(double(now - m_since) / holdMs, 0.0, 1.0);
}

void Calibration::tick(qint64 now)
{
    if (m_skipped && !m_active.isEmpty() && now - m_since > stuckMs) {
        for (auto it = m_axes.begin(); it != m_axes.end(); ++it) {
            if (*it && it.key() < m_rest.size())
                m_rest[it.key()] = m_values.value(it.key());
            *it = 0;
        }
        m_active.clear();
        return;
    }
    if (m_active.isEmpty() || m_skipped || done() || now - m_since < holdMs)
        return;
    m_skipped = true; // until everything is let go
    const QString key = QString::fromLatin1(steps().at(m_step).key);
    if (key == "a"_L1 || key == "b"_L1) {
        m_note = u"needed"_s;
        return;
    }
    m_note.clear();
    m_map.remove(key);
    ++m_step;
}

void Calibration::back()
{
    if (m_step == 0)
        return;
    --m_step;
    m_map.remove(QString::fromLatin1(steps().at(m_step).key));
    m_note.clear();
    m_active.clear();
}

void Calibration::finish()
{
    const Step step = steps().at(m_step);
    const QString key = QString::fromLatin1(step.key);
    const bool trigger = key.endsWith("trigger"_L1);
    auto isAxis = [](const QString &s) { return s.contains(u'a'); };
    // A trigger's axis says more than its button; for anything else the button is meant
    QString pick;
    for (const QString &s : std::as_const(m_seen))
        if (isAxis(s) == (step.stick || trigger) && pick.isEmpty())
            pick = s;
    if (pick.isEmpty()) {
        if (step.stick) {
            m_note = u"stick"_s;
            return;
        }
        pick = m_seen.value(0);
    }
    if (pick.isEmpty())
        return;
    for (auto it = m_map.cbegin(); it != m_map.cend(); ++it) {
        QString used = *it, now = pick;
        if (step.stick) { // either end of a stick is the same axis
            used.remove(u'~');
            now.remove(u'~');
        }
        if (used == now) {
            m_note = u"used:"_s + it.key();
            return;
        }
    }
    m_note.clear();
    m_map.insert(key, pick);
    ++m_step;
}

QString Calibration::mapping(const QString &guid, const QString &name) const
{
    QString clean = name;
    clean.replace(u',', u' ');
    QString out = guid + u',' + clean + u',';
    for (const Step &s : steps()) {
        const QString key = QString::fromLatin1(s.key);
        if (m_map.contains(key))
            out += key + u':' + m_map.value(key) + u',';
    }
    return out + "platform:Linux,"_L1;
}
