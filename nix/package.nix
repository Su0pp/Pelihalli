{
  lib,
  stdenv,
  callPackage,
  cmake,
  ninja,
  kdePackages,
  sdl3,
  wayland,

  # Programs it uses
  comet-gog,
  ffmpeg-headless,
  gnutar,
  gogdl,
  grim,
  hwdata,
  legendary-gl,
  libarchive,
  libretro-core-info,
  mangohud,
  p7zip,
  pipewire,
  pulseaudio,
  umu-launcher,
  unzip,
  xdg-utils,
  xz,
  zip,

  # For the tests
  dbus,
  dejavu_fonts,
  makeFontsConf,
  python3,

  # Libraries for games made for other distributions, on top of the usual ones: pkgs: [ pkgs.libfoo ]
  extraLibraries ? pkgs: [ ],
  # More programs that Pelihalli should find
  extraPrograms ? [ ],
  withTests ? false,
}:

let
  run = callPackage ./run.nix { inherit extraLibraries; };

  # Read in src/host.h
  environment = {
    PELIHALLI_LEGENDARY = lib.getExe legendary-gl;
    PELIHALLI_GOGDL = lib.getExe gogdl;
    PELIHALLI_COMET = lib.getExe comet-gog;
    PELIHALLI_RUN = lib.getExe run;
    PELIHALLI_PCI_IDS = "${hwdata}/share/hwdata/pci.ids";
    PELIHALLI_CORE_INFO = "${libretro-core-info}/share/retroarch/cores";
  };

  programs = [
    ffmpeg-headless
    gnutar
    grim
    libarchive
    mangohud
    p7zip
    pipewire
    pulseaudio
    umu-launcher
    unzip
    xdg-utils
    xz
    zip
  ]
  ++ extraPrograms;
in
stdenv.mkDerivation {
  pname = "pelihalli";
  version = lib.head (
    builtins.match ".*project\\(pelihalli VERSION ([0-9.]+) .*" (builtins.readFile ../CMakeLists.txt)
  );

  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../CMakeLists.txt
      ../data
      ../qml
      ../src
      ../tests
    ];
  };

  nativeBuildInputs = [
    cmake
    ninja
    kdePackages.wrapQtAppsHook
  ];

  buildInputs = [
    kdePackages.layer-shell-qt
    kdePackages.qtbase
    kdePackages.qtdeclarative
    kdePackages.qtimageformats
    kdePackages.qtsvg
    kdePackages.qtwayland
    sdl3
    wayland
  ];

  cmakeFlags = [ (lib.cmakeBool "BUILD_TESTING" withTests) ];

  postPatch = lib.optionalString withTests "patchShebangs tests";

  doCheck = withTests;
  nativeCheckInputs = [
    dbus
    libarchive
    python3
    unzip
    zip
  ];
  checkPhase = ''
    runHook preCheck
    export HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d)
    export FONTCONFIG_FILE=${makeFontsConf { fontDirectories = [ dejavu_fonts ]; }}
    export QT_PLUGIN_PATH=${
      lib.makeSearchPath kdePackages.qtbase.qtPluginPrefix [
        kdePackages.qtbase
        kdePackages.qtimageformats
        kdePackages.qtsvg
      ]
    }
    dbus-run-session --config-file=${dbus}/share/dbus-1/session.conf -- ctest --output-on-failure
    runHook postCheck
  '';

  # What the system has comes first, so its Steam, emulators or MangoHud are used where there are any
  qtWrapperArgs = [
    "--set PELIHALLI_PROGRAM ${placeholder "out"}/bin/pelihalli"
    "--suffix PATH : ${lib.makeBinPath programs}"
  ]
  ++ lib.mapAttrsToList (name: value: "--set-default ${name} ${value}") environment;

  passthru = { inherit environment programs run; };

  meta = {
    description = "Game library for Steam, Epic Games, GOG and more, for keyboard, mouse and controller";
    homepage = "https://github.com/Su0pp/Pelihalli";
    license = lib.licenses.gpl3Plus;
    mainProgram = "pelihalli";
    platforms = [ "x86_64-linux" ];
  };
}
