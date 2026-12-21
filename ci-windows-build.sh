#!/bin/bash

#The MIT License (MIT)

#Copyright (c) 2015-2019 Jonathan Olds

#Permission is hereby granted, free of charge, to any person obtaining a copy
#of this software and associated documentation files (the "Software"), to deal
#in the Software without restriction, including without limitation the rights
#to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
#copies of the Software, and to permit persons to whom the Software is
#furnished to do so, subject to the following conditions:

#The above copyright notice and this permission notice shall be included in all
#copies or substantial portions of the Software.

#THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
#IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
#FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
#AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
#LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
#OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
#SOFTWARE.

#windows build (for github "windows-latest")
#this is for 64bit mingw and msys2 install. all is done on the command line.


#fail on first error
set -e

# -------------------------------------------------
# Clean previous build artifacts
# -------------------------------------------------

echo "Cleaning previous build artifacts..."

# qmake / make outputs
rm -f Makefile .qmake.stash
rm -rf release

# Object & moc leftovers (defensive)
find . -type f \( -name "*.o" -o -name "*.obj" -o -name "moc_*.cpp" \) -delete

# Old packages
rm -f SDRReceiver_*_win_*.zip

echo "Clean done."

# packages are installed by the workflow (msys2/setup-msys2, UCRT64)
echo "MSYSTEM=$MSYSTEM MINGW_PREFIX=$MINGW_PREFIX"

#get script path
SCRIPT=$(realpath $0)
SCRIPTPATH=$(dirname $SCRIPT)
cd $SCRIPTPATH/..


#SDRReceiver
cd $SCRIPTPATH
#needed for github actions
git fetch --prune --unshallow --tags || true
git status > /dev/null 2>&1
PACKAGE_VERSION=2.0
PACKAGE_NAME=SDRReceiver
MAINTAINER=https://github.com/jeroenbeijer
PACKAGE_SOURCE=https://github.com/jeroenbeijer/SDRReceiver
echo "PACKAGE_NAME="$PACKAGE_NAME
echo "PACKAGE_VERSION="$PACKAGE_VERSION
echo "MAINTAINER="$MAINTAINER
echo "PACKAGE_SOURCE="$PACKAGE_SOURCE

QMAKE=$(command -v qmake-qt5 || command -v qmake || echo "$MINGW_PREFIX/qt5/bin/qmake.exe")
WINDEPLOYQT=$(command -v windeployqt-qt5 || command -v windeployqt || echo "$MINGW_PREFIX/qt5/bin/windeployqt.exe")
echo "using $QMAKE and $WINDEPLOYQT"
"$QMAKE"
MAKE=$(command -v mingw32-make || command -v make)
"$MAKE" -j4

#package
mkdir release/sdrreceiver
cp release/SDRReceiver.exe release/SDRReceiver/
cd release/SDRReceiver
"$WINDEPLOYQT" --no-angle --no-translations --force SDRReceiver.exe || "$WINDEPLOYQT" --no-translations --force SDRReceiver.exe
# copy every DLL from the MSYS2 environment that the exe and Qt plugins need
for i in 1 2 3; do
  for f in SDRReceiver.exe *.dll */*.dll; do
    if [ -f "$f" ]; then
      for d in $(ldd "$f" | awk -v p="$MINGW_PREFIX/bin/" 'index($3,p)==1 {print $3}'); do
        b=$(basename "$d"); if [ ! -f "$b" ]; then cp "$d" . ; fi
      done
    fi
  done
done
ls *.dll
#add readme
cat <<EOT > readme.md
# SDRReceiver ${PACKAGE_VERSION}

### OS Name: $(systeminfo | sed -n -e 's/^OS Name://p' | awk '{$1=$1;print}')
### OS Version: $(systeminfo | sed -n -e 's/^OS Version://p' | awk '{$1=$1;print}')
### System Type: $(systeminfo | sed -n -e 's/^System Type://p' | awk '{$1=$1;print}')
### Build Date: $(date -u)

Cheers,<br>
ci-windows-build.sh
EOT
#compress
cd ..
																			  

zip -r ${PACKAGE_NAME}_${PACKAGE_VERSION%_*}-1_win_qt5_$(uname -m).zip SDRReceiver
