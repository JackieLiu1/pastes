# Fcitx Qt 6 input context

This is the [Fcitx Qt input context](https://github.com/fcitx/fcitx-qt5)
adapted for Qt 6 in OrcaTerminal commit `195f75479cf8`
(`Add bundled fcitx Qt6 input context plugin`). See [COPYING.BSD](COPYING.BSD).

Pastes builds the module with CMake and Qt 6 D-Bus tools, uses the Qt 6
key event constructors and registers both `fcitx` and `fcitx5` with Qt.
The Linux packager owns the install location and runtime library path.
