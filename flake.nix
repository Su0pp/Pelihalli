{
  description = "Pelihalli, a game library for Linux";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      pelihalli = pkgs.callPackage ./nix/package.nix { };
    in
    {
      packages.${system} = {
        inherit pelihalli;
        default = pelihalli;
        # For other games: runs programs made for other distributions
        run = pelihalli.run;
      };
      overlays.default = final: _: { pelihalli = final.callPackage ./nix/package.nix { }; };
      nixosModules.default = import ./nix/module.nix self;
      # Builds it and runs its tests
      checks.${system}.tests = pelihalli.override { withTests = true; };
      devShells.${system}.default = pkgs.mkShell (
        pelihalli.environment
        // {
          inputsFrom = [ pelihalli ];
          packages = pelihalli.programs;
        }
      );
      formatter.${system} = pkgs.nixfmt;
    };
}
