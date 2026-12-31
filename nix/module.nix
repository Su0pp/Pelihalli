self:
{
  config,
  lib,
  pkgs,
  ...
}:

let
  cfg = config.programs.pelihalli;
in
{
  options.programs.pelihalli = {
    enable = lib.mkEnableOption "Pelihalli, a game library";
    package = lib.mkOption {
      type = lib.types.package;
      default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
      defaultText = lib.literalMD "the package of this flake";
      description = "The Pelihalli to install.";
    };
    recording = lib.mkEnableOption "recording with GPU Screen Recorder, which needs a helper with more rights";
  };

  config = lib.mkIf cfg.enable {
    environment.systemPackages = [ cfg.package ];
    # Graphics for games, the 32-bit ones too
    hardware.graphics.enable = lib.mkDefault true;
    hardware.graphics.enable32Bit = lib.mkDefault true;
    # Controllers may be used without being the administrator
    hardware.steam-hardware.enable = lib.mkDefault true;
    # Batteries in the overlay
    services.upower.enable = lib.mkDefault true;
    # Steam only sees what it's given, and starts games with these when Pelihalli's switches say so
    programs.steam.extraPackages =
      [ pkgs.mangohud ] ++ lib.optional config.programs.gamemode.enable pkgs.gamemode;
    programs.gpu-screen-recorder.enable = lib.mkIf cfg.recording (lib.mkDefault true);
  };
}
