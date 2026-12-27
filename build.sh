#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
QT_ROOT="$HOME/qt-install"
QT_BIN="$QT_ROOT/usr/lib/x86_64-linux-gnu/qt5/bin"
QT_LIB="$QT_ROOT/usr/lib/x86_64-linux-gnu"
QT_INC="$QT_ROOT/usr/include/x86_64-linux-gnu"

export PATH="$QT_BIN:$PATH"
export LD_LIBRARY_PATH="$QT_LIB:$QT_ROOT/usr/lib:$LD_LIBRARY_PATH"
export CPLUS_INCLUDE_PATH="$QT_INC/qt5:$QT_INC:$CPLUS_INCLUDE_PATH"

BUILD_DIR="$SCRIPT_DIR/build"
mkdir -p "$BUILD_DIR"

# Run moc
"$QT_ROOT/usr/lib/qt5/bin/moc" "$SCRIPT_DIR/HTML-Viewer.h" -o "$BUILD_DIR/HTML-Viewer.moc.cpp"

# Compile sources
INCLUDES="-I$SCRIPT_DIR \
  -I$QT_INC/qt5 \
  -I$QT_INC/qt5/QtWidgets \
  -I$QT_INC/qt5/QtGui \
  -I$QT_INC/qt5/QtCore \
  -I$QT_INC/qt5/QtWebEngine \
  -I$QT_INC/qt5/QtWebEngineCore \
  -I$QT_INC/qt5/QtWebEngineWidgets \
  -I$QT_INC"

g++ -std=c++17 -O3 -DNDEBUG -fPIC $INCLUDES \
  -c "$SCRIPT_DIR/main.cpp" -o "$BUILD_DIR/main.o"

g++ -std=c++17 -O3 -DNDEBUG -fPIC $INCLUDES \
  -c "$SCRIPT_DIR/HTML-Viewer.cpp" -o "$BUILD_DIR/HTML-Viewer.o"

g++ -std=c++17 -O3 -DNDEBUG -fPIC $INCLUDES \
  -c "$BUILD_DIR/HTML-Viewer.moc.cpp" -o "$BUILD_DIR/HTML-Viewer.moc.o"

# Link
g++ -o "$BUILD_DIR/HTML-Viewer" \
  "$BUILD_DIR/main.o" "$BUILD_DIR/HTML-Viewer.o" "$BUILD_DIR/HTML-Viewer.moc.o" \
  -L"$QT_LIB" -L"/usr/lib/x86_64-linux-gnu" \
  -lQt5WebEngineWidgets -lQt5WebEngineCore -lQt5WebEngine \
  -lQt5Widgets -lQt5Gui -lQt5Core \
  -lpthread -ldl -lrt -lm -lGL -lX11

echo "Build complete: $BUILD_DIR/HTML-Viewer"
