{ pkgs ? import <nixpkgs> {} }:

# One FHS dev environment for the whole microcell tree (library + all devices).
# Enter from anywhere in the repo: `nix-shell /path/to/microcell/shell.nix`,
# or `nix-shell` at the repo root, then `cd devices/<name>`.
let
  root = toString ./.;
in
(pkgs.buildFHSEnv {
  name = "microcell";

  targetPkgs = pkgs: with pkgs; [
    python3
    python3Packages.pip
    python3Packages.virtualenv
    git
    gh
    curl
    nodejs_22
    esptool
    picocom
    usbutils
    # Shared libraries required by pioarduino's uv and ESP32-S3 toolchains
    stdenv.cc.cc.lib
    zlib
    libusb1
    udev
    expat
    openssl
  ];

  runScript = "bash";

  profile = ''
    export MICROCELL_ROOT="${root}"
    export PLATFORMIO_CORE_DIR="$HOME/.platformio"
    # A venv hardcodes its absolute path and python version, so moving the
    # repo or a nixpkgs python bump leaves it dead: rebuild when pio won't run.
    if ! "$MICROCELL_ROOT/.pio-venv/bin/pio" --version >/dev/null 2>&1; then
      rm -rf "$MICROCELL_ROOT/.pio-venv"
      python3 -m venv "$MICROCELL_ROOT/.pio-venv"
      "$MICROCELL_ROOT/.pio-venv/bin/pip" install --upgrade pip platformio
    fi
    export PATH="$MICROCELL_ROOT/.pio-venv/bin:$PATH"
    echo "FHS PlatformIO ready: $(pio --version)"
  '';
}).env
