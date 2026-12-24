#include "emulators.h"
#include "importer.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTextStream>
#include <QThreadPool>
#include <QtEndian>

#include <algorithm>

using namespace Qt::StringLiterals;

struct Emulators::Program
{
    QString id, name, flatpak;
    QStringList names;     // of the regular program
    QStringList arguments; // "%file%" is the game, "%core%" RetroArch's core
    bool savesBeside;      // keeps saves next to the games, so it has to be able to write there
};

const QList<Emulators::Program> &Emulators::programs()
{
    static const QList<Program> all{
        { u"retroarch"_s, u"RetroArch"_s, u"org.libretro.RetroArch"_s, { u"retroarch"_s }, { u"-f"_s, u"-L"_s, u"%core%"_s, u"%file%"_s }, true },
        { u"dolphin"_s, u"Dolphin"_s, u"org.DolphinEmu.dolphin-emu"_s, { u"dolphin-emu"_s }, { u"-b"_s, u"-C"_s, u"Dolphin.Display.Fullscreen=True"_s, u"-e"_s, u"%file%"_s }, false },
        { u"eden"_s, u"Eden"_s, u"dev.eden_emu.eden"_s, { u"eden"_s }, { u"-f"_s, u"-g"_s, u"%file%"_s }, false },
        { u"melonds"_s, u"melonDS"_s, u"net.kuribo64.melonDS"_s, { u"melonDS"_s, u"melonds"_s }, { u"-f"_s, u"%file%"_s }, true },
        { u"mgba"_s, u"mGBA"_s, u"io.mgba.mGBA"_s, { u"mgba-qt"_s, u"mgba"_s }, { u"-f"_s, u"%file%"_s }, true },
        { u"pcsx2"_s, u"PCSX2"_s, u"net.pcsx2.PCSX2"_s, { u"pcsx2-qt"_s, u"pcsx2"_s }, { u"-batch"_s, u"-fullscreen"_s, u"--"_s, u"%file%"_s }, false },
        { u"ppsspp"_s, u"PPSSPP"_s, u"org.ppsspp.PPSSPP"_s, { u"PPSSPPSDL"_s, u"PPSSPPQt"_s, u"ppsspp-sdl"_s, u"ppsspp-qt"_s, u"ppsspp"_s }, { u"--fullscreen"_s, u"%file%"_s }, false },
        { u"rpcs3"_s, u"RPCS3"_s, u"net.rpcs3.RPCS3"_s, { u"rpcs3"_s }, { u"--no-gui"_s, u"--fullscreen"_s, u"%file%"_s }, false },
    };
    return all;
}

const Emulators::Program *Emulators::program(const QString &id)
{
    for (const Program &p : programs())
        if (p.id == id)
            return &p;
    return nullptr;
}

const QList<Emulators::Console> &Emulators::consoles()
{
    static const QStringList zip{ u"zip"_s, u"7z"_s }, disc{ u"chd"_s, u"cue"_s, u"m3u"_s, u"ccd"_s, u"iso"_s };
    static const QList<Console> all{
        { u"switch"_s, u"Nintendo Switch"_s, { u"switch"_s, u"nintendoswitch"_s, u"nsw"_s, u"eden"_s }, { u"nsp"_s, u"xci"_s, u"nca"_s, u"nro"_s }, { u"eden"_s }, {}, {}, "130" },
        { u"wii"_s, u"Wii"_s, { u"wii"_s, u"nintendowii"_s }, { u"iso"_s, u"rvz"_s, u"wbfs"_s, u"wia"_s, u"gcz"_s, u"ciso"_s, u"wad"_s, u"dol"_s, u"elf"_s, u"bin"_s }, { u"dolphin"_s }, { u"dolphin"_s }, u"Nintendo - Wii"_s, "5" },
        { u"gc"_s, u"GameCube"_s, { u"gc"_s, u"gamecube"_s, u"nintendogamecube"_s, u"ngc"_s, u"dolphin"_s }, { u"iso"_s, u"rvz"_s, u"gcm"_s, u"gcz"_s, u"ciso"_s, u"wia"_s, u"tgc"_s, u"m3u"_s, u"dol"_s, u"elf"_s, u"bin"_s }, { u"dolphin"_s }, { u"dolphin"_s }, u"Nintendo - GameCube"_s, "21" },
        { u"n64"_s, u"Nintendo 64"_s, { u"n64"_s, u"nintendo64"_s }, QStringList{ u"z64"_s, u"n64"_s, u"v64"_s } + zip, {}, { u"mupen64plus_next"_s, u"parallel_n64"_s }, u"Nintendo - Nintendo 64"_s, "4" },
        { u"snes"_s, u"Super Nintendo"_s, { u"snes"_s, u"sfc"_s, u"supernintendo"_s, u"superfamicom"_s, u"supernintendoentertainmentsystem"_s, u"supernes"_s }, QStringList{ u"sfc"_s, u"smc"_s, u"fig"_s, u"swc"_s, u"bs"_s } + zip, {}, { u"snes9x"_s, u"bsnes"_s, u"bsnes_hd_beta"_s, u"mesen-s"_s, u"snes9x2010"_s }, u"Nintendo - Super Nintendo Entertainment System"_s, "19,58" },
        { u"nes"_s, u"NES"_s, { u"nes"_s, u"famicom"_s, u"fc"_s, u"nintendoentertainmentsystem"_s }, QStringList{ u"nes"_s, u"unf"_s, u"unif"_s, u"fds"_s } + zip, {}, { u"mesen"_s, u"nestopia"_s, u"fceumm"_s, u"quicknes"_s, u"rustynes"_s }, u"Nintendo - Nintendo Entertainment System"_s, "18,99,51" },
        { u"3ds"_s, u"Nintendo 3DS"_s, { u"3ds"_s, u"n3ds"_s, u"nintendo3ds"_s }, { u"3ds"_s, u"cci"_s, u"cxi"_s, u"3dsx"_s }, {}, { u"azahar"_s, u"citra"_s }, u"Nintendo - Nintendo 3DS"_s, "37,137" },
        { u"nds"_s, u"Nintendo DS"_s, { u"nds"_s, u"ds"_s, u"nintendods"_s, u"melonds"_s }, QStringList{ u"nds"_s, u"srl"_s, u"dsi"_s } + zip, { u"melonds"_s }, { u"melondsds"_s, u"melonds"_s, u"desmume"_s }, u"Nintendo - Nintendo DS"_s, "20,159" },
        { u"gba"_s, u"Game Boy Advance"_s, { u"gba"_s, u"gameboyadvance"_s, u"nintendogameboyadvance"_s, u"mgba"_s }, QStringList{ u"gba"_s, u"agb"_s } + zip, { u"mgba"_s }, { u"mgba"_s, u"vba_next"_s, u"gpsp"_s }, u"Nintendo - Game Boy Advance"_s, "24" },
        { u"gbc"_s, u"Game Boy Color"_s, { u"gbc"_s, u"gameboycolor"_s, u"nintendogameboycolor"_s }, QStringList{ u"gbc"_s, u"cgb"_s } + zip, { u"mgba"_s }, { u"gambatte"_s, u"sameboy"_s, u"gearboy"_s, u"mgba"_s }, u"Nintendo - Game Boy Color"_s, "22,33" },
        { u"gb"_s, u"Game Boy"_s, { u"gb"_s, u"gameboy"_s, u"nintendogameboy"_s }, QStringList{ u"gb"_s, u"sgb"_s } + zip, { u"mgba"_s }, { u"gambatte"_s, u"sameboy"_s, u"gearboy"_s, u"mgba"_s }, u"Nintendo - Game Boy"_s, "33,22" },
        { u"vb"_s, u"Virtual Boy"_s, { u"virtualboy"_s, u"vb"_s }, QStringList{ u"vb"_s, u"vboy"_s } + zip, {}, { u"mednafen_vb"_s }, u"Nintendo - Virtual Boy"_s, "87" },
        { u"ps3"_s, u"PlayStation 3"_s, { u"ps3"_s, u"playstation3"_s, u"sonyplaystation3"_s, u"rpcs3"_s }, { u"iso"_s }, { u"rpcs3"_s }, {}, u"Sony - PlayStation 3"_s, "9" },
        { u"ps2"_s, u"PlayStation 2"_s, { u"ps2"_s, u"playstation2"_s, u"sonyplaystation2"_s, u"pcsx2"_s }, { u"iso"_s, u"chd"_s, u"cso"_s, u"zso"_s, u"bin"_s, u"img"_s, u"mdf"_s, u"gz"_s }, { u"pcsx2"_s }, { u"pcsx2"_s }, u"Sony - PlayStation 2"_s, "8" },
        { u"psx"_s, u"PlayStation"_s, { u"psx"_s, u"ps1"_s, u"psone"_s, u"playstation"_s, u"playstation1"_s, u"sonyplaystation"_s }, disc + QStringList{ u"pbp"_s }, {}, { u"swanstation"_s, u"mednafen_psx_hw"_s, u"mednafen_psx"_s, u"pcsx_rearmed"_s }, u"Sony - PlayStation"_s, "7" },
        { u"psp"_s, u"PSP"_s, { u"psp"_s, u"playstationportable"_s, u"sonypsp"_s, u"sonyplaystationportable"_s, u"ppsspp"_s }, { u"iso"_s, u"cso"_s, u"chd"_s, u"pbp"_s }, { u"ppsspp"_s }, { u"ppsspp"_s }, u"Sony - PlayStation Portable"_s, "38" },
        { u"dreamcast"_s, u"Dreamcast"_s, { u"dreamcast"_s, u"dc"_s, u"segadreamcast"_s }, { u"gdi"_s, u"cdi"_s, u"chd"_s, u"cue"_s, u"m3u"_s }, {}, { u"flycast"_s }, u"Sega - Dreamcast"_s, "23" },
        { u"saturn"_s, u"Saturn"_s, { u"saturn"_s, u"segasaturn"_s }, disc, {}, { u"mednafen_saturn"_s, u"kronos"_s, u"yabasanshiro"_s }, u"Sega - Saturn"_s, "32" },
        { u"md"_s, u"Mega Drive"_s, { u"megadrive"_s, u"genesis"_s, u"md"_s, u"segamegadrive"_s, u"segagenesis"_s, u"megadrivegenesis"_s }, QStringList{ u"md"_s, u"gen"_s, u"smd"_s, u"bin"_s } + zip, {}, { u"genesis_plus_gx"_s, u"picodrive"_s, u"blastem"_s }, u"Sega - Mega Drive - Genesis"_s, "29" },
        { u"segacd"_s, u"Mega-CD"_s, { u"segacd"_s, u"megacd"_s, u"segamegacd"_s }, disc, {}, { u"genesis_plus_gx"_s, u"picodrive"_s }, u"Sega - Mega-CD - Sega CD"_s, "78" },
        { u"32x"_s, u"32X"_s, { u"32x"_s, u"sega32x"_s }, QStringList{ u"32x"_s } + zip, {}, { u"picodrive"_s }, u"Sega - 32X"_s, "30" },
        { u"sms"_s, u"Master System"_s, { u"mastersystem"_s, u"sms"_s, u"segamastersystem"_s }, QStringList{ u"sms"_s } + zip, {}, { u"genesis_plus_gx"_s, u"gearsystem"_s, u"picodrive"_s }, u"Sega - Master System - Mark III"_s, "64" },
        { u"gg"_s, u"Game Gear"_s, { u"gamegear"_s, u"gg"_s, u"segagamegear"_s }, QStringList{ u"gg"_s } + zip, {}, { u"genesis_plus_gx"_s, u"gearsystem"_s, u"picodrive"_s }, u"Sega - Game Gear"_s, "35" },
        { u"pce"_s, u"PC Engine"_s, { u"pcengine"_s, u"tg16"_s, u"turbografx16"_s, u"pce"_s, u"turbografx"_s }, QStringList{ u"pce"_s, u"sgx"_s } + zip, {}, { u"mednafen_pce"_s, u"mednafen_pce_fast"_s }, u"NEC - PC Engine - TurboGrafx 16"_s, "86" },
        { u"ngpc"_s, u"Neo Geo Pocket"_s, { u"ngpc"_s, u"ngp"_s, u"neogeopocket"_s, u"neogeopocketcolor"_s }, QStringList{ u"ngc"_s, u"ngp"_s, u"ngpc"_s } + zip, {}, { u"mednafen_ngp"_s, u"race"_s }, u"SNK - Neo Geo Pocket Color"_s, "120,119" },
        { u"wswan"_s, u"WonderSwan"_s, { u"wonderswan"_s, u"wonderswancolor"_s, u"wswan"_s, u"wswanc"_s }, QStringList{ u"ws"_s, u"wsc"_s } + zip, {}, { u"mednafen_wswan"_s }, u"Bandai - WonderSwan Color"_s, "123,57" },
        { u"lynx"_s, u"Atari Lynx"_s, { u"lynx"_s, u"atarilynx"_s }, QStringList{ u"lnx"_s } + zip, {}, { u"handy"_s, u"mednafen_lynx"_s }, u"Atari - Lynx"_s, "61" },
        { u"a7800"_s, u"Atari 7800"_s, { u"atari7800"_s, u"a7800"_s }, QStringList{ u"a78"_s } + zip, {}, { u"prosystem"_s }, u"Atari - 7800"_s, "60" },
        { u"a2600"_s, u"Atari 2600"_s, { u"atari2600"_s, u"a2600"_s }, QStringList{ u"a26"_s, u"bin"_s } + zip, {}, { u"stella"_s, u"stella2014"_s, u"stella2023"_s }, u"Atari - 2600"_s, "59" },
    };
    return all;
}

const Emulators::Console *Emulators::console(const QString &id)
{
    for (const Console &c : consoles())
        if (c.id == id)
            return &c;
    return nullptr;
}

QVariantList Emulators::consoleList()
{
    QVariantList out;
    for (const Console &c : consoles())
        out << QVariantMap{ { u"id"_s, c.id }, { u"name"_s, c.name } };
    return out;
}

QString Emulators::consoleName(const QString &id)
{
    if (id == several)
        return tr("Several consoles");
    const Console *c = console(id);
    return c ? c->name : QString();
}

// ---- What's installed

static QStringList flatpakRoots()
{
    const QString user = qEnvironmentVariable("FLATPAK_USER_DIR"), system = qEnvironmentVariable("FLATPAK_SYSTEM_DIR");
    return { user.isEmpty() ? QDir::homePath() + "/.local/share/flatpak"_L1 : user, system.isEmpty() ? u"/var/lib/flatpak"_s : system };
}

static bool hasFlatpak(const QString &app)
{
    for (const QString &root : flatpakRoots())
        if (QFileInfo::exists(root + "/exports/bin/"_L1 + app))
            return true;
    return false;
}

static QString nativeProgram(const QStringList &names)
{
    for (const QString &n : names)
        if (const QString found = QStandardPaths::findExecutable(n); !found.isEmpty() && !found.contains("/flatpak/exports/"_L1))
            return found;
    return {};
}

QString Emulators::wayOf(const Program &p) const
{
    const QString chosen = QSettings().value("emulators/"_L1 + p.id).toString();
    const bool native = !nativeProgram(p.names).isEmpty(), flatpak = hasFlatpak(p.flatpak);
    if (chosen.startsWith(u'/') && QFileInfo(chosen).isFile())
        return chosen;
    if (chosen == "flatpak"_L1 && flatpak)
        return chosen;
    return native ? u"native"_s : flatpak ? u"flatpak"_s : QString();
}

QVariantList Emulators::list() const
{
    QVariantList out;
    for (const Program &p : programs()) {
        QVariantList ways;
        if (!nativeProgram(p.names).isEmpty())
            ways << QVariantMap{ { u"id"_s, u"native"_s }, { u"name"_s, tr("Regular program") } };
        if (hasFlatpak(p.flatpak))
            ways << QVariantMap{ { u"id"_s, u"flatpak"_s }, { u"name"_s, u"Flatpak"_s } };
        const QString way = wayOf(p);
        if (way.startsWith(u'/'))
            ways << QVariantMap{ { u"id"_s, way }, { u"name"_s, QFileInfo(way).fileName() } };
        QStringList names;
        for (const Console &c : consoles())
            if (c.emulators.contains(p.id))
                names << c.name;
        out << QVariantMap{ { u"id"_s, p.id }, { u"name"_s, p.name }, { u"found"_s, !way.isEmpty() }, { u"way"_s, way }, { u"ways"_s, ways },
                            { u"consoles"_s, p.id == "retroarch"_L1 && !way.isEmpty() ? tr("%1 cores").arg(cores().size()) : names.join(u", "_s) } };
    }
    return out;
}

void Emulators::setWay(const QString &emulator, const QString &way)
{
    QSettings().setValue("emulators/"_L1 + emulator, way);
    emit changed();
}

static QString configOf(const QString &flatpak, bool sandboxed)
{
    return sandboxed ? QDir::homePath() + "/.var/app/"_L1 + flatpak + "/config"_L1 : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
}

// The folders RetroArch loads cores from
static QStringList coreFolders(bool sandboxed)
{
    const QString config = configOf(u"org.libretro.RetroArch"_s, sandboxed) + "/retroarch"_L1;
    QStringList out;
    QFile f(config + "/retroarch.cfg"_L1);
    if (f.open(QIODevice::ReadOnly)) {
        static const QRegularExpression line(u"^\\s*libretro_directory\\s*=\\s*\"([^\"]+)\""_s, QRegularExpression::MultilineOption);
        QString dir = line.match(QString::fromUtf8(f.readAll())).captured(1);
        if (dir.startsWith("~/"_L1))
            dir = QDir::homePath() + dir.mid(1);
        if (dir.startsWith(u'/'))
            out << dir;
    }
    out << config + "/cores"_L1;
    if (!sandboxed)
        out << u"/usr/lib/libretro"_s << u"/usr/lib64/libretro"_s << u"/usr/lib/x86_64-linux-gnu/libretro"_s << u"/usr/local/lib/libretro"_s;
    out.removeDuplicates();
    return out;
}

static QString coreFile(const QString &core, bool sandboxed)
{
    for (const QString &dir : coreFolders(sandboxed))
        if (const QString file = dir + u'/' + core + "_libretro.so"_L1; QFileInfo::exists(file))
            return file;
    return {};
}

QStringList Emulators::cores() const
{
    const QString way = wayOf(*program(u"retroarch"_s));
    QStringList out;
    if (way.isEmpty())
        return out;
    for (const QString &dir : coreFolders(way == "flatpak"_L1))
        for (const QString &f : QDir(dir).entryList({ u"*_libretro.so"_s }, QDir::Files))
            out << f.chopped(12);
    out.removeDuplicates();
    return out;
}

static QString coreName(QString core)
{
    static const QHash<QString, QString> names{
        { u"mupen64plus_next"_s, u"Mupen64Plus-Next"_s }, { u"parallel_n64"_s, u"ParaLLEl N64"_s }, { u"snes9x"_s, u"Snes9x"_s }, { u"bsnes_hd_beta"_s, u"bsnes HD"_s },
        { u"mesen"_s, u"Mesen"_s }, { u"nestopia"_s, u"Nestopia"_s }, { u"fceumm"_s, u"FCEUmm"_s }, { u"melondsds"_s, u"melonDS DS"_s }, { u"melonds"_s, u"melonDS"_s },
        { u"desmume"_s, u"DeSmuME"_s }, { u"mgba"_s, u"mGBA"_s }, { u"gambatte"_s, u"Gambatte"_s }, { u"sameboy"_s, u"SameBoy"_s }, { u"dolphin"_s, u"Dolphin"_s },
        { u"swanstation"_s, u"SwanStation"_s }, { u"mednafen_psx_hw"_s, u"Beetle PSX HW"_s }, { u"mednafen_psx"_s, u"Beetle PSX"_s }, { u"pcsx_rearmed"_s, u"PCSX ReARMed"_s },
        { u"pcsx2"_s, u"LRPS2"_s }, { u"ppsspp"_s, u"PPSSPP"_s }, { u"flycast"_s, u"Flycast"_s }, { u"mednafen_saturn"_s, u"Beetle Saturn"_s }, { u"genesis_plus_gx"_s, u"Genesis Plus GX"_s },
        { u"picodrive"_s, u"PicoDrive"_s }, { u"azahar"_s, u"Azahar"_s }, { u"citra"_s, u"Citra"_s }, { u"stella"_s, u"Stella"_s }, { u"mednafen_pce"_s, u"Beetle PCE"_s },
        { u"mednafen_pce_fast"_s, u"Beetle PCE Fast"_s }, { u"mednafen_vb"_s, u"Beetle VB"_s }, { u"mednafen_ngp"_s, u"Beetle NeoPop"_s }, { u"mednafen_wswan"_s, u"Beetle Cygne"_s },
        { u"handy"_s, u"Handy"_s }, { u"prosystem"_s, u"ProSystem"_s },
    };
    return names.value(core, core.replace(u'_', u' '));
}

// What a core says about itself: its name, and the names of the consoles it's for
struct CoreInfo { QString name; QStringList consoles; };

static CoreInfo coreInfo(const QString &core, bool sandboxed)
{
    static QHash<QString, CoreInfo> known;
    const QString key = core + (sandboxed ? u'1' : u'0');
    if (const auto it = known.constFind(key); it != known.cend())
        return *it;
    QStringList dirs{ configOf(u"org.libretro.RetroArch"_s, sandboxed) + "/retroarch/info"_L1 };
    if (sandboxed)
        for (const QString &root : flatpakRoots())
            dirs << root + "/app/org.libretro.RetroArch/current/active/files/share/libretro/info"_L1;
    else
        dirs << u"/usr/share/libretro/info"_s << u"/usr/local/share/libretro/info"_s;
    dirs << coreFolders(sandboxed);
    CoreInfo out;
    for (const QString &dir : std::as_const(dirs)) {
        QFile f(dir + u'/' + core + "_libretro.info"_L1);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QString text = QString::fromUtf8(f.read(262144));
        const auto value = [&text](const QString &name) {
            return QRegularExpression(u"^\\s*%1\\s*=\\s*\"([^\"]*)\""_s.arg(name), QRegularExpression::MultilineOption).match(text).captured(1);
        };
        out = { value(u"corename"_s), value(u"database"_s).split(u'|', Qt::SkipEmptyParts) };
        known.insert(key, out);
        break;
    }
    return out;
}

QVariantList Emulators::choices(const QString &id) const
{
    QVariantList out;
    const Console *c = console(id);
    if (!c)
        return out;
    for (const QString &e : c->emulators)
        if (const Program *p = program(e); p && !wayOf(*p).isEmpty())
            out << QVariantMap{ { u"id"_s, p->id }, { u"name"_s, p->name } };
    const QStringList here = cores();
    const bool sandboxed = wayOf(*program(u"retroarch"_s)) == "flatpak"_L1;
    QStringList fitting; // the usual ones first, then any other that says it's for this console
    for (const QString &core : c->cores)
        if (here.contains(core))
            fitting << core;
    for (const QString &core : here)
        if (!fitting.contains(core) && !c->covers.isEmpty() && coreInfo(core, sandboxed).consoles.contains(c->covers))
            fitting << core;
    for (const QString &core : std::as_const(fitting)) {
        const QString name = coreInfo(core, sandboxed).name;
        out << QVariantMap{ { u"id"_s, "retroarch:"_L1 + core }, { u"name"_s, tr("RetroArch, %1").arg(name.isEmpty() ? coreName(core) : name) } };
    }
    return out;
}

QString Emulators::choice(const QString &id) const
{
    const QVariantList all = choices(id);
    const QString chosen = QSettings().value("consoles/"_L1 + id).toString();
    for (const QVariant &v : all)
        if (v.toMap().value(u"id"_s) == chosen)
            return chosen;
    return all.isEmpty() ? QString() : all.first().toMap().value(u"id"_s).toString();
}

void Emulators::choose(const QString &id, const QString &emulator)
{
    QSettings().setValue("consoles/"_L1 + id, emulator);
    emit changed();
}

// ---- Starting

QString Emulators::missing(const QString &id) const
{
    const Console *c = console(id);
    if (!c)
        return {};
    QStringList names;
    for (const QString &e : c->emulators)
        names << program(e)->name;
    if (!names.isEmpty())
        return tr("%1 games need %2, which wasn't found.").arg(c->name, names.join(u", "_s));
    if (wayOf(*program(u"retroarch"_s)).isEmpty())
        return tr("%1 games need RetroArch, which wasn't found.").arg(c->name);
    return tr("RetroArch has no core for %1 yet. Download one in it, under Online Updater: %2, for example.").arg(c->name, coreName(c->cores.first()));
}

Emulators::Start Emulators::start(const QString &id, const QString &file, const QString &wanted) const
{
    Start out;
    const Console *c = console(id);
    if (!c)
        return { {}, false, tr("That console isn't known.") };
    QString use = choice(id);
    for (const QVariant &v : choices(id))
        if (!wanted.isEmpty() && v.toMap().value(u"id"_s) == wanted)
            use = wanted;
    if (use.isEmpty()) {
        out.error = missing(id);
        return out;
    }
    const Program &p = *program(use.section(u':', 0, 0));
    const QString way = wayOf(p), core = use.section(u':', 1);
    out.flatpak = way == "flatpak"_L1;
    // The real place: a link may lead somewhere the sandbox isn't let into
    const QString real = QFileInfo(file).canonicalFilePath();
    if (out.flatpak) {
        out.command << u"flatpak"_s << u"run"_s;
        // Several of them can't see the games by themselves. This lets it into their folder, for
        // this one time. What's in its own folder it sees anyway, and must stay writable.
        QString root = QFileInfo(real).absolutePath();
        for (const QLatin1StringView inner : { "/USRDIR"_L1, "/PS3_GAME"_L1 }) // a PlayStation 3 game is all of its folder
            if (root.endsWith(inner))
                root.chop(inner.size());
        if (!root.startsWith(QDir::homePath() + "/.var/app/"_L1 + p.flatpak + u'/'))
            out.command << "--filesystem="_L1 + QString(root).replace(u'\\', "\\\\"_L1).replace(u':', "\\:"_L1) + (p.savesBeside ? QString() : u":ro"_s);
        out.command << p.flatpak;
    } else {
        out.command << (way == "native"_L1 ? nativeProgram(p.names) : way);
    }
    for (QString a : p.arguments)
        out.command << (a == "%file%"_L1 ? real : a == "%core%"_L1 ? coreFile(core, out.flatpak) : a);
    return out;
}

QString Emulators::open(const QString &id) const
{
    const Program *p = program(id.section(u':', 0, 0));
    const QString way = p ? wayOf(*p) : QString();
    if (way.isEmpty())
        return tr("That emulator wasn't found.");
    QStringList command = way == "flatpak"_L1 ? QStringList{ u"flatpak"_s, u"run"_s, p->flatpak } : QStringList{ way == "native"_L1 ? nativeProgram(p->names) : way };
    QProcess run;
    run.setProgram(command.takeFirst());
    run.setArguments(command);
    run.setWorkingDirectory(QDir::homePath());
    run.setStandardOutputFile(QProcess::nullDevice());
    run.setStandardErrorFile(QProcess::nullDevice());
    return run.startDetached() ? QString() : tr("%1 couldn't be started: %2").arg(p->name, run.errorString());
}

// ---- Games

QString Emulators::cleanName(const QString &file)
{
    QString name = QFileInfo(file).completeBaseName();
    const QString whole = name;
    if (!name.contains(u' '))
        name.replace(u'_', u' ');
    static const QRegularExpression tags(u"\\s*(\\([^)]*\\)|\\[[^\\]]*\\])"_s);
    name.remove(tags);
    // "Legend of Zelda, The - A Link to the Past"
    static const QRegularExpression article(u"^(.+?), (The|A|An|Le|La|Les|Der|Die|Das|El|Los|Las|Il)( - .*)?$"_s);
    if (const auto m = article.match(name); m.hasMatch())
        name = m.captured(2) + u' ' + m.captured(1) + m.captured(3);
    name = name.simplified();
    return name.isEmpty() ? whole : name;
}

QString Emulators::discConsole(const QString &file)
{
    const QString ext = QFileInfo(file).suffix().toLower();
    if (!QStringList{ u"iso"_s, u"gcm"_s, u"rvz"_s, u"wia"_s, u"wbfs"_s, u"ciso"_s, u"bin"_s }.contains(ext))
        return {};
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray head = f.read(0x250);
    const auto number = [](const QByteArray &d, qsizetype at) { return d.size() >= at + 4 ? qFromBigEndian<quint32>(d.constData() + at) : 0; };
    if (ext == "wbfs"_L1)
        return u"wii"_s;
    if (head.startsWith("RVZ\x01") || head.startsWith("WIA\x01"))
        return number(head, 0x48) == 1 ? u"gc"_s : number(head, 0x48) == 2 ? u"wii"_s : QString();
    if (number(head, 0x1c) == 0xC2339F3D)
        return u"gc"_s;
    if (number(head, 0x18) == 0x5D1C9EA3)
        return u"wii"_s;
    if (ext != "iso"_L1)
        return {};
    f.seek(0x800);
    if (f.read(16).startsWith("PlayStation3"))
        return u"ps3"_s;
    f.seek(0x8000);
    const QByteArray volume = f.read(0x30);
    if (volume.mid(1, 5) != "CD001")
        return {};
    // PlayStation discs that come as an .iso are nearly always a PlayStation 2's
    return volume.mid(8, 8) == "PSP GAME" ? u"psp"_s : volume.mid(8, 11) == "PLAYSTATION" ? u"ps2"_s : QString();
}

QHash<QString, QString> Emulators::readSfo(const QByteArray &d)
{
    QHash<QString, QString> out;
    if (!d.startsWith(QByteArray("\0PSF", 4)) || d.size() < 20)
        return out;
    const auto u32 = [&](qsizetype at) { return at + 4 <= d.size() ? qFromLittleEndian<quint32>(d.constData() + at) : 0; };
    const auto u16 = [&](qsizetype at) { return at + 2 <= d.size() ? qFromLittleEndian<quint16>(d.constData() + at) : 0; };
    const qsizetype keys = u32(8), values = u32(12), count = std::min<quint32>(u32(16), 200);
    for (qsizetype i = 0; i < count; ++i) {
        const qsizetype e = 20 + i * 16, key = keys + u16(e), value = values + u32(e + 12), length = u32(e + 4);
        if (u16(e + 2) != 0x0204 || key >= d.size() || value >= d.size()) // text only
            continue;
        out.insert(QString::fromUtf8(d.constData() + key), QString::fromUtf8(d.mid(value, length).constData()));
    }
    return out;
}

static Game made(const QString &console, const QString &key, const QString &name, const QString &path, qint64 size)
{
    Game g;
    g.source = u"rom"_s;
    g.platform = console;
    // By its file's name, so it stays the same game when the folder moves
    g.sourceId = QString::fromLatin1(QCryptographicHash::hash((console + u'\n' + key).toUtf8(), QCryptographicHash::Sha1).toHex().left(20));
    g.id = "rom:"_L1 + g.sourceId;
    g.name = name;
    g.path = path;
    g.size = size;
    g.installed = true;
    return g;
}

// PlayStation 3 games are folders: a disc's has PS3_GAME in it, an installed one's doesn't
static void ps3In(const QDir &dir, int depth, QList<Game> &out)
{
    for (const QString &inner : { u"PS3_GAME/"_s, QString() }) {
        const QString eboot = dir.filePath(inner + "USRDIR/EBOOT.BIN"_L1);
        QFile sfo(dir.filePath(inner + "PARAM.SFO"_L1));
        if (!QFileInfo::exists(eboot) || !sfo.open(QIODevice::ReadOnly))
            continue;
        const auto about = Emulators::readSfo(sfo.read(65536));
        if (about.value(u"CATEGORY"_s) == "GD"_L1) // an update or data of a disc
            return;
        const QString title = about.value(u"TITLE"_s).simplified();
        Game g = made(u"ps3"_s, dir.dirName(), title.isEmpty() ? Emulators::cleanName(dir.dirName()) : title, eboot, 0);
        if (const QString picture = dir.filePath(inner + "PIC1.PNG"_L1); QFileInfo::exists(picture))
            g.hero = picture;
        out << g;
        return;
    }
    if (depth > 0)
        for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            ps3In(QDir(dir.filePath(sub)), depth - 1, out);
}

// ---- Which console a file is for

// Consoles whose games one emulator runs, and which are often kept in one folder
static QStringList family(const QString &console)
{
    static const QList<QStringList> all{ { u"gba"_s, u"gbc"_s, u"gb"_s }, { u"gc"_s, u"wii"_s } };
    for (const QStringList &f : all)
        if (f.contains(console))
            return f;
    return { console };
}

static bool takes(const QString &console, const QString &ext)
{
    for (const QString &id : family(console))
        if (const Emulators::Console *c = Emulators::console(id); c && c->extensions.contains(ext))
            return true;
    return false;
}

// The console by the file alone, or "" when it can't be told
QString Emulators::consoleOf(const QString &file)
{
    if (const QString disc = discConsole(file); !disc.isEmpty())
        return disc;
    const QString ext = QFileInfo(file).suffix().toLower();
    const auto at = [&file](qint64 offset, qint64 length) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) && f.seek(offset) ? f.read(length) : QByteArray();
    };
    if (ext == "zip"_L1) { // by the first file in it
        const QByteArray head = at(0, 1024);
        if (!head.startsWith("PK\x03\x04") || head.size() < 30)
            return {};
        const QString inner = QString::fromUtf8(head.mid(30, qFromLittleEndian<quint16>(head.constData() + 26)));
        return inner.endsWith(".zip"_L1, Qt::CaseInsensitive) ? QString() : consoleOf("/nowhere/"_L1 + inner.section(u'/', -1));
    }
    // These endings mean other things as well: notes, programs, archives, Doom's levels
    static const QStringList shared{ u"bin"_s, u"gz"_s, u"7z"_s, u"vb"_s, u"bs"_s, u"fig"_s, u"nca"_s, u"img"_s, u"iso"_s, u"elf"_s, u"dol"_s };
    if (shared.contains(ext) || (ext == "md"_L1 && !at(0x100, 4).startsWith("SEGA")) || (ext == "wad"_L1 && at(0, 4) != QByteArray::fromHex("00000020")))
        return {};
    if (ext == "cso"_L1) // a PlayStation 2's can be as well, but seldom are
        return u"psp"_s;
    QStringList all;
    for (const Console &c : consoles())
        if (c.extensions.contains(ext))
            all << c.id;
    if (all.isEmpty())
        return {};
    for (const QString &id : std::as_const(all))
        if (family(id) != family(all.first()))
            return {};
    return all.first();
}

// The words of a folder's name, in plain letters: "GBA & GBC (USA)" → gba, gbc, usa
static QStringList words(const QString &name)
{
    QStringList out{ QString() };
    for (const QChar c : name.toLower())
        if (c.isLetterOrNumber())
            out.last() += c;
        else if (!out.last().isEmpty())
            out << QString();
    out.removeAll(QString());
    return out;
}

static QString consoleNamed(const QString &folder)
{
    const QStringList all = words(folder);
    const auto exactly = [](const QString &name) {
        for (const Emulators::Console &c : Emulators::consoles())
            if (c.folders.contains(name) || words(c.name).join(QString()) == name || (!c.covers.isEmpty() && words(c.covers).join(QString()) == name))
                return c.id;
        return QString();
    };
    if (const QString id = exactly(all.join(QString())); !id.isEmpty())
        return id;
    // "My Switch games", "ROMs - GameCube": the longest part that's a console
    for (qsizetype length = all.size() - 1; length > 0; --length)
        for (qsizetype from = 0; from + length <= all.size(); ++from)
            if (const QString part = all.mid(from, length).join(QString()); part.size() > 2)
                if (const QString id = exactly(part); !id.isEmpty())
                    return id;
    return {};
}

// By the folders it's in, the nearest first, as long as such a file can be for that console.
// `place` becomes that folder.
static QString consoleByPlace(const QString &file, const QString &top, QString *place = nullptr)
{
    const QString ext = QFileInfo(file).suffix().toLower();
    for (QString dir = QFileInfo(file).path(); dir.size() >= top.size() && dir.size() > 1; dir = QFileInfo(dir).path()) {
        const QString id = consoleNamed(QFileInfo(dir).fileName());
        if (id.isEmpty() || !takes(id, ext))
            continue;
        if (place)
            *place = dir;
        return id;
    }
    return {};
}

// Within a family the file itself decides
static QString exactConsole(const QString &file, const QString &console)
{
    if (family(console).size() == 1)
        return console;
    const QString own = Emulators::consoleOf(file);
    const Emulators::Console *c = Emulators::console(console);
    // GameCube and Wii share endings that don't tell which it is
    return family(console).contains(own) && (!Emulators::discConsole(file).isEmpty() || !c->extensions.contains(QFileInfo(file).suffix().toLower())
                                             || QFileInfo(file).suffix().compare("zip"_L1, Qt::CaseInsensitive) == 0) ? own : console;
}

QList<Game> Emulators::gamesIn(const Folder &folder, const QStringList &except, QStringList *unknown)
{
    const bool mixed = folder.console == several;
    const Console *c = console(folder.console);
    QList<Game> out;
    if ((!c && !mixed) || !QFileInfo(folder.path).isDir())
        return out;
    const auto skipped = [&except](const QString &path) {
        return std::any_of(except.cbegin(), except.cend(), [&](const QString &e) { return path.startsWith(e + u'/'); });
    };
    if (mixed || c->id == "ps3"_L1) {
        ps3In(QDir(folder.path), mixed ? 4 : 3, out);
        out.removeIf([&](const Game &g) { return skipped(g.path); });
    }

    // Kinds of files that are games, but don't say for which console
    static const QStringList vague{ u"iso"_s, u"chd"_s, u"cue"_s, u"ccd"_s, u"mdf"_s, u"pbp"_s, u"zip"_s, u"7z"_s, u"m3u"_s };
    struct Item { QFileInfo info; QString console; };
    QList<Item> items;
    QStringList lost;
    QSet<QString> parts; // files that belong to another one
    QDirIterator it(folder.path, QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        const QString ext = info.suffix().toLower(), path = info.filePath();
        if (path.contains("/PS3_GAME/"_L1) || path.contains("/USRDIR/"_L1) || (!mixed && !takes(c->id, ext)) || skipped(path))
            continue;
        QString of = mixed ? consoleByPlace(path, folder.path) : c->id;
        of = of.isEmpty() ? consoleOf(path) : exactConsole(path, of);
        if (of.isEmpty()) {
            if (vague.contains(ext))
                lost << info.absoluteFilePath();
            continue;
        }
        // Any kind of file can be a .bin, so a disc has to look like one
        if (ext == "bin"_L1 && family(of).contains("wii"_L1) && discConsole(path).isEmpty())
            continue;
        items << Item{ info, of };
        if (ext == "m3u"_L1) {
            QFile list(path);
            if (list.open(QIODevice::ReadOnly))
                for (const QByteArray &line : list.read(65536).split('\n'))
                    if (const QString name = QString::fromUtf8(line).trimmed(); !name.isEmpty() && !name.startsWith(u'#'))
                        parts.insert(QDir::cleanPath(info.dir().absoluteFilePath(name)));
        }
    }
    if (unknown)
        *unknown = lost;
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.info.filePath() < b.info.filePath(); });

    // Updates and add-ons for the Switch lie next to the games, and only their number tells them apart
    static const QRegularExpression title(u"[\\[(](0100[0-9a-f]{12})[\\])]"_s, QRegularExpression::CaseInsensitiveOption),
        addon(u"[\\[(](upd|update|dlc|patch)\\b[^\\])]*[\\])]"_s, QRegularExpression::CaseInsensitiveOption),
        number(u"\\((?:Disc|Disk|CD) ([0-9A-Z]+)[^)]*\\)"_s, QRegularExpression::CaseInsensitiveOption),
        track(u"\\(Track 0*([0-9]+)\\)"_s, QRegularExpression::CaseInsensitiveOption);
    QSet<QString> firsts, whole; // first discs; Switch games that aren't marked as an add-on
    for (const Item &i : std::as_const(items)) {
        const QString file = i.info.fileName();
        if (const QString n = number.match(file).captured(1); n == "1"_L1 || n.compare("A"_L1, Qt::CaseInsensitive) == 0)
            firsts.insert(i.info.absolutePath().section(u'/', 0, -2) + cleanName(file));
        if (i.console == "switch"_L1 && !addon.match(file).hasMatch())
            whole.insert(cleanName(file));
    }
    QHash<QString, int> names;
    for (const Item &i : std::as_const(items)) {
        const QString file = i.info.fileName();
        if (parts.contains(QDir::cleanPath(i.info.absoluteFilePath())))
            continue;
        if (i.console == "switch"_L1) {
            // A mark alone may also mean that the game has its update in it
            const QString id = title.match(file).captured(1);
            if (id.isEmpty() ? addon.match(file).hasMatch() && whole.contains(cleanName(file)) : !id.endsWith("000"_L1))
                continue;
        }
        // Later discs are put in from within the emulator
        const QString disc = number.match(file).captured(1);
        if (!disc.isEmpty() && disc != "1"_L1 && disc.compare("A"_L1, Qt::CaseInsensitive) != 0
            && firsts.contains(i.info.absolutePath().section(u'/', 0, -2) + cleanName(file)))
            continue;
        if (track.match(file).captured(1).toInt() > 1)
            continue;
        out << made(i.console, file, cleanName(file), i.info.absoluteFilePath(), i.info.size());
        ++names[i.console + u'\n' + out.last().name];
    }
    // Two versions of one game keep what tells them apart
    static const QRegularExpression region(u"\\(([^)]*)\\)"_s);
    for (Game &g : out)
        if (names.value(g.platform + u'\n' + g.name) > 1)
            if (const QString r = region.match(QFileInfo(g.path).completeBaseName()).captured(1); !r.isEmpty())
                g.name += " ("_L1 + r + u')';
    return out;
}

// ---- Folders

static QVariantMap row(const QString &path, const QString &console, const QList<Game> &games, qsizetype unknown = 0)
{
    QMap<QString, int> each;
    for (const Game &g : games)
        ++each[Emulators::consoleName(g.platform)];
    QStringList about;
    for (auto i = each.cbegin(); i != each.cend(); ++i)
        about << i.key() + u' ' + QString::number(i.value());
    return { { u"path"_s, path }, { u"console"_s, console }, { u"count"_s, games.size() }, { u"about"_s, about.join(u", "_s) }, { u"unknown"_s, unknown } };
}

QVariantMap Emulators::describe(const QString &path, const QString &console)
{
    QStringList unknown;
    const QList<Game> games = gamesIn({ path, console }, {}, &unknown);
    return row(path, console, games, unknown.size());
}

QVariantList Emulators::look(const QString &path)
{
    const QString top = QDir(path).absolutePath();
    bool inner = false; // "PlayStation" may be PlayStation 2 and 3 as well
    for (const QString &sub : QDir(top).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        inner |= !consoleNamed(sub).isEmpty();
    if (const QString own = consoleNamed(QFileInfo(top).fileName()); !own.isEmpty() && !inner)
        if (const QList<Game> games = gamesIn({ top, own }); !games.isEmpty())
            return { row(top, own, games) };

    // Folders that are named after a console by themselves, and everything else together
    QStringList unknown;
    QMap<QString, QString> named;
    QList<Game> loose;
    QSet<QString> kinds;
    for (const Game &g : gamesIn({ top, several }, {}, &unknown)) {
        QString place;
        const QString by = consoleByPlace(g.platform == "ps3"_L1 ? g.path.section("/USRDIR/"_L1, 0, 0) + "/x.iso"_L1 : g.path, top, &place);
        if (!by.isEmpty() && place != top) {
            named.insert(place, by);
        } else {
            loose << g;
            kinds.insert(g.platform);
        }
    }
    QVariantList out;
    for (auto i = named.cbegin(); i != named.cend(); ++i)
        out << row(i.key(), i.value(), gamesIn({ i.key(), i.value() }));
    // Those that can't be told, by the folder they're in: that one's console is asked for
    QMap<QString, int> asked;
    int here = 0;
    for (const QString &file : std::as_const(unknown)) {
        const QString below = file.mid(top.size() + (top.endsWith(u'/') ? 0 : 1));
        if (below.contains(u'/'))
            ++asked[QDir(top).filePath(below.section(u'/', 0, 0))];
        else
            ++here;
    }
    if (!loose.isEmpty()) {
        const bool one = named.isEmpty() && unknown.isEmpty() && kinds.size() == 1;
        out << row(top, one ? *kinds.cbegin() : QString(several), loose, here);
    } else if (here || (named.isEmpty() && asked.isEmpty())) {
        out << row(top, {}, {}, here);
    }
    if (asked.size() > 12) // a folder for each game, most likely
        out.size() ? void() : out.append(row(top, {}, {}, unknown.size()));
    else
        for (auto i = asked.cbegin(); i != asked.cend(); ++i)
            if (!named.contains(i.key()))
                out << row(i.key(), {}, {}, i.value());
    return out;
}

// What the emulators remember: the folders they were given, and where the games opened last are
QList<Emulators::Hint> Emulators::hints() const
{
    QList<Hint> out;
    const auto text = [](const QString &file) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    };
    const auto all = [&](const QString &emulator, const QString &file, const QRegularExpression &what) {
        const QString content = text(file);
        const qsizetype before = out.size();
        for (auto it = what.globalMatch(content); it.hasNext();)
            if (const QString path = it.next().captured(1).trimmed(); !path.isEmpty())
                out << Hint{ emulator, file, path };
        if (out.size() == before)
            out << Hint{ emulator, file, {} };
    };
    const auto lines = QRegularExpression::MultilineOption;
    static const QRegularExpression dolphin(u"^ISOPath\\d+\\s*=\\s*\"?(/[^\"\\r\\n]+)"_s, lines), pcsx2(u"^(?:Recursive)?Paths\\s*=\\s*(/[^\\r\\n]+)"_s, lines),
        eden(u"gamedirs\\\\\\d+\\\\path\\s*=\\s*\"?(/[^\"\\r\\n]+)"_s, lines), edenRecent(u"^Paths\\\\(?:romsPath|recentFiles)\\s*=\\s*\"?(/[^\",\\r\\n]+)"_s, lines),
        rpcs3(u"^[A-Z0-9_-]+:\\s*\"?(/[^\"\\r\\n]+?)/?\"?\\s*$"_s, lines),
        melonds(u"[\"'](/[^\"'\\r\\n]+\\.(?:nds|srl|dsi|zip|7z|rar|zst))(?:\\|[^\"']*)?[\"']"_s, lines | QRegularExpression::CaseInsensitiveOption),
        melondsLast(u"^LastROMFolder\\s*=\\s*[\"'](/[^\"'\\r\\n]+)"_s, lines),
        mgba(u"^lastDirectory\\s*=\\s*(/[^\\r\\n]+)"_s, lines),
        ppsspp(u"^(?:FileName\\d+|CurrentDirectory|Path\\d*|\\d+)\\s*=\\s*\"?(/[^\"\\r\\n]+)"_s, lines);
    for (const bool sandboxed : { true }) {
        const auto config = [&](const char *id) { return configOf(program(QLatin1String(id))->flatpak, sandboxed); };
        all(u"dolphin"_s, config("dolphin") + "/dolphin-emu/Dolphin.ini"_L1, dolphin);
        // Dolphin only has those folders once one was added to its list. Games opened by hand are
        // in two other places
        if (const QString file = config("dolphin") + "/dolphin-emu/Qt.ini"_L1; QFileInfo::exists(file)) {
            const QString last = QSettings(file, QSettings::IniFormat).value(u"mainwindow/lastdir"_s).toString();
            out << Hint{ u"dolphin"_s, file, last };
        }
        const QString cache = sandboxed ? QDir::homePath() + "/.var/app/org.DolphinEmu.dolphin-emu/cache"_L1 : QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
        if (QFile f(cache + "/dolphin-emu/gamelist.cache"_L1); f.open(QIODevice::ReadOnly)) {
            static const QRegularExpression game(u"/[^\\x{0}-\\x{1f}]{1,1000}?\\.(?:gcm|tgc|iso|ciso|gcz|wbfs|wia|rvz|wad|dol|elf|bin)(?=[\\x{0}-\\x{1f}])"_s, QRegularExpression::CaseInsensitiveOption);
            const QString content = QString::fromUtf8(f.readAll());
            for (auto it = game.globalMatch(content); it.hasNext();)
                out << Hint{ u"dolphin"_s, f.fileName(), it.next().captured() };
        }
        all(u"eden"_s, config("eden") + "/eden/qt-config.ini"_L1, eden);
        all(u"eden"_s, config("eden") + "/eden/qt-config.ini"_L1, edenRecent);
        all(u"pcsx2"_s, config("pcsx2") + "/PCSX2/inis/PCSX2.ini"_L1, pcsx2);
        all(u"melonds"_s, config("melonds") + "/melonDS/melonDS.toml"_L1, melondsLast);
        all(u"melonds"_s, config("melonds") + "/melonDS/melonDS.toml"_L1, melonds);
        all(u"ppsspp"_s, config("ppsspp") + "/ppsspp/PSP/SYSTEM/ppsspp.ini"_L1, ppsspp);

        const QString boy = config("mgba") + "/mgba"_L1;
        all(u"mgba"_s, boy + "/config.ini"_L1, mgba);
        if (const QString file = boy + "/qt.ini"_L1; QFileInfo::exists(file)) {
            QSettings recent(file, QSettings::IniFormat);
            recent.beginGroup(u"mru"_s);
            for (const QString &key : recent.childKeys())
                out << Hint{ u"mgba"_s, file, recent.value(key).toString() };
        }
        if (const QString file = boy + "/library.sqlite3"_L1; QFileInfo::exists(file)) {
            const QString name = u"mgba-library"_s;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, name);
                db.setDatabaseName(file);
                db.setConnectOptions(u"QSQLITE_OPEN_READONLY"_s);
                if (db.open()) {
                    QSqlQuery q(db);
                    q.exec(u"SELECT path FROM roots"_s);
                    while (q.next())
                        out << Hint{ u"mgba"_s, file, q.value(0).toString() };
                }
            }
            QSqlDatabase::removeDatabase(name);
        }

        const QString hdd = config("rpcs3") + "/rpcs3"_L1;
        out << Hint{ u"rpcs3"_s, hdd, hdd + "/dev_hdd0/game"_L1 } << Hint{ u"rpcs3"_s, hdd, hdd + "/games"_L1 };
        for (auto it = rpcs3.globalMatch(text(hdd + "/games.yml"_L1)); it.hasNext();)
            if (const QString path = it.next().captured(1); !path.contains("/dev_hdd0/"_L1))
                out << Hint{ u"rpcs3"_s, hdd + "/games.yml"_L1, QFileInfo(path).path() };

        const QDir lists(config("retroarch") + "/retroarch/playlists"_L1);
        for (const QString &list : lists.entryList({ u"*.lpl"_s }, QDir::Files))
            for (const QJsonValue &v : QJsonDocument::fromJson(text(lists.filePath(list)).toUtf8()).object().value("items"_L1).toArray())
                if (const QString path = v.toObject().value("path"_L1).toString().section(u'#', 0, 0); path.startsWith(u'/'))
                    out << Hint{ u"retroarch"_s, lists.filePath(list), path };
    }
    for (Hint &h : out) {
        if (h.path.isEmpty())
            continue;
        // A sandboxed emulator may know a folder by a name that only counts in the sandbox
        h.real = QDir::cleanPath(Importer::realPath(h.path));
        if (QFileInfo(h.real).isFile())
            h.real = QFileInfo(h.real).absolutePath();
    }
    // Folders for the others are often next to each other: "emulators/PCSX2", "emulators/Dolphin"
    QStringList known, parents;
    for (const Hint &h : std::as_const(out))
        known << h.real;
    for (const Folder &f : m_folders)
        known << f.path;
    for (const QString &path : std::as_const(known)) {
        const QString parent = QFileInfo(path).path();
        if (path.isEmpty() || path.contains("/.var/"_L1) || path.contains("/.config/"_L1) || !QFileInfo(path).isDir() || parent == "/"_L1 || parents.contains(parent))
            continue;
        parents << parent;
        for (const QString &sub : QDir(parent).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QString emulator;
            for (const Program &p : programs())
                if (words(p.name) == words(sub))
                    emulator = p.id;
            if (const Console *c = console(consoleNamed(sub)); emulator.isEmpty() && c)
                emulator = c->emulators.value(0, u"retroarch"_s);
            if (const QString at = parent + u'/' + sub; !emulator.isEmpty() && !known.contains(at))
                out << Hint{ emulator, parent, at, at };
        }
    }
    // Many games opened from one folder are one hint
    QSet<QString> seen;
    QList<Hint> once;
    for (const Hint &h : std::as_const(out)) {
        const QString key = h.emulator + u'\n' + h.file + u'\n' + (h.path.isEmpty() ? QString() : h.real);
        if (!seen.contains(key)) {
            seen.insert(key);
            once << h;
        }
    }
    return once;
}

QVariantList Emulators::suggestions() const
{
    QMap<QString, QVariantMap> rows; // by where they really are
    const QString home = QDir(QDir::homePath()).canonicalPath();
    QSet<QString> looked;
    for (const Hint &h : hints()) {
        const QString real = h.path.isEmpty() ? QString() : QFileInfo(h.real).canonicalFilePath();
        // Where a file was opened last can be anywhere; all of the home folder is too much to go through
        if (real.isEmpty() || real == "/"_L1 || home == real || home.startsWith(real + u'/') || looked.contains(h.emulator + real))
            continue;
        looked.insert(h.emulator + real);
        QStringList mine;
        for (const Console &c : consoles())
            if (c.emulators.contains(h.emulator) || h.emulator == "retroarch"_L1)
                mine << c.id;
        QVariantList found;
        bool told = false;
        for (const QVariant &v : look(h.real)) {
            const QString console = v.toMap().value(u"console"_s).toString();
            told |= !console.isEmpty();
            if (mine.contains(console) || console == several)
                found << v;
        }
        // Nothing in it says what it's for, but the emulator does
        if (!told && h.emulator != "retroarch"_L1)
            if (const QList<Game> games = gamesIn({ h.real, mine.first() }); !games.isEmpty())
                found << row(h.real, mine.first(), games);
        for (const QVariant &v : std::as_const(found)) {
            const QVariantMap m = v.toMap();
            const QString at = QFileInfo(m.value(u"path"_s).toString()).canonicalFilePath(), console = m.value(u"console"_s).toString();
            if (!rows.contains(at))
                rows.insert(at, m);
            else if (rows.value(at).value(u"console"_s).toString() != console) // two emulators' games in one folder
                rows.insert(at, describe(m.value(u"path"_s).toString(), several));
        }
    }
    QVariantList out;
    for (auto i = rows.cbegin(); i != rows.cend(); ++i) {
        const QString console = i.value().value(u"console"_s).toString();
        bool have = false;
        for (const Folder &f : m_folders) {
            const QString mine = QFileInfo(f.path).canonicalFilePath();
            have |= (mine == i.key() && (f.console == console || f.console == several)) || (f.console == several && i.key().startsWith(mine + u'/'));
        }
        if (have)
            continue;
        // One that's in the library for another console already gets both
        const bool shared = std::any_of(m_folders.cbegin(), m_folders.cend(), [&](const Folder &f) { return QFileInfo(f.path).canonicalFilePath() == i.key(); });
        out << (shared ? describe(i.value().value(u"path"_s).toString(), several) : i.value());
    }
    return out;
}

QString Emulators::report() const
{
    QString out;
    QTextStream s(&out);
    s << "Emulators\n";
    for (const Program &p : programs()) {
        const QString way = wayOf(p);
        s << "  " << p.name << ": " << (way.isEmpty() ? u"not found"_s : way) << '\n';
    }
    s << "  RetroArch's cores: " << cores().join(u", "_s) << "\n\nWhat they remember\n";
    for (const Hint &h : hints()) {
        if (!QFileInfo::exists(h.file))
            continue;
        s << "  " << h.emulator << ", " << h.file << '\n';
        if (h.path.isEmpty())
            s << "    no games or folders in it\n";
        else
            s << "    " << h.path << (h.real == h.path ? QString() : " -> "_L1 + h.real) << (QFileInfo::exists(h.real) ? "" : " (not there)") << '\n';
        if (const QDir dir(h.real); !h.real.isEmpty() && dir.exists() && h.real != QDir::homePath()) {
            // Without games in it, the kinds of files say why
            QMap<QString, int> kinds;
            if (look(h.real).value(0).toMap().value(u"count"_s).toInt() == 0) {
                QDirIterator it(h.real, QDir::Files, QDirIterator::Subdirectories);
                for (int n = 0; it.hasNext() && n < 5000; ++n)
                    ++kinds[it.nextFileInfo().suffix().toLower()];
                s << "    no games in it. Files:";
                for (auto k = kinds.cbegin(); k != kinds.cend(); ++k)
                    s << " ." << k.key() << ' ' << k.value();
                s << '\n';
            }
        }
    }
    s << "\nOffered\n";
    for (const QVariant &v : suggestions())
        s << "  " << v.toMap().value(u"path"_s).toString() << ": " << v.toMap().value(u"about"_s).toString() << '\n';
    s << "\nAdded\n";
    for (const Folder &f : m_folders) {
        const QVariantMap m = describe(f.path, f.console);
        s << "  " << f.path << " [" << f.console << "]: " << m.value(u"about"_s).toString() << ", unknown " << m.value(u"unknown"_s).toInt() << '\n';
    }
    return out;
}

Emulators::Emulators(QObject *parent) : QObject(parent)
{
    for (const QJsonValue &v : QJsonDocument::fromJson(QSettings().value(u"emulatorFolders"_s).toByteArray()).array())
        m_folders << Folder{ v.toObject().value("path"_L1).toString(), v.toObject().value("console"_L1).toString() };
    m_again.setSingleShot(true);
    m_again.setInterval(3000);
    connect(&m_again, &QTimer::timeout, this, &Emulators::scan);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_again, qOverload<>(&QTimer::start));
}

QVariantList Emulators::folders() const
{
    QVariantList out;
    for (const Folder &f : m_folders)
        out << QVariantMap{ { u"path"_s, f.path }, { u"console"_s, f.console }, { u"name"_s, consoleName(f.console) }, { u"there"_s, QFileInfo(f.path).isDir() } };
    return out;
}

void Emulators::save()
{
    QJsonArray all;
    for (const Folder &f : std::as_const(m_folders))
        all << QJsonObject{ { u"path"_s, f.path }, { u"console"_s, f.console } };
    QSettings().setValue(u"emulatorFolders"_s, QJsonDocument(all).toJson(QJsonDocument::Compact));
    emit changed();
    scan();
}

void Emulators::add(const QVariantList &folders)
{
    for (const QVariant &v : folders) {
        const Folder f{ QDir::cleanPath(v.toMap().value(u"path"_s).toString()), v.toMap().value(u"console"_s).toString() };
        if ((!console(f.console) && f.console != several) || !QFileInfo(f.path).isDir())
            continue;
        m_folders.removeIf([&](const Folder &o) { return o.path == f.path; });
        m_folders << f;
    }
    save();
}

void Emulators::remove(const QString &path)
{
    m_folders.removeIf([&](const Folder &f) { return f.path == path; });
    save();
}

void Emulators::watch()
{
    if (const QStringList old = m_watch.directories(); !old.isEmpty())
        m_watch.removePaths(old);
    QStringList dirs;
    for (const Folder &f : std::as_const(m_folders)) {
        if (!QFileInfo(f.path).isDir())
            continue;
        dirs << f.path;
        for (const QString &sub : QDir(f.path).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (dirs.size() < 500)
                dirs << f.path + u'/' + sub;
    }
    if (!dirs.isEmpty())
        m_watch.addPaths(dirs);
}

void Emulators::scan()
{
    if (m_scanning) {
        m_scanAgain = true;
        return;
    }
    m_scanning = true;
    emit scanningChanged();
    QPointer<Emulators> self(this);
    QThreadPool::globalInstance()->start([self, folders = m_folders] {
        QList<Game> all;
        QSet<QString> seen;
        QStringList own; // folders with a console of their own aren't guessed at as a part of others
        for (const Folder &f : folders)
            if (f.console != several)
                own << f.path;
        for (const Folder &f : folders)
            for (const Game &g : gamesIn(f, f.console == several ? own : QStringList()))
                if (!seen.contains(g.id)) {
                    seen.insert(g.id);
                    all << g;
                }
        QMetaObject::invokeMethod(qApp, [self, all] {
            if (!self)
                return;
            self->m_scanning = false;
            self->watch();
            emit self->scanningChanged();
            emit self->found(all);
            if (std::exchange(self->m_scanAgain, false))
                self->scan();
        }, Qt::QueuedConnection);
    });
}
