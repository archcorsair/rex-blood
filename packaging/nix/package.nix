# Wraps the release tarball. Blood is not in nixpkgs, so nothing is compiled here.
# release.json names the last release. .github/workflows/release.yml writes it after publishing one.
let
  release = builtins.fromJSON (builtins.readFile ./release.json);
in
{
  lib,
  stdenv,
  fetchurl,
  autoPatchelfHook,
  makeBinaryWrapper,
  fontconfig,
  freetype,
  harfbuzz,
  libxcb,
  libxkbcommon,
  vulkan-loader,
  wayland,
  xdg-utils,
  version ? if release.version == null then "unreleased" else release.version,
  # Not "src": nixpkgs has a package of that name, which callPackage would pass.
  tarball ?
    let
      arch = stdenv.hostPlatform.uname.processor;
    in
    if release.version == null then
      throw "Rex Blood has no release yet, so there is nothing to install. See https://github.com/archcorsair/rex-blood/releases"
    else
      fetchurl {
        url = "https://github.com/archcorsair/rex-blood/releases/download/v${version}/rex-blood-${version}-${arch}.tar.gz";
        hash = release.${arch};
      },
}:

stdenv.mkDerivation {
  pname = "rex-blood";
  inherit version;
  src = tarball;

  nativeBuildInputs = [
    autoPatchelfHook
    makeBinaryWrapper
  ];
  buildInputs = [
    fontconfig
    freetype
    harfbuzz
    libxcb
    libxkbcommon
    (lib.getLib stdenv.cc.cc)
    wayland
  ];
  # libwgpu_native.so opens libvulkan.so.1 while it runs.
  appendRunpaths = [ (lib.makeLibraryPath [ vulkan-loader ]) ];
  dontStrip = true;

  # The menu entry keeps "Exec=rex-blood" without a store path: the app copies the entry to the home folder when another
  # icon is chosen, and a store path in there would stop working after an update.
  installPhase = ''
    runHook preInstall
    install -Dm755 rex-blood $out/libexec/rex-blood
    install -Dm755 lib/libwgpu_native.so -t $out/lib
    # Tells the app which command brings a new version.
    echo nix | install -Dm644 /dev/stdin $out/lib/rex-blood/package
    install -Dm644 share/io.github.archcorsair.RexBlood.desktop -t $out/share/applications
    cp -r --no-preserve=mode share/icons $out/share/
    install -Dm644 share/rex-blood/sounds/* -t $out/share/rex-blood/sounds
    install -Dm644 share/licenses/* -t $out/share/licenses/rex-blood
    install -Dm644 share/BUILD-INFO -t $out/share/doc/rex-blood
    # Last on the PATH, so the system's own xdg-open goes first. ssh, tailscale and rex are the user's.
    makeWrapper $out/libexec/rex-blood $out/bin/rex-blood --suffix PATH : ${lib.makeBinPath [ xdg-utils ]}
    runHook postInstall
  '';

  meta = {
    description = "Unofficial native client for Rex terminal servers";
    homepage = "https://github.com/archcorsair/rex-blood";
    # The licenses of the code it includes are in share/licenses.
    license = lib.licenses.mit;
    sourceProvenance = [ lib.sourceTypes.binaryNativeCode ];
    mainProgram = "rex-blood";
    platforms = [
      "x86_64-linux"
      "aarch64-linux"
    ];
  };
}
