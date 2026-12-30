{
  description = "Unofficial native client for Rex terminal servers";

  # The system's graphics driver runs inside the program and fails if it needs a newer glibc, so this takes the newest.
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    {
      packages = nixpkgs.lib.genAttrs [ "x86_64-linux" "aarch64-linux" ] (system: rec {
        rex-blood = nixpkgs.legacyPackages.${system}.callPackage ./packaging/nix/package.nix { };
        default = rex-blood;
      });
    };
}
