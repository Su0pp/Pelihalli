#include "shortcuts.h"
#include "library.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

Shortcuts::Shortcuts(const GameModel *games, QObject *parent) : QObject(parent), m_games(games)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(3000);
    connect(&m_soon, &QTimer::timeout, this, &Shortcuts::sync);
}

QString Shortcuts::menuFolder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications"_L1; }

QString Shortcuts::fileFor(const QString &folder, const QString &id)
{
    QString safe;
    for (const QChar c : id)
        safe += c.isLetterOrNumber() && c.unicode() < 128 ? c : u'-';
    return folder + "/pelihalli-"_L1 + safe + ".desktop"_L1;
}

bool Shortcuts::isAutomatic(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) && f.readAll().contains("\nX-Pelihalli-Automatic=true\n");
}

// By its name when that leads here, so the entries go on working after an update
QString Shortcuts::program()
{
    const QString own = QCoreApplication::applicationFilePath(), found = QStandardPaths::findExecutable(u"pelihalli"_s);
    return !found.isEmpty() && QFileInfo(found).canonicalFilePath() == QFileInfo(own).canonicalFilePath() ? u"pelihalli"_s : own;
}

QByteArray Shortcuts::entry(const Game &g, const QString &program, const QString &icon, bool automatic)
{
    const auto text = [](QString s) { return s.simplified().replace(u'\\', "\\\\"_L1); };
    // Quoted for the Exec line, and then once more as any text in the file; "%" is special there too
    const auto argument = [](const QString &s) {
        QString out;
        for (const QChar c : s) {
            if (c == u'"' || c == u'`' || c == u'$' || c == u'\\')
                out += u'\\';
            out += c;
            if (c == u'%')
                out += c;
        }
        return u'"' + out.replace(u'\\', "\\\\"_L1) + u'"';
    };
    QString out = "[Desktop Entry]\nType=Application\nName="_L1 + text(g.name) + "\nComment="_L1 + tr("Play it with Pelihalli") + "\nExec="_L1 + (program.contains(u'/') ? argument(program) : program)
        + " --play "_L1 + argument(g.id) + "\nIcon="_L1 + (icon.isEmpty() ? u"pelihalli"_s : text(icon)) + "\nTerminal=false\nCategories=Game;\nStartupNotify=false\nX-Pelihalli-Game="_L1 + text(g.id) + u'\n';
    if (automatic)
        out += "X-Pelihalli-Automatic=true\n"_L1;
    return out.toUtf8();
}

// A square of the cover, as menus want
QString Shortcuts::iconFor(const Game &g) const
{
    const QString cover = m_games->art(g, u"cover");
    if (cover.isEmpty() || !QFileInfo::exists(cover))
        return {};
    const QString file = Stores::dataFolder(u"icons"_s) + u'/' + QFileInfo(fileFor(u"/x"_s, g.id)).completeBaseName() + ".png"_L1;
    if (QFileInfo(file).lastModified() >= QFileInfo(cover).lastModified() && QFileInfo::exists(file))
        return file;
    const QImage image(cover);
    if (image.isNull())
        return {};
    const int side = std::min(image.width(), image.height());
    // A little above the middle, where covers have their title or a face
    const QImage square = image.copy((image.width() - side) / 2, (image.height() - side) / 3, side, side).scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage out(256, 256, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;
    shape.addRoundedRect(QRectF(8, 8, 240, 240), 56, 56);
    p.setClipPath(shape);
    p.drawImage(QRectF(8, 8, 240, 240), square);
    p.end();
    QDir().mkpath(QFileInfo(file).path());
    return out.save(file) ? file : QString();
}

bool Shortcuts::write(const QString &file, const Game &g, bool automatic) const
{
    const QByteArray content = entry(g, program(), iconFor(g), automatic);
    if (QFile old(file); old.open(QIODevice::ReadOnly) && old.readAll() == content)
        return true;
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly) || f.write(content) != content.size() || !f.commit())
        return false;
    // Desktops only start files that are marked as programs
    return QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ReadOther);
}

bool Shortcuts::all() const { return QSettings().value(u"menuEntries"_s, false).toBool(); }

void Shortcuts::setAll(bool on)
{
    QSettings().setValue(u"menuEntries"_s, on);
    sync();
}

QVariantMap Shortcuts::state(const QString &id, int) const
{
    const QString menu = fileFor(menuFolder(), id);
    return { { u"menu"_s, QFileInfo::exists(menu) && !isAutomatic(menu) },
             { u"desktop"_s, QFileInfo::exists(fileFor(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), id)) } };
}

void Shortcuts::set(const QString &id, const QString &where, bool on)
{
    const Game *g = m_games->find(id);
    if (!g)
        return;
    const QString file = fileFor(where == "desktop"_L1 ? QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) : menuFolder(), id);
    if (!on)
        QFile::remove(file);
    else if (!write(file, *g, false))
        emit failed(tr("%1 couldn't be written.").arg(file));
    else
        emit message(where == "desktop"_L1 ? tr("%1 is on the desktop now.").arg(g->name) : tr("%1 is in the app menu now.").arg(g->name));
    sync();
}

void Shortcuts::sync()
{
    const QString folder = menuFolder();
    QSet<QString> wanted;
    if (all()) {
        // Steam can make entries of its own; two for one game would only be confusing
        QSet<QString> steams;
        for (const QString &f : QDir(folder).entryList({ u"*.desktop"_s }, QDir::Files)) {
            QFile file(folder + u'/' + f);
            if (!f.startsWith("pelihalli-"_L1) && file.size() < 65536 && file.open(QIODevice::ReadOnly))
                if (const QByteArray text = file.readAll(); text.contains("steam://rungameid/"))
                    steams.insert(QString::fromUtf8(text.mid(text.indexOf("steam://rungameid/") + 18)).section(QRegularExpression(u"\\D"_s), 0, 0));
        }
        QSet<QString> seen;
        for (const Game &g : m_games->games()) {
            if (!g.installed || g.hidden || g.kind != "game"_L1 || g.isLauncher() || Steam::isTool(g.sourceId, g.name) || (g.source == "steam"_L1 && steams.contains(g.sourceId)))
                continue;
            // One for a game that's here from several stores: the copy that's played
            const Game *lead = m_games->find(m_games->lead(g.id));
            const Game &one = lead && lead->installed ? *lead : g;
            if (seen.contains(m_games->lead(g.id)))
                continue;
            seen.insert(m_games->lead(g.id));
            const QString file = fileFor(folder, one.id);
            wanted.insert(QFileInfo(file).fileName());
            if (!QFileInfo::exists(file) || isAutomatic(file))
                write(file, one, true);
        }
    }
    for (const QString &where : { folder, QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) })
        for (const QString &f : QDir(where).entryList({ u"pelihalli-*.desktop"_s }, QDir::Files)) {
            const QString file = where + u'/' + f;
            QFile text(file);
            if (!text.open(QIODevice::ReadOnly))
                continue;
            const QByteArray content = text.readAll();
            const qsizetype at = content.indexOf("\nX-Pelihalli-Game=");
            if (at < 0)
                continue;
            const QString id = QString::fromUtf8(content.mid(at + 18, content.indexOf('\n', at + 18) - at - 18));
            // One made by hand stays while the game is in the library, installed or not
            if (content.contains("\nX-Pelihalli-Automatic=true\n") ? !wanted.contains(f) : !m_games->find(id))
                QFile::remove(file);
        }
    ++m_revision;
    emit changed();
}
