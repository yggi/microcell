{ pkgs ? import <nixpkgs> {} }:

(pkgs.buildFHSEnv {
  name = "atoms3r-launchkey-sam";

  targetPkgs = pkgs: with pkgs; [
    python3
    python3Packages.pip
    python3Packages.virtualenv
    git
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
    export PLATFORMIO_CORE_DIR="$HOME/.platformio"
    if [ ! -d .pio-venv ]; then
      python3 -m venv .pio-venv
      .pio-venv/bin/pip install --upgrade pip platformio
    fi
    export PATH="$PWD/.pio-venv/bin:$PATH"
    echo "FHS PlatformIO ready: $(pio --version)"
  '';
}).env
