#include "emulators.h"
#include "importer.h"
#include "online.h"
#include "host.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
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
    QStringList arguments; // "%file%" is the game, "%folder%" the folder it's in, "%title%" that one's
                           // name, "%target%" ScummVM's name for it, "%core%" RetroArch's core,
                           // "%name%" the file's name alone, "%roms%" the folders MAME looks in
    bool savesBeside;      // keeps saves next to the games, so it has to be able to write there
};

const QList<Emulators::Program> &Emulators::programs()
{
    static const QList<Program> all{
        { u"retroarch"_s, u"RetroArch"_s, u"org.libretro.RetroArch"_s, { u"retroarch"_s }, { u"-f"_s, u"-L"_s, u"%core%"_s, u"%file%"_s }, true },
        { u"azahar"_s, u"Azahar"_s, u"org.azahar_emu.Azahar"_s, { u"azahar"_s, u"azahar-qt"_s }, { u"-f"_s, u"%file%"_s }, false },
        { u"cemu"_s, u"Cemu"_s, u"info.cemu.Cemu"_s, { u"cemu"_s, u"Cemu"_s }, { u"-f"_s, u"-g"_s, u"%file%"_s }, false },
        { u"dolphin"_s, u"Dolphin"_s, u"org.DolphinEmu.dolphin-emu"_s, { u"dolphin-emu"_s }, { u"-b"_s, u"-C"_s, u"Dolphin.Display.Fullscreen=True"_s, u"-e"_s, u"%file%"_s }, false },
        { u"duckstation"_s, u"DuckStation"_s, u"org.duckstation.DuckStation"_s, { u"duckstation-qt"_s, u"duckstation"_s }, { u"-batch"_s, u"-fullscreen"_s, u"--"_s, u"%file%"_s }, false },
        { u"eden"_s, u"Eden"_s, u"dev.eden_emu.eden"_s, { u"eden"_s }, { u"-f"_s, u"-g"_s, u"%file%"_s }, false },
        { u"flycast"_s, u"Flycast"_s, u"org.flycast.Flycast"_s, { u"flycast"_s }, { u"-config"_s, u"window:fullscreen=yes"_s, u"%file%"_s }, false },
        { u"mame"_s, u"MAME"_s, u"org.mamedev.MAME"_s, { u"mame"_s }, { u"-rompath"_s, u"%roms%"_s, u"-nowindow"_s, u"-skip_gameinfo"_s, u"%name%"_s }, false },
        { u"melonds"_s, u"melonDS"_s, u"net.kuribo64.melonDS"_s, { u"melonDS"_s, u"melonds"_s }, { u"-f"_s, u"%file%"_s }, true },
        { u"mgba"_s, u"mGBA"_s, u"io.mgba.mGBA"_s, { u"mgba-qt"_s, u"mgba"_s }, { u"-f"_s, u"%file%"_s }, true },
        { u"pcsx2"_s, u"PCSX2"_s, u"net.pcsx2.PCSX2"_s, { u"pcsx2-qt"_s, u"pcsx2"_s }, { u"-batch"_s, u"-fullscreen"_s, u"--"_s, u"%file%"_s }, false },
        { u"ppsspp"_s, u"PPSSPP"_s, u"org.ppsspp.PPSSPP"_s, { u"PPSSPPSDL"_s, u"PPSSPPQt"_s, u"ppsspp-sdl"_s, u"ppsspp-qt"_s, u"ppsspp"_s }, { u"--fullscreen"_s, u"%file%"_s }, false },
        { u"rpcs3"_s, u"RPCS3"_s, u"net.rpcs3.RPCS3"_s, { u"rpcs3"_s }, { u"--no-gui"_s, u"--fullscreen"_s, u"%file%"_s }, false },
        { u"scummvm"_s, u"ScummVM"_s, u"org.scummvm.ScummVM"_s, { u"scummvm"_s }, { u"-f"_s, u"-p"_s, u"%folder%"_s, u"%target%"_s }, false },
        // Its launcher passes on what comes after "--"; see start() for the emulator by itself
        { u"shadps4"_s, u"shadPS4"_s, u"net.shadps4.shadPS4"_s, { u"shadps4"_s, u"shadPS4QtLauncher"_s, u"shadps4-qtlauncher"_s }, { u"-d"_s, u"-g"_s, u"%file%"_s, u"--"_s, u"-f"_s, u"true"_s }, false },
        { u"vita3k"_s, u"Vita3K"_s, {}, { u"Vita3K"_s, u"vita3k"_s }, { u"-F"_s, u"-r"_s, u"%title%"_s }, false }, // it runs what's installed in it
        { u"xemu"_s, u"xemu"_s, u"app.xemu.xemu"_s, { u"xemu"_s }, { u"-full-screen"_s, u"-dvd_path"_s, u"%file%"_s }, false },
        { u"xenia"_s, u"Xenia"_s, {}, { u"xenia_edge"_s, u"xenia-edge"_s, u"xenia_canary"_s, u"xenia-canary"_s, u"xenia"_s }, { u"--fullscreen=true"_s, u"%file%"_s }, false },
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
        { u"wiiu"_s, u"Wii U"_s, { u"wiiu"_s, u"nintendowiiu"_s, u"cemu"_s }, { u"wua"_s, u"wud"_s, u"wux"_s, u"wuhb"_s, u"rpx"_s }, { u"cemu"_s }, {}, u"Nintendo - Wii U"_s, "41" },
        { u"wii"_s, u"Wii"_s, { u"wii"_s, u"nintendowii"_s }, { u"iso"_s, u"rvz"_s, u"wbfs"_s, u"wia"_s, u"gcz"_s, u"ciso"_s, u"wad"_s, u"dol"_s, u"elf"_s, u"bin"_s }, { u"dolphin"_s }, { u"dolphin"_s }, u"Nintendo - Wii"_s, "5" },
        { u"gc"_s, u"GameCube"_s, { u"gc"_s, u"gamecube"_s, u"nintendogamecube"_s, u"ngc"_s, u"dolphin"_s }, { u"iso"_s, u"rvz"_s, u"gcm"_s, u"gcz"_s, u"ciso"_s, u"wia"_s, u"tgc"_s, u"m3u"_s, u"dol"_s, u"elf"_s, u"bin"_s }, { u"dolphin"_s }, { u"dolphin"_s }, u"Nintendo - GameCube"_s, "21" },
        { u"n64"_s, u"Nintendo 64"_s, { u"n64"_s, u"nintendo64"_s }, QStringList{ u"z64"_s, u"n64"_s, u"v64"_s } + zip, {}, { u"mupen64plus_next"_s, u"parallel_n64"_s }, u"Nintendo - Nintendo 64"_s, "4" },
        { u"snes"_s, u"Super Nintendo"_s, { u"snes"_s, u"sfc"_s, u"supernintendo"_s, u"superfamicom"_s, u"supernintendoentertainmentsystem"_s, u"supernes"_s }, QStringList{ u"sfc"_s, u"smc"_s, u"fig"_s, u"swc"_s, u"bs"_s } + zip, {}, { u"snes9x"_s, u"bsnes"_s, u"bsnes_hd_beta"_s, u"mesen-s"_s, u"snes9x2010"_s }, u"Nintendo - Super Nintendo Entertainment System"_s, "19,58" },
        { u"nes"_s, u"NES"_s, { u"nes"_s, u"famicom"_s, u"fc"_s, u"nintendoentertainmentsystem"_s }, QStringList{ u"nes"_s, u"unf"_s, u"unif"_s, u"fds"_s } + zip, {}, { u"mesen"_s, u"nestopia"_s, u"fceumm"_s, u"quicknes"_s, u"rustynes"_s }, u"Nintendo - Nintendo Entertainment System"_s, "18,99,51" },
        { u"3ds"_s, u"Nintendo 3DS"_s, { u"3ds"_s, u"n3ds"_s, u"nintendo3ds"_s, u"azahar"_s, u"citra"_s }, { u"3ds"_s, u"cci"_s, u"cxi"_s, u"3dsx"_s, u"zcci"_s, u"zcxi"_s, u"z3dsx"_s }, { u"azahar"_s }, { u"azahar"_s, u"citra"_s }, u"Nintendo - Nintendo 3DS"_s, "37,137" },
        { u"nds"_s, u"Nintendo DS"_s, { u"nds"_s, u"ds"_s, u"nintendods"_s, u"melonds"_s }, QStringList{ u"nds"_s, u"srl"_s, u"dsi"_s } + zip, { u"melonds"_s }, { u"melondsds"_s, u"melonds"_s, u"desmume"_s }, u"Nintendo - Nintendo DS"_s, "20,159" },
        { u"gba"_s, u"Game Boy Advance"_s, { u"gba"_s, u"gameboyadvance"_s, u"nintendogameboyadvance"_s, u"mgba"_s }, QStringList{ u"gba"_s, u"agb"_s } + zip, { u"mgba"_s }, { u"mgba"_s, u"vba_next"_s, u"gpsp"_s }, u"Nintendo - Game Boy Advance"_s, "24" },
        { u"gbc"_s, u"Game Boy Color"_s, { u"gbc"_s, u"gameboycolor"_s, u"nintendogameboycolor"_s }, QStringList{ u"gbc"_s, u"cgb"_s } + zip, { u"mgba"_s }, { u"gambatte"_s, u"sameboy"_s, u"gearboy"_s, u"mgba"_s }, u"Nintendo - Game Boy Color"_s, "22,33" },
        { u"gb"_s, u"Game Boy"_s, { u"gb"_s, u"gameboy"_s, u"nintendogameboy"_s }, QStringList{ u"gb"_s, u"sgb"_s } + zip, { u"mgba"_s }, { u"gambatte"_s, u"sameboy"_s, u"gearboy"_s, u"mgba"_s }, u"Nintendo - Game Boy"_s, "33,22" },
        { u"vb"_s, u"Virtual Boy"_s, { u"virtualboy"_s, u"vb"_s }, QStringList{ u"vb"_s, u"vboy"_s } + zip, {}, { u"mednafen_vb"_s }, u"Nintendo - Virtual Boy"_s, "87" },
        { u"pokemini"_s, u"Pokémon Mini"_s, { u"pokemonmini"_s, u"pokemini"_s, u"pokmini"_s }, QStringList{ u"min"_s } + zip, {}, { u"pokemini"_s }, u"Nintendo - Pokemon Mini"_s, "166" },
        { u"ps4"_s, u"PlayStation 4"_s, { u"ps4"_s, u"playstation4"_s, u"sonyplaystation4"_s, u"shadps4"_s }, {}, { u"shadps4"_s }, {}, u"Sony - PlayStation 4"_s, "48" },
        { u"ps3"_s, u"PlayStation 3"_s, { u"ps3"_s, u"playstation3"_s, u"sonyplaystation3"_s, u"rpcs3"_s }, { u"iso"_s }, { u"rpcs3"_s }, {}, u"Sony - PlayStation 3"_s, "9" },
        { u"ps2"_s, u"PlayStation 2"_s, { u"ps2"_s, u"playstation2"_s, u"sonyplaystation2"_s, u"pcsx2"_s }, { u"iso"_s, u"chd"_s, u"cso"_s, u"zso"_s, u"bin"_s, u"img"_s, u"mdf"_s, u"gz"_s }, { u"pcsx2"_s }, { u"pcsx2"_s }, u"Sony - PlayStation 2"_s, "8" },
        { u"psx"_s, u"PlayStation"_s, { u"psx"_s, u"ps1"_s, u"psone"_s, u"playstation"_s, u"playstation1"_s, u"sonyplaystation"_s, u"duckstation"_s }, disc + QStringList{ u"pbp"_s }, { u"duckstation"_s }, { u"swanstation"_s, u"mednafen_psx_hw"_s, u"mednafen_psx"_s, u"pcsx_rearmed"_s }, u"Sony - PlayStation"_s, "7" },
        { u"psp"_s, u"PSP"_s, { u"psp"_s, u"playstationportable"_s, u"sonypsp"_s, u"sonyplaystationportable"_s, u"ppsspp"_s }, { u"iso"_s, u"cso"_s, u"chd"_s, u"pbp"_s }, { u"ppsspp"_s }, { u"ppsspp"_s }, u"Sony - PlayStation Portable"_s, "38" },
        { u"vita"_s, u"PlayStation Vita"_s, { u"vita"_s, u"psvita"_s, u"playstationvita"_s, u"sonyplaystationvita"_s, u"vita3k"_s }, {}, { u"vita3k"_s }, {}, u"Sony - PlayStation Vita"_s, "46" },
        { u"xbox"_s, u"Xbox"_s, { u"xbox"_s, u"ogxbox"_s, u"microsoftxbox"_s, u"xemu"_s }, { u"iso"_s }, { u"xemu"_s }, {}, u"Microsoft - Xbox"_s, "11" },
        { u"xbox360"_s, u"Xbox 360"_s, { u"xbox360"_s, u"x360"_s, u"360"_s, u"microsoftxbox360"_s, u"xenia"_s }, { u"iso"_s, u"xex"_s, u"zar"_s }, { u"xenia"_s }, { u"xenia_edge"_s }, u"Microsoft - Xbox 360"_s, "12" },
        { u"dreamcast"_s, u"Dreamcast"_s, { u"dreamcast"_s, u"dc"_s, u"segadreamcast"_s, u"flycast"_s }, { u"gdi"_s, u"cdi"_s, u"chd"_s, u"cue"_s, u"m3u"_s }, { u"flycast"_s }, { u"flycast"_s }, u"Sega - Dreamcast"_s, "23" },
        { u"saturn"_s, u"Saturn"_s, { u"saturn"_s, u"segasaturn"_s }, disc, {}, { u"mednafen_saturn"_s, u"kronos"_s, u"yabasanshiro"_s }, u"Sega - Saturn"_s, "32" },
        { u"md"_s, u"Mega Drive"_s, { u"megadrive"_s, u"genesis"_s, u"md"_s, u"segamegadrive"_s, u"segagenesis"_s, u"megadrivegenesis"_s }, QStringList{ u"md"_s, u"gen"_s, u"smd"_s, u"bin"_s } + zip, {}, { u"genesis_plus_gx"_s, u"picodrive"_s, u"blastem"_s }, u"Sega - Mega Drive - Genesis"_s, "29" },
        { u"segacd"_s, u"Mega-CD"_s, { u"segacd"_s, u"megacd"_s, u"segamegacd"_s }, disc, {}, { u"genesis_plus_gx"_s, u"picodrive"_s }, u"Sega - Mega-CD - Sega CD"_s, "78" },
        { u"32x"_s, u"32X"_s, { u"32x"_s, u"sega32x"_s }, QStringList{ u"32x"_s } + zip, {}, { u"picodrive"_s }, u"Sega - 32X"_s, "30" },
        { u"sms"_s, u"Master System"_s, { u"mastersystem"_s, u"sms"_s, u"segamastersystem"_s }, QStringList{ u"sms"_s } + zip, {}, { u"genesis_plus_gx"_s, u"gearsystem"_s, u"picodrive"_s }, u"Sega - Master System - Mark III"_s, "64" },
        { u"sg1000"_s, u"SG-1000"_s, { u"sg1000"_s, u"segasg1000"_s }, QStringList{ u"sg"_s } + zip, {}, { u"genesis_plus_gx"_s, u"gearsystem"_s, u"bluemsx"_s }, u"Sega - SG-1000"_s, "84" },
        { u"gg"_s, u"Game Gear"_s, { u"gamegear"_s, u"gg"_s, u"segagamegear"_s }, QStringList{ u"gg"_s } + zip, {}, { u"genesis_plus_gx"_s, u"gearsystem"_s, u"picodrive"_s }, u"Sega - Game Gear"_s, "35" },
        { u"pce"_s, u"PC Engine"_s, { u"pcengine"_s, u"tg16"_s, u"turbografx16"_s, u"pce"_s, u"turbografx"_s }, QStringList{ u"pce"_s, u"sgx"_s } + zip, {}, { u"mednafen_pce"_s, u"mednafen_pce_fast"_s }, u"NEC - PC Engine - TurboGrafx 16"_s, "86" },
        { u"pcecd"_s, u"PC Engine CD"_s, { u"pcenginecd"_s, u"pcecd"_s, u"turbografxcd"_s, u"tgcd"_s, u"tg16cd"_s, u"turbografx16cd"_s, u"pcenginecdrom"_s }, disc, {}, { u"mednafen_pce"_s, u"mednafen_pce_fast"_s, u"mednafen_supergrafx"_s, u"geargrafx"_s }, u"NEC - PC Engine CD - TurboGrafx-CD"_s, "150" },
        { u"ngpc"_s, u"Neo Geo Pocket"_s, { u"ngpc"_s, u"ngp"_s, u"neogeopocket"_s, u"neogeopocketcolor"_s }, QStringList{ u"ngc"_s, u"ngp"_s, u"ngpc"_s } + zip, {}, { u"mednafen_ngp"_s, u"race"_s }, u"SNK - Neo Geo Pocket Color"_s, "120,119" },
        { u"wswan"_s, u"WonderSwan"_s, { u"wonderswan"_s, u"wonderswancolor"_s, u"wswan"_s, u"wswanc"_s }, QStringList{ u"ws"_s, u"wsc"_s } + zip, {}, { u"mednafen_wswan"_s }, u"Bandai - WonderSwan Color"_s, "123,57" },
        { u"lynx"_s, u"Atari Lynx"_s, { u"lynx"_s, u"atarilynx"_s }, QStringList{ u"lnx"_s } + zip, {}, { u"handy"_s, u"mednafen_lynx"_s }, u"Atari - Lynx"_s, "61" },
        { u"a7800"_s, u"Atari 7800"_s, { u"atari7800"_s, u"a7800"_s }, QStringList{ u"a78"_s } + zip, {}, { u"prosystem"_s }, u"Atari - 7800"_s, "60" },
        { u"a2600"_s, u"Atari 2600"_s, { u"atari2600"_s, u"a2600"_s }, QStringList{ u"a26"_s, u"bin"_s } + zip, {}, { u"stella"_s, u"stella2014"_s, u"stella2023"_s }, u"Atari - 2600"_s, "59" },
        { u"jaguar"_s, u"Atari Jaguar"_s, { u"jaguar"_s, u"atarijaguar"_s }, QStringList{ u"j64"_s, u"jag"_s, u"rom"_s } + zip, {}, { u"virtualjaguar"_s }, u"Atari - Jaguar"_s, "62" },
        { u"a5200"_s, u"Atari 5200"_s, { u"atari5200"_s, u"a5200"_s }, QStringList{ u"a52"_s, u"bin"_s } + zip, {}, { u"a5200"_s, u"atari800"_s }, u"Atari - 5200"_s, "66" },
        { u"coleco"_s, u"ColecoVision"_s, { u"colecovision"_s, u"coleco"_s }, QStringList{ u"col"_s, u"cv"_s, u"rom"_s, u"bin"_s } + zip, {}, { u"gearcoleco"_s, u"bluemsx"_s }, u"Coleco - ColecoVision"_s, "68" },
        { u"intv"_s, u"Intellivision"_s, { u"intellivision"_s, u"intv"_s, u"mattelintellivision"_s }, QStringList{ u"int"_s, u"rom"_s, u"bin"_s } + zip, {}, { u"freeintv"_s }, u"Mattel - Intellivision"_s, "67" },
        { u"vectrex"_s, u"Vectrex"_s, { u"vectrex"_s, u"gcevectrex"_s }, QStringList{ u"vec"_s, u"bin"_s } + zip, {}, { u"vecx"_s }, u"GCE - Vectrex"_s, "70" },
        { u"3do"_s, u"3DO"_s, { u"3do"_s, u"panasonic3do"_s, u"3dointeractivemultiplayer"_s }, disc, {}, { u"opera"_s }, u"The 3DO Company - 3DO"_s, "50" },
        // Machines of the arcades. Their games are zips with short names; see arcadeTitle()
        { u"arcade"_s, u"Arcade"_s, { u"arcade"_s, u"mame"_s, u"fbneo"_s, u"finalburnneo"_s, u"fba"_s, u"fbalpha"_s, u"coinop"_s, u"cps"_s, u"cps1"_s, u"cps2"_s, u"cps3"_s, u"capcomplaysystem"_s }, { u"zip"_s, u"7z"_s }, { u"mame"_s }, { u"fbneo"_s, u"mame"_s, u"mame2003_plus"_s, u"mame2010"_s, u"mame2003"_s, u"mame2015"_s, u"mame2016"_s, u"fbalpha2012"_s, u"mame2000"_s }, u"FBNeo - Arcade Games|MAME"_s, "52" },
        { u"neogeo"_s, u"Neo Geo"_s, { u"neogeo"_s, u"snkneogeo"_s, u"neogeoaes"_s, u"neogeomvs"_s, u"aes"_s, u"mvs"_s }, { u"zip"_s, u"7z"_s, u"neo"_s }, { u"mame"_s }, { u"fbneo"_s, u"geolith"_s, u"mame"_s }, u"SNK - Neo Geo|FBNeo - Arcade Games"_s, "80,79,52" },
        { u"neocd"_s, u"Neo Geo CD"_s, { u"neogeocd"_s, u"neocd"_s, u"snkneogeocd"_s, u"ngcd"_s }, disc, {}, { u"neocd"_s, u"fbneo"_s }, u"SNK - Neo Geo CD"_s, "136" },
        { u"naomi"_s, u"NAOMI"_s, { u"naomi"_s, u"naomi2"_s, u"atomiswave"_s, u"seganaomi"_s, u"sammyatomiswave"_s }, { u"zip"_s, u"7z"_s, u"lst"_s }, { u"flycast"_s }, { u"flycast"_s }, u"Sega - Naomi|Sega - Naomi 2|Atomiswave|MAME"_s, "52" },
        // Home computers
        { u"dos"_s, u"DOS"_s, { u"dos"_s, u"msdos"_s, u"pcdos"_s, u"dosbox"_s, u"dosgames"_s }, { u"zip"_s, u"dosz"_s, u"iso"_s, u"chd"_s, u"cue"_s, u"m3u"_s }, {}, { u"dosbox_pure"_s }, u"DOS"_s, "13" },
        { u"amiga"_s, u"Amiga"_s, { u"amiga"_s, u"commodoreamiga"_s, u"amiga500"_s, u"amiga1200"_s }, QStringList{ u"adf"_s, u"adz"_s, u"dms"_s, u"ipf"_s, u"hdf"_s, u"hdz"_s, u"lha"_s, u"rp9"_s, u"m3u"_s } + zip, {}, { u"puae"_s, u"puae2021"_s }, u"Commodore - Amiga"_s, "16" },
        { u"cd32"_s, u"Amiga CD32"_s, { u"cd32"_s, u"amigacd32"_s, u"commodoreamigacd32"_s }, disc, {}, { u"puae"_s, u"puae2021"_s }, u"Commodore - CD32"_s, "114" },
        { u"c64"_s, u"Commodore 64"_s, { u"c64"_s, u"commodore64"_s }, QStringList{ u"d64"_s, u"g64"_s, u"t64"_s, u"tap"_s, u"crt"_s, u"prg"_s, u"p00"_s, u"d81"_s, u"nib"_s, u"m3u"_s } + zip, {}, { u"vice_x64sc"_s, u"vice_x64"_s }, u"Commodore - 64"_s, "15" },
        { u"msx"_s, u"MSX"_s, { u"msx"_s, u"msx1"_s, u"msx2"_s, u"microsoftmsx"_s, u"microsoftmsx2"_s }, QStringList{ u"mx1"_s, u"mx2"_s, u"rom"_s, u"dsk"_s, u"cas"_s, u"m3u"_s } + zip, {}, { u"bluemsx"_s, u"fmsx"_s }, u"Microsoft - MSX|Microsoft - MSX2"_s, "27,53" },
        // Not a console, but works like one: old PC games, by what was added in ScummVM
        { u"scummvm"_s, u"ScummVM"_s, { u"scummvm"_s }, { u"scummvm"_s }, { u"scummvm"_s }, { u"scummvm"_s }, u"ScummVM"_s, "13,6,14" },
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
    if (app.isEmpty())
        return false;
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

// AppImages lie wherever they were put, with the version in their names, so an update is another
// file. These are the usual places; the newest file counts.
static QString appImage(const QString &id)
{
    static QHash<QString, QFileInfo> known; // by the first word of the name
    static QElapsedTimer since;
    static QMutex guard;
    const QMutexLocker lock(&guard);
    if (!since.isValid() || since.elapsed() > 3000) {
        known.clear();
        const QString home = QDir::homePath() + u'/', downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        QStringList dirs{ home, home + ".local/bin"_L1, home + "bin"_L1, home + "Downloads"_L1, downloads, QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), u"/opt"_s };
        // In those, each may have a folder of its own
        for (const QLatin1StringView own : { "Applications"_L1, "AppImages"_L1, "Appimages"_L1, "appimages"_L1, "Apps"_L1, "Emulators"_L1, "emulators"_L1, "Emulation"_L1, "Games"_L1, "Games/Emulators"_L1, "Games/emulators"_L1, "Emulation/tools"_L1, ".local/share/applications"_L1 }) {
            const QDir dir(home + own);
            if (!dir.exists())
                continue;
            dirs << dir.path();
            for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                dirs << dir.filePath(sub);
        }
        dirs.removeDuplicates();
        for (const QString &dir : std::as_const(dirs))
            for (const QFileInfo &f : QDir(dir).entryInfoList({ u"*.appimage"_s }, QDir::Files | QDir::Executable)) {
                QString word;
                for (const QChar c : f.fileName().toLower()) {
                    if (!c.isLetterOrNumber())
                        break;
                    word += c;
                }
                if (const auto it = known.constFind(word); it == known.cend() || it->lastModified() < f.lastModified())
                    known.insert(word, f);
            }
        since.start();
    }
    if (const auto it = known.constFind(id); it != known.cend())
        return it->filePath();
    // "shadPS4QtLauncher", "melonDS2"
    QFileInfo best;
    for (auto it = known.cbegin(); id.size() > 4 && it != known.cend(); ++it)
        if (it.key().startsWith(id) && (best.filePath().isEmpty() || best.lastModified() < it->lastModified()))
            best = *it;
    return best.filePath();
}

QString Emulators::fileOf(const Program &p, const QString &way)
{
    return way == "native"_L1 ? nativeProgram(p.names) : way == "appimage"_L1 ? appImage(p.id) : way;
}

QString Emulators::wayOf(const Program &p) const
{
    const QString chosen = QSettings().value("emulators/"_L1 + p.id).toString();
    const bool native = !nativeProgram(p.names).isEmpty(), flatpak = hasFlatpak(p.flatpak);
    if (chosen.startsWith(u'/') && QFileInfo(chosen).isFile())
        return chosen;
    if (chosen == "flatpak"_L1 && flatpak)
        return chosen;
    // An update may have taken the place of the file that was chosen
    if ((chosen == "appimage"_L1 || chosen.endsWith(".appimage"_L1, Qt::CaseInsensitive) || (!native && !flatpak)) && !appImage(p.id).isEmpty())
        return u"appimage"_s;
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
        if (const QString file = appImage(p.id); !file.isEmpty())
            ways << QVariantMap{ { u"id"_s, u"appimage"_s }, { u"name"_s, u"AppImage"_s }, { u"file"_s, file } };
        const QString way = wayOf(p);
        if (way.startsWith(u'/'))
            ways << QVariantMap{ { u"id"_s, way }, { u"name"_s, QFileInfo(way).fileName() } };
        QStringList names;
        QString lacks;
        for (const Console &c : consoles())
            if (c.emulators.contains(p.id)) {
                names << c.name;
                if (lacks.isEmpty() && !way.isEmpty())
                    lacks = needs(c.id, p.id);
            }
        out << QVariantMap{ { u"id"_s, p.id }, { u"name"_s, p.name }, { u"found"_s, !way.isEmpty() }, { u"way"_s, way }, { u"ways"_s, ways }, { u"needs"_s, lacks },
                            { u"consoles"_s, p.id == "retroarch"_L1 && !way.isEmpty() ? (cores().size() == 1 ? tr("1 core") : tr("%1 cores").arg(cores().size())) : names.join(u", "_s) } };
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

static QString dataOf(const QString &flatpak, bool sandboxed)
{
    return sandboxed ? QDir::homePath() + "/.var/app/"_L1 + flatpak + "/data"_L1 : QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

static QString textOf(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(8000000)) : QString();
}

// One line of an emulator's settings: name = value, name: value, with or without quotes
static QString setting(const QString &text, const QString &name)
{
    const QRegularExpression line(u"^\\s*%1\\s*[=:]\\s*(?:\"([^\"\\r\\n]*)\"|'([^'\\r\\n]*)'|([^\\r\\n]*))"_s.arg(QRegularExpression::escape(name)), QRegularExpression::MultilineOption);
    const auto m = line.match(text);
    return (m.captured(1) + m.captured(2) + m.captured(3)).trimmed();
}

// A folder from RetroArch's settings, when it was changed
static QString retroFolder(const QString &name, bool sandboxed)
{
    QString dir = setting(textOf(configOf(u"org.libretro.RetroArch"_s, sandboxed) + "/retroarch/retroarch.cfg"_L1), name);
    if (dir.startsWith("~/"_L1))
        dir = QDir::homePath() + dir.mid(1);
    return dir.startsWith(u'/') ? dir : QString();
}

// DuckStation has everything in one place, the regular one mostly not among the settings
static QString duckFolder(bool sandboxed)
{
    const QString config = configOf(u"org.duckstation.DuckStation"_s, sandboxed) + "/duckstation"_L1;
    return sandboxed || QFileInfo(config).isDir() ? config : dataOf({}, false) + "/duckstation"_L1;
}

// Where Vita3K has the console's drives
static QString vitaFolder()
{
    QString at = setting(textOf(configOf({}, false) + "/Vita3K/config.yml"_L1), u"pref-path"_s);
    while (at.endsWith(u'/'))
        at.chop(1);
    return at.startsWith(u'/') ? at : dataOf({}, false) + "/Vita3K/Vita3K"_L1;
}

// The folders of games in MAME's settings, for as long as those were written
static QStringList mameFolders(bool sandboxed)
{
    const QString root = sandboxed ? QDir::homePath() + "/.var/app/org.mamedev.MAME/.mame"_L1 : QDir::homePath() + "/.mame"_L1;
    static const QRegularExpression line(u"^rompath\\s+\"?([^\"\\r\\n]+)"_s, QRegularExpression::MultilineOption);
    QStringList out;
    for (QString dir : line.match(textOf(root + "/mame.ini"_L1)).captured(1).split(u';', Qt::SkipEmptyParts)) {
        dir = dir.trimmed().replace("$HOME"_L1, QDir::homePath());
        out << (dir.startsWith(u'/') ? QDir::cleanPath(dir) : root + u'/' + dir);
    }
    return out;
}

// The folders RetroArch loads cores from
static QStringList coreFolders(bool sandboxed)
{
    const QString config = configOf(u"org.libretro.RetroArch"_s, sandboxed) + "/retroarch"_L1;
    QStringList out;
    if (const QString dir = retroFolder(u"libretro_directory"_s, sandboxed); !dir.isEmpty())
        out << dir;
    out << config + "/cores"_L1;
    if (!sandboxed)
        out << u"/usr/lib/libretro"_s << u"/usr/lib64/libretro"_s << u"/usr/lib/x86_64-linux-gnu/libretro"_s << u"/usr/local/lib/libretro"_s;
    // NixOS has them next to the RetroArch they were put together with
    if (const QString own = sandboxed ? QString() : QStandardPaths::findExecutable(u"retroarch"_s); !own.isEmpty())
        out << QDir::cleanPath(QFileInfo(own).canonicalPath() + "/../lib/retroarch/cores"_L1);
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
        { u"handy"_s, u"Handy"_s }, { u"prosystem"_s, u"ProSystem"_s }, { u"xenia_edge"_s, u"Xenia Edge"_s }, { u"fbneo"_s, u"FinalBurn Neo"_s }, { u"mame"_s, u"MAME"_s },
        { u"neocd"_s, u"NeoCD"_s }, { u"opera"_s, u"Opera"_s }, { u"virtualjaguar"_s, u"Virtual Jaguar"_s }, { u"gearcoleco"_s, u"Gearcoleco"_s }, { u"freeintv"_s, u"FreeIntv"_s },
        { u"pokemini"_s, u"PokeMini"_s }, { u"bluemsx"_s, u"blueMSX"_s }, { u"dosbox_pure"_s, u"DOSBox-pure"_s }, { u"puae"_s, u"PUAE"_s }, { u"vice_x64sc"_s, u"VICE x64sc"_s },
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
        dirs << u"/usr/share/libretro/info"_s << u"/usr/local/share/libretro/info"_s << Host::named("PELIHALLI_CORE_INFO");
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
    const QStringList called = c->covers.split(u'|', Qt::SkipEmptyParts);
    for (const QString &core : here)
        if (const QStringList its = fitting.contains(core) ? QStringList() : coreInfo(core, sandboxed).consoles; std::any_of(its.cbegin(), its.cend(), [&called](const QString &n) { return called.contains(n); }))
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

QString Emulators::resolve(const QString &id, const QString &wanted) const
{
    if (!wanted.isEmpty())
        for (const QVariant &v : choices(id))
            if (v.toMap().value(u"id"_s) == wanted)
                return wanted;
    return choice(id);
}

QString Emulators::needs(const QString &id, const QString &wanted) const
{
    const QString use = resolve(id, wanted);
    const Program *p = program(use.section(u':', 0, 0));
    if (!p)
        return {};
    const bool sandboxed = wayOf(*p) == "flatpak"_L1;
    const QString config = configOf(p->flatpak, sandboxed), core = use.section(u':', 1);
    const auto holds = [](const QString &folder, qint64 atLeast, const QStringList &names = {}) {
        for (const QFileInfo &f : QDir(folder).entryInfoList(QDir::Files))
            if (f.size() >= atLeast && (names.isEmpty() || QDir::match(names, f.fileName())))
                return true;
        return false;
    };
    // Set to another folder in its settings, or the usual one
    const auto place = [](const QString &root, const QString &set, const QString &usual) {
        return set.isEmpty() ? root + u'/' + usual : set.startsWith(u'/') ? Importer::realPath(set) : root + u'/' + set;
    };
    const auto say = [&](const QString &what, const QString &where) { return tr("%1 needs %2, from your own console. It looks in %3").arg(p->name, what, where.startsWith(QDir::homePath() + u'/') ? u'~' + where.mid(QDir::homePath().size()) : where); };
    // One that was never opened asks for what it needs by itself
    if (p->id == "duckstation"_L1) {
        const QString root = duckFolder(sandboxed), text = textOf(root + "/settings.ini"_L1);
        const QString at = place(root, setting(text, u"SearchDirectory"_s), u"bios"_s);
        return text.isEmpty() || holds(at, 262144) ? QString() : say(tr("a BIOS"), at);
    }
    if (p->id == "pcsx2"_L1) {
        const QString root = config + "/PCSX2"_L1, text = textOf(root + "/inis/PCSX2.ini"_L1);
        const QString at = place(root, setting(text, u"Bios"_s), u"bios"_s);
        return text.isEmpty() || holds(at, 1000000) ? QString() : say(tr("a BIOS"), at);
    }
    if (p->id == "xemu"_L1) {
        const QString file = dataOf(p->flatpak, sandboxed) + "/xemu/xemu/xemu.toml"_L1, text = textOf(file);
        QStringList missing;
        for (const auto &[key, name] : { std::pair(u"bootrom_path"_s, tr("the MCPX boot ROM")), std::pair(u"flashrom_path"_s, tr("a BIOS")), std::pair(u"hdd_path"_s, tr("a hard disk image")) })
            if (const QString at = setting(text, key); at.isEmpty() || !QFileInfo::exists(Importer::realPath(at)))
                missing << name;
        return text.isEmpty() || missing.isEmpty() ? QString() : tr("xemu needs %1. Choose the files in its settings, under System.").arg(missing.join(u", "_s));
    }
    if (p->id == "rpcs3"_L1) {
        const QString root = config + "/rpcs3"_L1;
        const QString moved = setting(textOf(root + "/vfs.yml"_L1), u"/dev_flash/"_s);
        if (!QFileInfo(root).isDir() || (!moved.isEmpty() && !moved.startsWith(u'$')) || !QDir(root + "/dev_flash/sys"_L1).isEmpty())
            return {};
        return tr("RPCS3 needs the PlayStation 3's firmware, which Sony offers on its site. Install it in RPCS3, under File.");
    }
    if (p->id == "eden"_L1) {
        const QString root = dataOf(p->flatpak, sandboxed) + "/eden"_L1;
        return !QFileInfo(root).isDir() || holds(root + "/keys"_L1, 1, { u"prod.keys"_s }) ? QString() : say(tr("the file prod.keys"), root + "/keys"_L1);
    }
    if (p->id == "vita3k"_L1)
        return !QFileInfo(vitaFolder()).isDir() || !QDir(vitaFolder() + "/vs0"_L1).isEmpty() ? QString()
               : tr("Vita3K needs the PlayStation Vita's firmware, which Sony offers on its site. Install it in Vita3K, under File.");
    if (p->id == "retroarch"_L1) {
        // Cores that can do without have their own stand-in for it
        static const QHash<QString, QStringList> files{
            { u"psx"_s, { u"scph*.bin"_s, u"ps1_rom.bin"_s, u"psxonpsp660.bin"_s, u"openbios.bin"_s } },
            { u"saturn"_s, { u"sega_101.bin"_s, u"mpr-17933.bin"_s, u"saturn_bios.bin"_s, u"sega1003.bin"_s } },
            { u"segacd"_s, { u"bios_CD_?.bin"_s } },
            { u"ps2"_s, { u"*"_s } },
            { u"pcecd"_s, { u"syscard3.pce"_s, u"syscard2.pce"_s, u"syscard1.pce"_s, u"gexpress.pce"_s } },
            { u"3do"_s, { u"panafz1.bin"_s, u"panafz10*.bin"_s, u"goldstar.bin"_s, u"sanyotry.bin"_s } },
            { u"coleco"_s, { u"colecovision.rom"_s } },
            { u"intv"_s, { u"exec.bin"_s } },
            { u"neocd"_s, { u"neocd_z.rom"_s, u"neocd*.rom"_s, u"neocd.bin"_s, u"front-sp1.bin"_s, u"top-sp1.bin"_s } },
            { u"neogeo"_s, { u"neogeo.zip"_s } },
            { u"cd32"_s, { u"kick40060.CD32"_s } },
        };
        static const QStringList without{ u"pcsx_rearmed"_s, u"yabasanshiro"_s };
        const QString system = retroFolder(u"system_directory"_s, sandboxed), root = system.isEmpty() ? config + "/retroarch/system"_L1 : system;
        const QString at = root + (id == "ps2"_L1 ? "/pcsx2/bios"_L1 : id == "neocd"_L1 && core == "neocd"_L1 ? "/neocd"_L1 : ""_L1);
        if (core == "bluemsx"_L1) // has the computers' system files in folders, for all that it runs
            return QFileInfo(root + "/Machines"_L1).isDir() ? QString() : tr("RetroArch needs blueMSX's system files. Download them in it, under Online Updater, Core System Files Downloader.");
        if (id == "neocd"_L1 && core != "neocd"_L1)
            return holds(at, 1, { u"neocdz.zip"_s }) || holds(at + "/fbneo"_L1, 1, { u"neocdz.zip"_s }) ? QString() : say(tr("a BIOS (%1)").arg(u"neocdz.zip"_s), at);
        if (id == "neogeo"_L1) { // it may as well be with the games
            QStringList dirs{ at + "/fbneo"_L1, at + "/mame/roms"_L1 };
            for (const Folder &f : m_folders)
                if (f.console == "neogeo"_L1 || f.console == "arcade"_L1)
                    dirs << f.path;
                else if (f.console == several)
                    for (const QString &sub : QDir(f.path).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                        dirs << f.path + u'/' + sub;
            for (const QString &dir : std::as_const(dirs))
                if (QFileInfo::exists(dir + "/neogeo.zip"_L1))
                    return {};
        }
        if (id == "intv"_L1 && holds(at, 1, { u"exec.bin"_s }) && !holds(at, 1, { u"grom.bin"_s }))
            return say(tr("a BIOS (%1)").arg(u"grom.bin"_s), at);
        if (!files.contains(id) || without.contains(core) || holds(at, 1, files.value(id)) || (id == "saturn"_L1 && holds(at + "/kronos"_L1, 1)))
            return {};
        return say(tr("a BIOS (%1)").arg(files.value(id).first().contains(u'*') || files.value(id).first().contains(u'?') ? files.value(id).join(u", "_s).replace(u"scph*.bin"_s, u"scph5501.bin"_s).replace(u"bios_CD_?.bin"_s, u"bios_CD_E.bin"_s).replace(u"panafz10*.bin"_s, u"panafz10.bin"_s).replace(u"neocd*.rom"_s, u"neocd_f.rom"_s).replace(u"*"_s, tr("any version")) : files.value(id).join(u", "_s)), at);
    }
    return {};
}

bool Emulators::there(const Game &g)
{
    const QFileInfo file(g.path);
    return file.isFile() || (g.platform == "scummvm"_L1 && g.path.endsWith(".scummvm"_L1) && QFileInfo(file.path()).isDir());
}

Emulators::Start Emulators::start(const QString &id, const QString &file, const QString &wanted) const
{
    Start out;
    const Console *c = console(id);
    if (!c)
        return { {}, false, tr("That console isn't known.") };
    const QString use = resolve(id, wanted);
    if (use.isEmpty()) {
        out.error = missing(id);
        return out;
    }
    const Program &p = *program(use.section(u':', 0, 0));
    const QString way = wayOf(p), core = use.section(u':', 1);
    out.flatpak = way == "flatpak"_L1;
    out.name = p.name;
    if (!core.isEmpty()) {
        const QString at = configOf(p.flatpak, out.flatpak) + "/retroarch"_L1, states = retroFolder(u"savestate_directory"_s, out.flatpak);
        out.name += " · "_L1 + (coreInfo(core, out.flatpak).name.isEmpty() ? coreName(core) : coreInfo(core, out.flatpak).name);
        out.retro = true;
        out.about = { at, states.isEmpty() ? at + "/states"_L1 : states, setting(textOf(at + "/retroarch.cfg"_L1), u"savestates_in_content_dir"_s) == "true"_L1, coreInfo(core, out.flatpak).name };
    }
    // The real place: a link may lead somewhere the sandbox isn't let into
    const QString folder = QFileInfo(QFileInfo(file).path()).canonicalFilePath(), real = QFileInfo::exists(file) ? QFileInfo(file).canonicalFilePath() : folder + u'/' + QFileInfo(file).fileName();
    if (out.flatpak) {
        out.command << u"flatpak"_s << u"run"_s;
        // Several of them can't see the games by themselves. This lets it into their folder, for
        // this one time. What's in its own folder it sees anyway, and must stay writable.
        QString root = QFileInfo(real).absolutePath();
        for (const QLatin1StringView inner : { "/USRDIR"_L1, "/PS3_GAME"_L1 }) // a PlayStation 3 game is all of its folder
            if (root.endsWith(inner))
                root.chop(inner.size());
        if (id == "wiiu"_L1 && root.endsWith("/code"_L1) && real.endsWith(".rpx"_L1, Qt::CaseInsensitive)) // and so is a Wii U's
            root.chop(5);
        if (!root.startsWith(QDir::homePath() + "/.var/app/"_L1 + p.flatpak + u'/'))
            out.command << "--filesystem="_L1 + QString(root).replace(u'\\', "\\\\"_L1).replace(u':', "\\:"_L1) + (p.savesBeside ? QString() : u":ro"_s);
        out.command << p.flatpak;
    } else {
        out.command << fileOf(p, way);
    }
    QStringList arguments = p.arguments;
    if (p.id == "shadps4"_L1 && !out.flatpak && !out.command.last().contains("qtlauncher"_L1, Qt::CaseInsensitive))
        arguments = { u"-g"_s, u"%file%"_s, u"-f"_s, u"true"_s };
    // The file says which game it is, as other programs write them, or its name does
    const QString target = [&] {
        QFile f(real);
        const QString said = id == "scummvm"_L1 && f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(200)).section(u'\n', 0, 0).trimmed() : QString();
        static const QRegularExpression plain(u"^[A-Za-z0-9_][A-Za-z0-9_:.-]*$"_s);
        return plain.match(said).hasMatch() ? said : QFileInfo(real).completeBaseName();
    }();
    // Its own folders as well, as the BIOS may be in one of them
    const auto roms = [&] {
        QStringList dirs{ folder, QFileInfo(folder).path() };
        for (const QString &dir : mameFolders(out.flatpak))
            if (!dirs.contains(dir))
                dirs << dir;
        return dirs.join(u';');
    };
    for (const QString &a : std::as_const(arguments))
        out.command << (a == "%name%"_L1 ? QFileInfo(real).completeBaseName() : a == "%roms%"_L1 ? roms() : a == "%file%"_L1 ? real : a == "%folder%"_L1 ? folder : a == "%title%"_L1 ? QFileInfo(folder).fileName() : a == "%target%"_L1 ? target : a == "%core%"_L1 ? coreFile(core, out.flatpak) : a);
    return out;
}

QString Emulators::open(const QString &id) const
{
    const Program *p = program(id.section(u':', 0, 0));
    const QString way = p ? wayOf(*p) : QString();
    if (way.isEmpty())
        return tr("That emulator wasn't found.");
    QStringList command = way == "flatpak"_L1 ? QStringList{ u"flatpak"_s, u"run"_s, p->flatpak } : QStringList{ fileOf(*p, way) };
    QProcess run;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    command = Host::fit(command, env);
    run.setProcessEnvironment(env);
    run.setProgram(command.takeFirst());
    run.setArguments(command);
    run.setWorkingDirectory(QDir::homePath());
    run.setStandardOutputFile(QProcess::nullDevice());
    run.setStandardErrorFile(QProcess::nullDevice());
    return run.startDetached() ? QString() : tr("%1 couldn't be started: %2").arg(p->name, run.errorString());
}

// ---- Games

// What the file of an arcade machine's game is called stands for a title: "sf2" is Street Fighter II.
// The emulators go by that name, so it can't be renamed to one that says more. The list is in the
// order of its bytes, a line for each: the name, and after a tab the title. Without a title it's a
// BIOS or a device.
static QString arcadeTitle(const QString &file, bool *part = nullptr)
{
    static const QByteArray all = [] {
        QFile f(u":/data/arcade.txt"_s);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }();
    const QByteArray name = QFileInfo(file).completeBaseName().toLower().toUtf8();
    if (name.isEmpty() || name.startsWith('#'))
        return {};
    for (qsizetype low = 0, high = all.size(); low < high;) {
        const qsizetype middle = low + (high - low) / 2, begin = middle ? all.lastIndexOf('\n', middle - 1) + 1 : 0;
        qsizetype end = all.indexOf('\n', begin);
        if (end < 0)
            end = all.size();
        const QByteArrayView line = QByteArrayView(all).sliced(begin, end - begin);
        const qsizetype tab = line.indexOf('\t');
        const QByteArrayView here = tab < 0 ? line : line.first(tab);
        if (here == name) {
            if (part)
                *part = tab < 0;
            return tab < 0 ? QString() : QString::fromUtf8(line.sliced(tab + 1));
        }
        here < name ? low = end + 1 : high = begin;
    }
    return {};
}

static bool fromArcade(const QString &console)
{
    return console == "arcade"_L1 || console == "neogeo"_L1 || console == "naomi"_L1;
}

QString Emulators::titled(const QString &console, const QString &file)
{
    if (fromArcade(console))
        if (const QString title = arcadeTitle(file); !title.isEmpty())
            return QString(title).replace(u'/', u'_') + u'.'; // as the usual lists of games write it
    return file;
}

QString Emulators::gameName(const QString &console, const QString &file)
{
    const QString name = cleanName(titled(console, file));
    // "Aero Fighters 2 / Sonic Wings 2": elsewhere it goes by the first
    return fromArcade(console) ? name.section(" _ "_L1, 0, 0) : name;
}

QString Emulators::cleanName(const QString &file)
{
    QString name = QFileInfo(file).completeBaseName();
    if (name.endsWith(".xiso"_L1, Qt::CaseInsensitive))
        name.chop(5);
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
    // An Xbox disc's own file system. The 360's is the same, so its first program tells. A whole disc
    // of that one has something else in front of it.
    for (const qint64 from : { 0x0, 0xFB20, 0x20600, 0x2080000, 0xFD90000 }) {
        f.seek(from + 0x10000);
        const QByteArray xbox = f.read(28);
        if (!xbox.startsWith("MICROSOFT*XBOX*MEDIA") || xbox.size() != 28)
            continue;
        f.seek(from + qint64(qFromLittleEndian<quint32>(xbox.constData() + 20)) * 2048);
        const QByteArray files = f.read(std::min<quint32>(qFromLittleEndian<quint32>(xbox.constData() + 24), 1048576)).toLower();
        return files.contains("default.xex") ? u"xbox360"_s : files.contains("default.xbe") ? u"xbox"_s : QString();
    }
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

// An Xbox 360 game from its store or its hard disk: one file without an ending, which says what's in it
struct Package { bool game = false; QString name, disc; };

static Package packageIn(const QString &file)
{
    Package out;
    QFile f(file);
    if (f.size() < 0x171A || !f.open(QIODevice::ReadOnly))
        return out;
    const QByteArray d = f.read(4);
    if (d != "LIVE" && d != "PIRS" && d != "CON ")
        return out;
    const QByteArray all = d + f.read(0x171A - 4);
    if (all.size() < 0x171A)
        return out;
    // A game from a disc, one for the 360, from the arcade, a demo and an independent one. The rest
    // is add-ons, updates, saves and such
    const quint32 kind = qFromBigEndian<quint32>(all.constData() + 0x344);
    out.game = kind == 0x4000 || kind == 0x7000 || kind == 0xD0000 || kind == 0x80000 || kind == 0x2000000;
    const auto text = [&all](qsizetype at) {
        QString s;
        for (qsizetype i = at; i < at + 256 && i + 1 < 0x1711; i += 2) {
            const quint16 c = qFromBigEndian<quint16>(all.constData() + i);
            if (!c)
                break;
            s += QChar(c);
        }
        return s.simplified();
    };
    out.name = text(0x411);
    if (out.name.isEmpty())
        out.name = text(0x1691);
    if (const int number = uchar(all.at(0x366)), of = uchar(all.at(0x367)); of > 1 && number)
        out.disc = u"(Disc %1)"_s.arg(number);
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

// Consoles whose games are folders with a certain file in them, or come from an emulator's own list
static bool asFolders(const QString &console)
{
    static const QStringList all{ u"ps3"_s, u"ps4"_s, u"vita"_s, u"wiiu"_s, u"scummvm"_s };
    return all.contains(console);
}

// The folder that is all of such a game; "" for a game that's one file
static QString rootOf(const Game &g)
{
    const QString at = g.path.section(u'/', 0, -2);
    if (g.platform == "ps3"_L1)
        return g.path.section(g.path.contains("/PS3_GAME/"_L1) ? u"/PS3_GAME/"_s : u"/USRDIR/"_s, 0, 0);
    if (g.platform == "ps4"_L1 || g.platform == "vita"_L1 || g.platform == "scummvm"_L1 || (g.platform == "xbox360"_L1 && g.path.endsWith(".xex"_L1, Qt::CaseInsensitive)))
        return at;
    return g.platform == "wiiu"_L1 && at.endsWith("/code"_L1) ? at.chopped(5) : QString();
}

// PlayStation 4 and Vita games look the same, but the Vita's have to be installed in Vita3K
static bool sonyIn(const QDir &dir, QList<Game> &out)
{
    const QString eboot = dir.filePath(u"eboot.bin"_s);
    QFile sfo(dir.filePath(u"sce_sys/param.sfo"_s));
    if (!QFileInfo::exists(eboot) || !sfo.open(QIODevice::ReadOnly))
        return false;
    const auto about = Emulators::readSfo(sfo.read(65536));
    const bool installed = dir.path().contains("/ux0/app/"_L1), vita = about.value(u"TITLE_ID"_s).startsWith("PCS"_L1) || installed;
    // Updates and add-ons have the same files next to the game's
    if (!about.value(u"CATEGORY"_s, u"gd"_s).startsWith("gd"_L1) || (vita && !installed))
        return true;
    const QString title = about.value(u"TITLE"_s).simplified();
    Game g = made(vita ? u"vita"_s : u"ps4"_s, dir.dirName(), title.isEmpty() ? dir.dirName() : title, eboot, 0);
    for (const QString &picture : { u"sce_sys/pic1.png"_s, u"sce_sys/pic0.png"_s })
        if (g.hero.isEmpty() && QFileInfo::exists(dir.filePath(picture)))
            g.hero = dir.filePath(picture);
    out << g;
    return true;
}

// A Wii U game that was unpacked: code, content and meta
static bool wiiuIn(const QDir &dir, QList<Game> &out)
{
    const QString code = dir.filePath(u"code"_s), about = textOf(dir.filePath(u"meta/meta.xml"_s));
    const QStringList programs = QDir(code).entryList({ u"*.rpx"_s }, QDir::Files);
    if (about.isEmpty() || (programs.isEmpty() && !QFileInfo(code).isDir()))
        return false;
    const auto value = [&about](const QString &name) {
        return QRegularExpression(u"<%1[^>]*>([^<]*)<"_s.arg(name)).match(about).captured(1).replace("&lt;"_L1, "<"_L1).replace("&gt;"_L1, ">"_L1).replace("&quot;"_L1, "\""_L1).replace("&apos;"_L1, "'"_L1).replace("&amp;"_L1, "&"_L1).simplified();
    };
    const QString id = value(u"title_id"_s);
    if (programs.isEmpty() || id.startsWith("0005000E"_L1, Qt::CaseInsensitive) || id.startsWith("0005000C"_L1, Qt::CaseInsensitive)) // an update, or add-ons
        return true;
    const QString title = value(u"longname_en"_s);
    out << made(u"wiiu"_s, id.isEmpty() ? dir.dirName() : id, title.isEmpty() ? Emulators::cleanName(dir.dirName() + u'.') : title, code + u'/' + programs.first(), 0);
    return true;
}

// The games that were added in ScummVM
static void scummIn(const QString &ini, QList<Game> &out)
{
    QString section;
    QHash<QString, QString> about;
    const auto took = [&] {
        const QString at = QDir::cleanPath(Importer::realPath(about.value(u"path"_s)));
        if (section.isEmpty() || !at.startsWith(u'/') || (!about.contains(u"gameid"_s) && !about.contains(u"engineid"_s)))
            return;
        // "Salt Island (CD/DOS/English)"
        const QString all = about.value(u"description"_s).simplified();
        const qsizetype marks = all.indexOf(" ("_L1);
        const QString name = marks > 0 ? all.first(marks) : all;
        out << made(u"scummvm"_s, section, name.isEmpty() ? section : name, at + u'/' + section + ".scummvm"_L1, 0);
        out.last().version = marks > 0 ? all.mid(marks + 1) : QString();
        if (!QFileInfo(at).isDir())
            out.removeLast();
    };
    for (const QString &raw : textOf(ini).split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith(u'[') && line.endsWith(u']')) {
            took();
            section = line.sliced(1, line.size() - 2);
            about.clear();
        } else if (const qsizetype at = line.indexOf(u'='); at > 0 && !line.startsWith(u'#')) {
            about.insert(line.first(at).trimmed(), line.mid(at + 1).trimmed());
        }
    }
    took();
}

static void foldersIn(const QDir &dir, const QString &console, int depth, QList<Game> &out)
{
    if (console == "scummvm"_L1 || console.isEmpty())
        if (const QString ini = dir.filePath(u"scummvm.ini"_s); QFileInfo::exists(ini))
            scummIn(ini, out);
    if (console != "scummvm"_L1) {
        QList<Game> here;
        const bool ends = sonyIn(dir, here) || wiiuIn(dir, here);
        for (const Game &g : std::as_const(here))
            if (console.isEmpty() || g.platform == console)
                out << g;
        if (ends || depth <= 0)
            return;
        for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            foldersIn(QDir(dir.filePath(sub)), console, depth - 1, out);
    }
}

// ---- Versions and discs

QString Emulators::setOf(const Game &g)
{
    if (g.source != "rom"_L1)
        return {};
    const bool package = g.platform == "xbox360"_L1 && QFileInfo(g.path).suffix().isEmpty();
    const QString plain = Online::plainName(rootOf(g).isEmpty() && !package ? gameName(g.platform, g.path) : g.name);
    return plain.isEmpty() ? QString() : g.platform + u'\n' + plain;
}

QStringList Emulators::tags(const Game &g)
{
    QStringList out;
    if (g.platform == "ps3"_L1 || g.platform == "ps4"_L1 || g.platform == "vita"_L1)
        return { rootOf(g).section(u'/', -1) };
    static const QRegularExpression mark(u"\\(([^)]+)\\)|\\[([^\\]]+)\\]"_s), languages(u"^[A-Z][a-z](-[A-Za-z]+)?([,+][A-Z][a-z](-[A-Za-z]+)?)+$"_s), number(u"^(!|v?\\d+|[0-9A-Fa-f]{16}|Track.*)$"_s);
    const bool told = (g.platform == "scummvm"_L1 || g.platform == "xbox360"_L1) && !g.version.isEmpty();
    const QString root = g.platform == "xbox360"_L1 ? rootOf(g) : QString();
    const QString from = told ? g.version : !root.isEmpty() ? root.section(u'/', -1) : QFileInfo(titled(g.platform, g.path)).completeBaseName();
    for (auto it = mark.globalMatch(from); it.hasNext();) {
        const auto m = it.next();
        const QString tag = (m.captured(1) + m.captured(2)).simplified();
        if (!languages.match(tag).hasMatch() && !number.match(tag).hasMatch() && !out.contains(tag))
            out << tag;
    }
    return out;
}

QStringList Emulators::labels(const QList<const Game *> &versions)
{
    QList<QStringList> all;
    for (const Game *g : versions)
        all << tags(*g);
    QStringList out;
    for (qsizetype i = 0; i < all.size(); ++i) {
        QStringList own = all.at(i);
        own.removeIf([&all](const QString &t) { return std::all_of(all.begin(), all.end(), [&t](const QStringList &o) { return o.contains(t); }); });
        out << (own.isEmpty() ? all.at(i) : own).join(u", "_s);
        if (out.last().isEmpty())
            out.last() = QFileInfo(versions.at(i)->path).completeBaseName();
    }
    const QStringList plain = out;
    for (qsizetype i = 0; i < out.size(); ++i)
        if (plain.count(plain.at(i)) > 1) {
            const QString kind = QFileInfo(versions.at(i)->path).suffix().toLower();
            const auto same = std::count_if(versions.begin(), versions.end(), [&](const Game *o) { return QFileInfo(o->path).suffix().toLower() == kind; });
            out[i] += " ("_L1 + (same > 1 ? QFileInfo(versions.at(i)->path).dir().dirName() : kind) + u')';
        }
    return out;
}

bool Emulators::before(const Game &a, const Game &b)
{
    static const bool american = QLocale::system().territory() == QLocale::UnitedStates || QLocale::system().territory() == QLocale::Canada;
    static const QRegularExpression disc(u"^(?:Disc|Disk|CD) ([0-9A-Z]+)"_s, QRegularExpression::CaseInsensitiveOption), trial(u"^(bootleg|Beta|Demo|Proto|Sample|Kiosk|Promo|Unl|Hack|Pirate|T[+-]|b\\d*$|h\\d)"_s, QRegularExpression::CaseInsensitiveOption),
        revision(u"^(?:Rev|v) ?([0-9A-Z.]+)$"_s, QRegularExpression::CaseInsensitiveOption);
    const auto rank = [](const Game &g) {
        int number = 0, unfinished = 0, region = 4;
        QString newer;
        for (const QString &tag : tags(g)) {
            if (const auto m = disc.match(tag); m.hasMatch()) {
                const QString n = m.captured(1);
                number = n.at(0).isDigit() ? n.toInt() : n.at(0).toUpper().unicode() - 'A' + 1;
            } else if (const auto m = revision.match(tag); m.hasMatch()) {
                newer = m.captured(1).toUpper();
            }
            unfinished |= trial.match(tag).hasMatch();
            const QStringList order = american ? QStringList{ u"USA"_s, u"World"_s, u"Europe"_s } : QStringList{ u"Europe"_s, u"World"_s, u"USA"_s };
            for (int i = 0; i < order.size(); ++i)
                if (tag.contains(order.at(i)))
                    region = std::min(region, i);
        }
        return std::tuple(unfinished, region, number, newer);
    };
    const auto [u1, r1, n1, v1] = rank(a);
    const auto [u2, r2, n2, v2] = rank(b);
    if (std::tie(u1, r1, n1) != std::tie(u2, r2, n2))
        return std::tie(u1, r1, n1) < std::tie(u2, r2, n2);
    return v1 != v2 ? v1 > v2 : a.path < b.path;
}

// ---- Which console a file is for

// Consoles whose games one emulator runs, and which are often kept in one folder
static QStringList family(const QString &console)
{
    static const QList<QStringList> all{ { u"gba"_s, u"gbc"_s, u"gb"_s }, { u"gc"_s, u"wii"_s }, { u"xbox"_s, u"xbox360"_s }, { u"pce"_s, u"pcecd"_s }, { u"neogeo"_s, u"neocd"_s }, { u"amiga"_s, u"cd32"_s } };
    for (const QStringList &f : all)
        if (f.contains(console))
            return f;
    return { console };
}

static bool takes(const QString &console, const QString &ext)
{
    if ((asFolders(console) || console == "xbox360"_L1) && ext == console) // stands for a game that's a folder
        return true;
    if (ext.isEmpty()) // looked into by gamesIn()
        return family(console).contains("xbox360"_L1);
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
    if (ext.isEmpty())
        return packageIn(file).game ? u"xbox360"_s : QString();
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
    static const QStringList shared{ u"bin"_s, u"gz"_s, u"7z"_s, u"vb"_s, u"bs"_s, u"fig"_s, u"nca"_s, u"img"_s, u"iso"_s, u"elf"_s, u"dol"_s,
                                     u"rom"_s, u"int"_s, u"prg"_s, u"tap"_s, u"cas"_s, u"dsk"_s, u"col"_s, u"cv"_s, u"p00"_s, u"lst"_s, u"neo"_s, u"nib"_s, u"min"_s };
    if (shared.contains(ext) || (ext == "md"_L1 && !at(0x100, 4).startsWith("SEGA")) || (ext == "wad"_L1 && at(0, 4) != QByteArray::fromHex("00000020")))
        return {};
    if (ext == "xex"_L1 && !at(0, 3).startsWith("XEX")) // Atari's computers have those as well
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
        for (const Emulators::Console &c : Emulators::consoles()) {
            if (c.folders.contains(name) || words(c.name).join(QString()) == name)
                return c.id;
            for (const QString &called : c.covers.split(u'|', Qt::SkipEmptyParts))
                if (words(called).join(QString()) == name)
                    return c.id;
        }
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
    const QString own = Emulators::consoleOf(file), ext = QFileInfo(file).suffix().toLower();
    const Emulators::Console *c = Emulators::console(console);
    // Only one of them has games of this kind: a disc among PC Engine games
    if (own.isEmpty() && !c->extensions.contains(ext)) {
        QStringList can;
        for (const QString &id : family(console))
            if (Emulators::console(id)->extensions.contains(ext))
                can << id;
        return can.size() == 1 ? can.first() : console;
    }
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

    if (mixed || asFolders(c->id))
        if (mixed || c->id != "ps3"_L1) {
            const qsizetype from = out.size();
            foldersIn(QDir(folder.path), mixed ? QString() : c->id, 4, out);
            for (qsizetype i = out.size(); i-- > from;)
                if (skipped(out.at(i).path))
                    out.removeAt(i);
        }
    QStringList inside; // everything in those belongs to them
    for (const Game &g : std::as_const(out))
        if (const QString root = rootOf(g); !root.isEmpty() && g.platform != "scummvm"_L1)
            inside << root + u'/';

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
        if (path.contains("/PS3_GAME/"_L1) || path.contains("/USRDIR/"_L1) || (!mixed && !takes(c->id, ext)) || skipped(path) || (ext.isEmpty() && path.contains(".data/"_L1)) // the contents of a package
            || std::any_of(inside.cbegin(), inside.cend(), [&path](const QString &r) { return path.startsWith(r); }))
            continue;
        if (ext == "rpx"_L1 && QFileInfo::exists(info.path() + "/../meta/meta.xml"_L1)) // an update's; games were found above
            continue;
        QString of = ext.isEmpty() ? QString() : mixed ? consoleByPlace(path, folder.path) : c->id;
        of = of.isEmpty() ? consoleOf(path) : exactConsole(path, of);
        if (ext == "xex"_L1 && info.fileName().compare("default.xex"_L1, Qt::CaseInsensitive) != 0) // a part of the game with that one
            continue;
        if (fromArcade(of)) {
            bool part = false;
            arcadeTitle(path, &part);
            if (part || path.contains("/samples/"_L1) || path.contains("/artwork/"_L1))
                continue;
        }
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
        track(u"\\(Track 0*([0-9]+)\\)"_s, QRegularExpression::CaseInsensitiveOption);
    QStringList unpacked; // folders of Xbox 360 games, and all that's in them
    for (const Item &i : std::as_const(items))
        if (i.info.fileName().compare("default.xex"_L1, Qt::CaseInsensitive) == 0)
            unpacked << i.info.absolutePath() + u'/';
    QSet<QString> whole; // Switch games that aren't marked as an add-on
    for (const Item &i : std::as_const(items))
        if (i.console == "switch"_L1 && !addon.match(i.info.fileName()).hasMatch())
            whole.insert(cleanName(i.info.fileName()));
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
        if (track.match(file).captured(1).toInt() > 1)
            continue;
        if (i.console == "xbox360"_L1 && i.info.suffix().isEmpty()) {
            const Package about = packageIn(i.info.filePath());
            out << made(i.console, file, about.name.isEmpty() ? file : about.name, i.info.absoluteFilePath(), i.info.size());
            out.last().version = about.disc;
            continue;
        }
        if (i.console == "xbox360"_L1 && i.info.suffix().compare("xex"_L1, Qt::CaseInsensitive) == 0) { // the folder is the game
            const QString name = i.info.dir().dirName();
            out << made(i.console, name, cleanName(name + u'.'), i.info.absoluteFilePath(), 0);
            continue;
        }
        if (std::any_of(unpacked.cbegin(), unpacked.cend(), [&i](const QString &at) { return i.info.absoluteFilePath().startsWith(at); }))
            continue;
        out << made(i.console, file, gameName(i.console, file), i.info.absoluteFilePath(), i.info.size());
    }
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
        const QString by = consoleByPlace(rootOf(g).isEmpty() ? g.path : rootOf(g).section(u'/', 0, -2) + "/x."_L1 + g.platform, top, &place);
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
    for (const bool sandboxed : { true, false }) {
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

        const auto data = [&](const char *id) { return dataOf(program(QLatin1String(id))->flatpak, sandboxed); };
        static const QRegularExpression entry(u"<Entry>(/[^<]+)</Entry>"_s), xbox(u"^\\s*(?:games_dir|dvd_path)\\s*=\\s*[\"'](/[^\"'\\r\\n]+)"_s, lines),
            shadOld(u"^installDirs\\s*=\\s*\\[\\s*\"(/[^\"]+)"_s, lines);
        all(u"duckstation"_s, duckFolder(sandboxed) + "/settings.ini"_L1, pcsx2);
        all(u"azahar"_s, config("azahar") + "/azahar-emu/qt-config.ini"_L1, eden);
        all(u"azahar"_s, config("azahar") + "/azahar-emu/qt-config.ini"_L1, edenRecent);
        all(u"xemu"_s, data("xemu") + "/xemu/xemu/xemu.toml"_L1, xbox);
        const qsizetype before = out.size();
        all(u"cemu"_s, config("cemu") + "/Cemu/settings.xml"_L1, entry);
        for (qsizetype i = before; i < out.size(); ++i)
            out[i].path.replace("&amp;"_L1, "&"_L1).replace("&apos;"_L1, "'"_L1);
        const QString fly = config("flycast") + "/flycast/emu.cfg"_L1;
        for (const QString &at : setting(text(fly), u"Dreamcast.ContentPath"_s).split(u';', Qt::SkipEmptyParts))
            out << Hint{ u"flycast"_s, fly, at };
        if (const QString scumm = config("scummvm") + "/scummvm"_L1; QFileInfo::exists(scumm + "/scummvm.ini"_L1))
            out << Hint{ u"scummvm"_s, scumm + "/scummvm.ini"_L1, scumm };
        const QString shad = data("shadps4") + "/shadPS4"_L1;
        for (const QJsonValue &v : QJsonDocument::fromJson(text(shad + "/config.json"_L1).toUtf8()).object().value("General"_L1).toObject().value("install_dirs"_L1).toArray())
            out << Hint{ u"shadps4"_s, shad + "/config.json"_L1, v.toObject().value("path"_L1).toString() };
        all(u"shadps4"_s, shad + "/config.toml"_L1, shadOld);
        if (!sandboxed)
            out << Hint{ u"vita3k"_s, configOf({}, false) + "/Vita3K/config.yml"_L1, vitaFolder() + "/ux0/app"_L1 };

        for (const QString &dir : mameFolders(sandboxed))
            out << Hint{ u"mame"_s, (sandboxed ? QDir::homePath() + "/.var/app/org.mamedev.MAME"_L1 : QDir::homePath()) + "/.mame/mame.ini"_L1, dir };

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
        if (path.isEmpty() || path.contains("/.var/"_L1) || path.contains("/.config/"_L1) || path.contains("/.local/"_L1) || !QFileInfo(path).isDir() || parent == "/"_L1 || parents.contains(parent))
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
        for (const Console &c : consoles())
            if (const QString lacks = c.emulators.contains(p.id) && !way.isEmpty() ? needs(c.id, p.id) : QString(); !lacks.isEmpty())
                s << "    " << lacks << '\n';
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
    connect(&m_watch, &QFileSystemWatcher::fileChanged, &m_again, qOverload<>(&QTimer::start));
    // Before 0.18 only RetroArch ran these, so whoever has games and saves there goes on with it
    if (QSettings set; !set.contains(u"emulatorDefaults"_s)) {
        set.setValue(u"emulatorDefaults"_s, 18);
        for (const QString &id : { u"psx"_s, u"dreamcast"_s, u"3ds"_s })
            if (!m_folders.isEmpty() && !set.contains("consoles/"_L1 + id))
                for (const QVariant &v : choices(id))
                    if (const QString core = v.toMap().value(u"id"_s).toString(); core.startsWith("retroarch:"_L1)) {
                        set.setValue("consoles/"_L1 + id, core);
                        break;
                    }
    }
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
    if (const QStringList old = m_watch.directories() + m_watch.files(); !old.isEmpty())
        m_watch.removePaths(old);
    QStringList dirs;
    for (const Folder &f : std::as_const(m_folders)) {
        if (!QFileInfo(f.path).isDir())
            continue;
        dirs << f.path;
        if (const QString ini = f.path + "/scummvm.ini"_L1; QFileInfo::exists(ini))
            dirs << ini; // its list of games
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
