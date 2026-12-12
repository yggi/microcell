{ pkgs ? import (builtins.fetchTarball "https://channels.nixos.org/nixos-unstable/nixexprs.tar.xz") {} }:

pkgs.mkShell {
  packages = [ pkgs.platformio ];
  shellHook = ''
    export PLATFORMIO_CORE_DIR="$PWD/.platformio"
    export PLATFORMIO_DISABLE_UPGRADE_CHECK=1
    echo "PlatformIO ready: $(pio --version)"
  '';
}
