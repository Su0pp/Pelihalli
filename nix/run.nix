# Runs programs that are made for other distributions, such as the Linux versions of games from GOG,
# itch.io and Humble Bundle, and AppImages: with the folders and libraries they expect, 32-bit ones included.
#   pelihalli-run ./game --its-options
{
  lib,
  steam,
  appimageTools,
  writeShellScript,
  extraLibraries ? pkgs: [ ],
}:

# Only the surroundings are Steam's, which are free; Steam itself isn't part of it
steam.buildRuntimeEnv {
  pname = "pelihalli-run";
  version = "1";

  # For 64-bit games: what AppImages expect, and a few more
  extraPkgs =
    pkgs:
    appimageTools.defaultFhsEnvArgs.targetPkgs pkgs
    ++ appimageTools.defaultFhsEnvArgs.multiPkgs pkgs
    ++ [
      pkgs.SDL2_net
      pkgs.libxcrypt-legacy
      pkgs.openal
      pkgs.sdl3
    ];

  # For 32-bit games as well. Only what Lutris has too, since that comes ready-made from Nix's cache.
  extraLibraries =
    pkgs:
    with pkgs;
    [
      SDL2
      alsa-lib
      curl
      dbus
      freetype
      glib
      libGLU
      libogg
      libpng
      libpulseaudio
      libusb1
      libvorbis
      libx11
      libxcb
      libxcursor
      libxext
      libxfixes
      libxi
      libxinerama
      libxkbcommon
      libxrandr
      libxrender
      libxscrnsaver
      libxxf86vm
      wayland
      zlib
    ]
    ++ extraLibraries pkgs;

  runScript = writeShellScript "pelihalli-run" ''exec "$@"'';

  # Games go on when Pelihalli is closed, and share /tmp with what runs next to them
  dieWithParent = false;
  privateTmp = false;

  meta = {
    description = "Runs games that are made for other distributions";
    license = lib.licenses.gpl3Plus;
    mainProgram = "pelihalli-run";
    platforms = [ "x86_64-linux" ];
  };
}
