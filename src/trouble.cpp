#include "trouble.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

static QString tr(const char *text) { return QCoreApplication::translate("Trouble", text); }

// Which winetricks component has a Windows library that games expect to be there
static QString component(const QString &dll)
{
    static const QList<std::pair<QRegularExpression, QString>> all = [] {
        const auto re = [](const QString &s) { return QRegularExpression(u"^(?:"_s + s + u")\\.dll$"_s, QRegularExpression::CaseInsensitiveOption); };
        return QList<std::pair<QRegularExpression, QString>>{
            { re(u"(msvcp|vcruntime|concrt|vccorlib|mfc|vcomp)14\\d.*"_s), u"vcrun2022"_s },
            { re(u"(msvc[pr]|mfc|vcomp)120.*"_s), u"vcrun2013"_s },
            { re(u"(msvc[pr]|mfc|vcomp)110.*"_s), u"vcrun2012"_s },
            { re(u"(msvc[pr]|mfc|vcomp)100.*"_s), u"vcrun2010"_s },
            { re(u"(msvc[pr]|mfc|vcomp)90.*"_s), u"vcrun2008"_s },
            { re(u"(msvc[pr]|mfc)80.*"_s), u"vcrun2005"_s },
            { re(u"d3dx9_\\d+"_s), u"d3dx9"_s },
            { re(u"d3dx10.*"_s), u"d3dx10"_s },
            { re(u"d3dx11_4[23]"_s), u"d3dx11_43"_s },
            { re(u"d3dcompiler_4[37]"_s), u"d3dcompiler_47"_s },
            { re(u"xinput\\w*"_s), u"xinput"_s },
            { re(u"(xaudio2|xactengine|x3daudio)\\w*"_s), u"xact"_s },
            { re(u"(physxloader|physxcore)\\w*"_s), u"physx"_s },
            { re(u"openal32"_s), u"openal"_s },
        };
    }();
    for (const auto &[match, name] : all)
        if (match.match(dll).hasMatch())
            return name;
    return {};
}

QVariantList Trouble::look(const QByteArray &data, const Facts &facts)
{
    const QString log = QString::fromUtf8(data);
    QVariantList out;
    QSet<QString> said;
    const auto say = [&](const QString &text, const QString &about, const QString &action = {}, const QString &value = {}) {
        if (said.contains(text))
            return;
        said.insert(text);
        out << QVariantMap{ { u"text"_s, text }, { u"about"_s, about }, { u"action"_s, action }, { u"value"_s, value } };
    };
    const auto has = [&](const QString &what) { return QRegularExpression(what, QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption).match(log).hasMatch(); };

    if (facts.minecraft) {
        if (has(u"Incompatible mods? (set )?found|mods are incompatible|ModResolutionException|Missing or unsupported mandatory dependencies|requires (version|any version) .* of .*(missing|not)"_s))
            say(tr("Some mods don't fit together"), tr("Its log names them, and which mod or version they need. They're changed in its launcher."));
        if (has(u"OutOfMemoryError|insufficient memory for the Java"_s))
            say(tr("It ran out of memory"), tr("Give the instance more memory in its launcher, or use fewer mods."));
        if (has(u"UnsupportedClassVersionError|has been compiled by a more recent version of the Java"_s))
            say(tr("It needs a newer Java"), tr("Choose another one for the instance in its launcher, or let the launcher choose."));
        if (has(u"GLFW error 6554|Pixel format not accelerated|Failed to create (the )?(GLFW )?window"_s))
            say(tr("The graphics card can't be reached"), tr("Check that its driver is installed, and restart the computer if it was just updated."));
        if (static const QRegularExpression cause(u"^Description: (.+)$"_s, QRegularExpression::MultilineOption); out.isEmpty())
            if (const auto m = cause.match(log); m.hasMatch())
                say(tr("Minecraft crashed: %1").arg(m.captured(1).trimmed().left(120)), tr("The crash report says more. A mod that was just added or updated is a common cause."));
    }

    // ---- What keeps anything from starting
    for (const QString &p : facts.missing)
        say(tr("“%1” isn't installed").arg(p), tr("Its launch options start the game with it. Install it, or take it out of them."), u"options"_s);
    static const QRegularExpression notFound(u"^(?:/bin/)?(?:sh|bash|env)\\S*:(?: line)? ?\\d*:? ?[“‘'\"]?([^:\\s”’'\"]+)[”’'\"]?: (?:command not found|not found|No such file or directory)"_s, QRegularExpression::MultilineOption);
    if (const auto m = notFound.match(log); m.hasMatch() && facts.missing.isEmpty())
        say(tr("“%1” wasn't found").arg(m.captured(1).section(u'/', -1)), tr("Something in its launch options, or the game's own file, isn't there."), u"options"_s);
    if (has(u"^\\S*sh: .*Permission denied|^env: .*Permission denied"_s))
        say(tr("Its file isn't allowed to run"), tr("Files from archives and other drives can lose that. A drive that's mounted with “noexec” or NTFS may not have it at all."), u"allow"_s);
    if (has(u"Could not start dynamically linked executable|NixOS cannot run dynamically linked|cannot execute: required file not found"_s))
        say(tr("It's made for other distributions"), tr("It asks for files where this system doesn't have them. On NixOS, use Pelihalli's own package, which brings what such games need."));
    if (has(u"Exec format error"_s))
        say(tr("Its file isn't for this computer"), tr("It may be for another kind of processor or system, or be damaged."), u"check"_s);
    if (has(u"No space left on device|Disk quota exceeded"_s) || (facts.space >= 0 && facts.space < 200 * 1024 * 1024))
        say(tr("The disk is full"), tr("Games, their Windows folders and shaders need some room."), u"storage"_s);
    static const QRegularExpression library(u"error while loading shared libraries: ([^:\\s]+)"_s);
    if (const auto m = library.match(log); m.hasMatch())
        say(tr("The library %1 is missing").arg(m.captured(1)), tr("The game needs it from your system. Your package manager can tell which package has it."));
    if (has(u"version `?GLIBC(XX)?_[\\d.]+'? not found"_s))
        say(tr("The game is newer than this system"), tr("It was made for newer system libraries. With a system that's up to date, the Windows version with Proton may run instead."));

    // ---- Windows
    static const QRegularExpression dll(u"(?:import_dll|find_dll|load_dll)?\\s*Library ([\\w.+-]+\\.dll) \\(which is needed by[^)]*\\) not found"_s, QRegularExpression::CaseInsensitiveOption);
    QStringList parts, others;
    for (auto it = dll.globalMatch(log); it.hasNext();) {
        const QString name = it.next().captured(1), part = component(name);
        QStringList &to = part.isEmpty() ? others : parts;
        if (const QString what = part.isEmpty() ? name : part; !to.contains(what, Qt::CaseInsensitive))
            to << what;
    }
    if (!parts.isEmpty())
        say(tr("Windows components are missing"), tr("The game asked for libraries that aren't in its Windows folder. Installing %1 adds them.").arg(parts.join(u", "_s)), u"components"_s, parts.join(u' '));
    if (!others.isEmpty() && parts.isEmpty())
        say(tr("%1 is missing").arg(others.first(std::min<qsizetype>(3, others.size())).join(u", "_s)), tr("The game brings libraries like these itself, so some of its files may be gone."), u"check"_s);
    if (has(u"could not load kernel32\\.dll|wine: failed to (open|load|start)|failed to initialize the prefix|version mismatch \\d+/\\d+|is not owned by you|is a 32-bit installation"_s))
        say(tr("Its Windows folder may be damaged"), tr("Another Proton version often puts it right, as it goes through the folder when it starts."), u"proton"_s);
    if (has(u"mscoree|CLR error|Wine Mono is not installed"_s) && has(u"Wine Mono is not installed|CLR error"_s))
        say(tr("It needs Microsoft's .NET"), tr("Proton's stand-in for it isn't enough for every game."), u"components"_s, u"dotnet48"_s);

    // ---- Graphics
    if (has(u"No adapters found|VK_ERROR_INCOMPATIBLE_DRIVER|vkCreateInstance failed|Failed to create Vulkan instance|DxvkInstance: Failed|no vulkan (devices|driver)|Found no drivers"_s))
        say(tr("The graphics card can't be reached through Vulkan"), tr("Check that its Vulkan driver is installed, also the 32-bit one, and restart the computer if the driver was just updated."));
    else if (has(u"DXVK.*(requires|not supported)|Skipping:? .*(adapter|Vulkan 1\\.\\d)|D3D12CreateDevice.*fail|vkd3d.*(feature level|not supported|requires)|Feature level .* not supported|DirectX 12 is not supported"_s))
        say(tr("The graphics card or its driver lacks something"), tr("The game asks for more than they offer. An older Proton version may ask for less, and some games can use DirectX 11 with an option such as -dx11."), u"proton"_s);
    if (has(u"VK_ERROR_OUT_OF_DEVICE_MEMORY|out of video memory|E_OUTOFMEMORY"_s))
        say(tr("The graphics card ran out of memory"), tr("Close other programs that use it, and lower the game's texture quality if you get that far."));
    if (facts.gamescope && has(u"gamescope.*(fail|error|abort)|\\[gamescope\\].*(fail|error)|wlserver.*fail"_s))
        say(tr("Gamescope had a problem"), tr("Try another window for it, or the game without it."), u"options"_s);

    // ---- Around the game
    if (has(u"SteamAPI_Init(\\(\\)|Ex)?( failed|: SteamAPI_IsSteamRunning\\(\\) did not)|\\[S_API FAIL\\]|Unable to initialize SteamAPI"_s) && !facts.steam)
        say(tr("It looks for Steam"), tr("This copy of the game wants Steam to be open."), u"steam"_s);
    if (facts.antiCheat == "denied"_L1 || facts.antiCheat == "broken"_L1)
        say(tr("Its anti-cheat doesn't work on Linux"), tr("That's what others report. The game may start and still not let you play online."));
    if (facts.tier == "borked"_L1)
        say(tr("It doesn't run for others on Linux either"), tr("ProtonDB rates it “borked”. Its page there may have something that helps."));
    if (facts.mods)
        say(tr("Its mods are on"), tr("One of them may not fit the game's version. Switch them off once to see."), u"mods"_s);
    if (out.isEmpty() && has(u"Unhandled exception|page fault on|Segmentation fault|SIGSEGV|core dumped"_s))
        say(tr("The game crashed"), facts.windows ? tr("Nothing says why. Another Proton version is worth trying first.") : tr("Nothing says why. Damaged files are a common cause."), facts.windows ? u"proton"_s : u"check"_s);
    return out;
}

QStringList Trouble::excerpt(const QByteArray &log, int lines)
{
    static const QRegularExpression noise(u"\\b(fixme|trace):|pressure-vessel|^\\s*$|ProtonFixes\\[\\d+\\] INFO|umu.*(INFO|DEBUG):|Gtk-WARNING|^ERROR: ld\\.so: object .*gameoverlayrenderer"_s);
    QStringList out;
    for (const QByteArray &l : log.split('\n')) {
        const QString line = QString::fromUtf8(l).remove(QRegularExpression(u"\\x1b\\[[0-9;]*[A-Za-z]"_s)).trimmed();
        if (!noise.match(line).hasMatch() && (out.isEmpty() || out.last() != line))
            out << line.left(400);
    }
    return out.mid(std::max<qsizetype>(0, out.size() - lines));
}

QByteArray Trouble::read(const QString &file, qint64 most)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    if (f.size() <= most)
        return f.readAll();
    QByteArray out = f.read(most / 4) + '\n';
    f.seek(f.size() - most * 3 / 4);
    return out + f.readAll();
}

QStringList Trouble::missing(const QString &options)
{
    static const QRegularExpression variable(u"^[A-Za-z_]\\w*="_s);
    const qsizetype at = options.indexOf("%command%"_L1);
    if (at <= 0)
        return {};
    // Only the first can be told from its arguments
    static const QRegularExpression word(u"(?:[^\\s\"']|\"[^\"]*\"|'[^']*')+"_s);
    for (auto it = word.globalMatch(options.left(at)); it.hasNext();) {
        const QString w = it.next().captured();
        if (variable.match(w).hasMatch() || w == "env"_L1)
            continue;
        if (w.contains(u'$') || w.contains(u'"') || w.contains(u'\'') || w.startsWith(u'~') || w.contains(u'(') || w.contains(u';'))
            return {}; // for the shell to work out
        const bool there = w.contains(u'/') ? QFileInfo(w).isExecutable() : !QStandardPaths::findExecutable(w).isEmpty();
        static const QStringList builtin{ u"exec"_s, u"cd"_s, u"export"_s, u"eval"_s, u"unset"_s, u"ulimit"_s, u"."_s, u"source"_s };
        return there || builtin.contains(w) ? QStringList() : QStringList{ w };
    }
    return {};
}
