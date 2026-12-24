#!/bin/bash

set -e
set -o pipefail

# ─────────────────────────────────────────────────────────────────────────────
# NEOTKO: resumen de errores. Envuelve TODA la ejecución del script: el progreso
# se sigue viendo en vivo (pasa por tee) y, al acabar, si hubo fallos imprime la
# lista limpia de "error:" lista para pegar en una sesión de Claude.
#   · log completo   -> /tmp/neotko_build_logs/build.log
#   · errores+ctx    -> /tmp/neotko_build_errors.txt
# La carpeta se VACÍA al empezar cada build: sólo existe la compilación actual,
# que es la única que importa. Nada que acordarse de borrar.
# Si no hay errores, no imprime nada raro: build normal.
# Desactivar: añade -E a la línea de compilar (p.ej. -s -x -j 9 -CS -E).
# ─────────────────────────────────────────────────────────────────────────────
# -E: apagar el resumen. Se busca a mano porque este bloque corre ANTES de getopts,
# y así funciona tanto suelto (-E) como agrupado (-CSE).
_nk_off=0
for _nk_a in "$@"; do
    case "$_nk_a" in
        -*E*) _nk_off=1 ;;
    esac
done

if [ -z "${NEOTKO_ERRSUM+x}" ] && [ "$_nk_off" -eq 0 ]; then
    export NEOTKO_ERRSUM=1
    _nk_dir="/tmp/neotko_build_logs"
    # Borrón y cuenta nueva: sólo se guarda la compilación en curso.
    rm -rf "$_nk_dir"
    mkdir -p "$_nk_dir"
    rm -f /tmp/neotko_build_errors.txt
    _nk_log="$_nk_dir/build.log"
    _nk_err="$_nk_dir/errors.txt"

    set +e
    "$0" "$@" 2>&1 | tee "$_nk_log"
    _nk_rc=${PIPESTATUS[0]}

    # Ruido que NO es un fallo y que se descarta ANTES de analizar. El caso que lo
    # motivó: "^ld: " cazaba los avisos del linker ("ld: warning: ignoring duplicate
    # libraries: ..."), que salen en TODOS los builds, también en los buenos.
    # Los warnings siguen íntegros en build.log; sólo se van del análisis.
    _nk_ign='^ld: warning:|^clang: warning:|^[[:space:]]*[0-9]+ warnings? generated'

    # Quitar códigos de color y el ruido de arriba antes de analizar
    _nk_plain="$_nk_dir/plain.log"
    perl -pe 's/\e\[[0-9;]*[a-zA-Z]//g' "$_nk_log" 2>/dev/null | grep -Ev "$_nk_ign" > "$_nk_plain"
    [ -s "$_nk_plain" ] || grep -Ev "$_nk_ign" "$_nk_log" > "$_nk_plain"

    # Patrones de fallo: errores de compilador, de linker y targets fallidos de ninja.
    # "^ld: " se queda porque los fallos de verdad del linker no dicen "error:"
    # ("ld: symbol(s) not found...", "ld: library not found for -lfoo"); los avisos
    # ya se han filtrado arriba.
    _nk_pat='(^|[[:space:]])error:|^FAILED:|^ld: |Undefined symbols|clang: error|ninja: build stopped|fatal error:'

    _nk_count=$(grep -Ec "$_nk_pat" "$_nk_plain")

    if [ "$_nk_count" -gt 0 ]; then
        {
            echo "# Build errors — $(date '+%Y-%m-%d %H:%M:%S')"
            echo "# comando: $0 $*"
            echo "# log completo: $_nk_log"
            echo
            echo "## Lista de errores"
            grep -E "$_nk_pat" "$_nk_plain" | sed 's|'"$PWD"'/||' | awk '!seen[$0]++'
            echo
            echo "## Con contexto"
            grep -E -A 12 "$_nk_pat" "$_nk_plain" | sed 's|'"$PWD"'/||'
        } > "$_nk_err"
        ln -sfn "$_nk_err" /tmp/neotko_build_errors.txt

        echo
        echo "════════════════════════════════════════════════════════════════"
        echo "❌ BUILD CON ERRORES — $_nk_count línea(s) de fallo"
        echo "════════════════════════════════════════════════════════════════"
        grep -E "$_nk_pat" "$_nk_plain" | sed 's|'"$PWD"'/||' | awk '!seen[$0]++' | head -60
        _nk_uniq=$(grep -E "$_nk_pat" "$_nk_plain" | awk '!seen[$0]++' | wc -l | tr -d ' ')
        [ "$_nk_uniq" -gt 60 ] && echo "   … y $((_nk_uniq - 60)) más (están todas en el fichero)"
        echo "────────────────────────────────────────────────────────────────"
        echo "📋 Para pasar a una sesión:  cat /tmp/neotko_build_errors.txt"
        echo "   (errores + contexto)      $_nk_err"
        echo "   log completo:             $_nk_log"
        echo "════════════════════════════════════════════════════════════════"
        [ "$_nk_rc" -eq 0 ] && _nk_rc=1
    else
        rm -f "$_nk_plain"
        if [ "$_nk_rc" -ne 0 ]; then
            echo
            echo "⚠️  El build falló (código $_nk_rc) pero no hay ninguna línea 'error:'."
            echo "   Log completo: $_nk_log"
        else
            # Build limpio: no dejamos basura, sólo el log por si acaso
            echo
            echo "✅ Build sin errores. Log: $_nk_log"
        fi
    fi

    exit "$_nk_rc"
fi

# NEOTKO_OSX_SYSROOT — s211: default to the SDK 2.3.6 was actually built/working against.
# On macOS 26 (Tahoe), Xcode's default SDK (26.x) makes WKWebView enforce new Local Network
# rules that silently break the Home/Device Flutter webviews (NSURLErrorCannotConnectToHost,
# -1004) even with NSLocalNetworkUsageDescription in Info.plist + proper signing — confirmed
# by otool: working builds link WebKit against SDK 14.5, broken ones against SDK 26.x, same
# source code. Override by exporting NEOTKO_OSX_SYSROOT yourself before calling this script
# (e.g. to test SDK 26 again, or point at a different SDK). Silently falls back to the
# toolchain default if 14.5 isn't installed (e.g. a fresh machine / CI).
if [ -z "${NEOTKO_OSX_SYSROOT+x}" ]; then
    _neotko_default_sdk="/Library/Developer/CommandLineTools/SDKs/MacOSX14.5.sdk"
    if [ -d "$_neotko_default_sdk" ]; then
        export NEOTKO_OSX_SYSROOT="$_neotko_default_sdk"
        echo "NEOTKO: defaulting CMAKE_OSX_SYSROOT to $NEOTKO_OSX_SYSROOT (see comment above; export NEOTKO_OSX_SYSROOT= empty to disable)"
    fi
    unset _neotko_default_sdk
fi

while getopts ":dpa:snt:xbc:j:1DCSHTEh" opt; do
  case "${opt}" in
    d )
        export BUILD_TARGET="deps"
        ;;
    p )
        export PACK_DEPS="1"
        ;;
    a )
        export ARCH="$OPTARG"
        ;;
    s )
        export BUILD_TARGET="slicer"
        ;;
    n )
        export NIGHTLY_BUILD="1"
        ;;
    t )
        export OSX_DEPLOYMENT_TARGET="$OPTARG"
        ;;
    x )
        export SLICER_CMAKE_GENERATOR="Ninja Multi-Config"
        export SLICER_BUILD_TARGET="all"
        export DEPS_CMAKE_GENERATOR="Ninja"
        ;;
    b )
        export BUILD_ONLY="1"
        ;;
    c )
        export BUILD_CONFIG="$OPTARG"
        ;;
    1 )
        export CMAKE_BUILD_PARALLEL_LEVEL=1
        ;;
    C )
        export CLEAN_BUILD="1"
        ;;
    D )
        export ORCA_DEBUG_PENULTIMATE="1"
        ;;
    S )
        export SMART_CLEAN="1"
        ;;
    E )
        # NEOTKO: -E — desactiva el resumen de errores del final. Se procesa
        # arriba del todo (antes de getopts); aquí sólo para que no sea desconocido.
        ;;
    H )
        export HALF_CPU="1"
        ;;
    j )
        export EXPLICIT_JOBS="$OPTARG"
        ;;
    T )
        # NEOTKO: -T flag — ADDITIVE. After the normal build finishes, also build &
        # run the Catch2 unit tests (NeoTower suite). It does NOT replace the app
        # build, so append it to your usual command: -s -x -j 3 -CS -T (build the
        # app, THEN tests). Reuses the build dir; compiles only fff_print_tests.
        # Pair it with -s (running -T alone triggers a full deps+slicer build first).
        export RUN_TESTS="1"
        ;;
    h ) echo "Usage: ./build_release_macos.sh [-d]"
        echo "   -d: Build deps only"
        echo "   -a: Set ARCHITECTURE (arm64 or x86_64 or universal)"
        echo "   -s: Build slicer only"
        echo "   -n: Nightly build"
        echo "   -t: Specify minimum version of the target platform, default is 11.3"
        echo "   -x: Use Ninja Multi-Config CMake generator, default is Xcode"
        echo "   -b: Build without reconfiguring CMake"
        echo "   -c: Set CMake build configuration, default is Release"
        echo "   -C: Clean slicer build objects before building (forces full recompile, preserves deps)"
        echo "   -CS: Smart clean - removes only object files for sources changed since last build"
        echo "   -D: Enable penultimate layers debug logging (ORCA_DEBUG_PENULTIMATE)"
        echo "   -H: Limit to 50% CPU (uses half the available cores, runs at lower priority)"
        echo "   -j N: Use exactly N cores (also runs at lower priority, e.g. -j 2)"
        echo "   -1: Use single job for building"
        echo "   -E: Disable the error summary printed after the build"
        echo "   -T: Additive — after the build, also build & run the Catch2 unit"
        echo "       tests ([NeoTower] suite). Append to your usual command,"
        echo "       e.g. -s -x -j 3 -CS -T. Compiles only fff_print_tests."
        exit 0
        ;;
    * )
        ;;
  esac
done

# Set defaults

if [ -z "$ARCH" ]; then
    ARCH="$(uname -m)"
    export ARCH
fi

if [ -z "$BUILD_CONFIG" ]; then
  export BUILD_CONFIG="Release"
fi

if [ -z "$BUILD_TARGET" ]; then
  export BUILD_TARGET="all"
fi

if [ -z "$SLICER_CMAKE_GENERATOR" ]; then
  export SLICER_CMAKE_GENERATOR="Xcode"
fi

if [ -z "$SLICER_BUILD_TARGET" ]; then
  export SLICER_BUILD_TARGET="ALL_BUILD"
fi

if [ -z "$DEPS_CMAKE_GENERATOR" ]; then
  export DEPS_CMAKE_GENERATOR="Unix Makefiles"
fi

if [ -z "$OSX_DEPLOYMENT_TARGET" ]; then
  export OSX_DEPLOYMENT_TARGET="12.0"
fi

# NEOTKO: -H flag — limit CPU usage to ~50% so the machine stays usable while compiling.
# Uses half the logical cores and runs the build at lower OS priority (nice +10).
# NEOTKO: -j N flag — use exactly N cores at lower priority (e.g. -j 2 for 2 cores).
# -H and -j are mutually exclusive; -j takes precedence if both are set.
if [ -n "$EXPLICIT_JOBS" ] || [ "1" = "$HALF_CPU" ]; then
    TOTAL_CORES=$(sysctl -n hw.logicalcpu)
    if [ -n "$EXPLICIT_JOBS" ]; then
        CHOSEN_CORES="$EXPLICIT_JOBS"
        MODE_LABEL="-j ${CHOSEN_CORES} cores"
    else
        CHOSEN_CORES=$(( TOTAL_CORES / 2 ))
        [ "$CHOSEN_CORES" -lt 1 ] && CHOSEN_CORES=1
        MODE_LABEL="half (${CHOSEN_CORES}/${TOTAL_CORES} cores)"
    fi
    export CMAKE_BUILD_PARALLEL_LEVEL=$CHOSEN_CORES
    if [ -z "$NICE_REEXEC" ]; then
        export NICE_REEXEC=1
        echo "🐢 CPU limit: $MODE_LABEL at lower priority (nice +10)"
        exec nice -n 10 "$0" "$@"
    fi
fi

echo "Build params:"
echo " - ARCH: $ARCH"
echo " - BUILD_CONFIG: $BUILD_CONFIG"
echo " - BUILD_TARGET: $BUILD_TARGET"
echo " - CMAKE_GENERATOR: $SLICER_CMAKE_GENERATOR for Slicer, $DEPS_CMAKE_GENERATOR for deps"
echo " - OSX_DEPLOYMENT_TARGET: $OSX_DEPLOYMENT_TARGET"
[ "1" = "$HALF_CPU" ] && echo " - CPU: half (${CMAKE_BUILD_PARALLEL_LEVEL} cores, nice +10)"
[ -n "$EXPLICIT_JOBS" ] && echo " - CPU: ${EXPLICIT_JOBS} cores (nice +10)"
echo

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_BUILD_DIR="$PROJECT_DIR/build/$ARCH"
DEPS_DIR="$PROJECT_DIR/deps"
DEPS_BUILD_DIR="$DEPS_DIR/build/$ARCH"
DEPS="$DEPS_BUILD_DIR/OrcaSlicer_deps"

# For Multi-config generators like Ninja and Xcode
export BUILD_DIR_CONFIG_SUBDIR="/$BUILD_CONFIG"

function build_deps() {
    # iterate over two architectures: x86_64 and arm64
    for _ARCH in x86_64 arm64; do
        # if ARCH is universal or equal to _ARCH
        if [ "$ARCH" == "universal" ] || [ "$ARCH" == "$_ARCH" ]; then

            PROJECT_BUILD_DIR="$PROJECT_DIR/build/$_ARCH"
            DEPS_BUILD_DIR="$DEPS_DIR/build/$_ARCH"
            DEPS="$DEPS_BUILD_DIR/OrcaSlicer_dep"

            echo "Building deps..."
            (
                set -x
                mkdir -p "$DEPS"
                cd "$DEPS_BUILD_DIR"
                if [ "1." != "$BUILD_ONLY". ]; then
                    cmake "${DEPS_DIR}" \
                        -G "${DEPS_CMAKE_GENERATOR}" \
                        -DDESTDIR="$DEPS" \
                        -DOPENSSL_ARCH="darwin64-${_ARCH}-cc" \
                        -DCMAKE_BUILD_TYPE="$BUILD_CONFIG" \
                        -DCMAKE_OSX_ARCHITECTURES:STRING="${_ARCH}" \
                        ${NEOTKO_OSX_SYSROOT:+-DCMAKE_OSX_SYSROOT="$NEOTKO_OSX_SYSROOT"} \
                        -DCMAKE_OSX_DEPLOYMENT_TARGET="${OSX_DEPLOYMENT_TARGET}"
                fi
                cmake --build . --config "$BUILD_CONFIG" --target deps
            )
        fi
    done
}

function pack_deps() {
    echo "Packing deps..."
    (
        set -x
        cd "$DEPS_DIR"
        tar -zcvf "OrcaSlicer_dep_mac_${ARCH}_$(date +"%Y%m%d").tar.gz" "build"
    )
}

# NEOTKO: smart clean — removes only .o files for sources changed since last build.
# Triggered by -CS. Falls back to full src/ clean if no build timestamp exists.
function smart_clean_slicer() {
    local _ARCH=$1
    local build_dir="$PROJECT_DIR/build/$_ARCH"
    local src_dir="$PROJECT_DIR/src"
    local marker="$build_dir/.last_build_timestamp"

    if [ ! -f "$marker" ]; then
        echo "⚠️  No build timestamp found for $_ARCH — falling back to full clean..."
        if [ -d "$build_dir/src" ]; then
            rm -rf "$build_dir/src"
            echo "   Removed: $build_dir/src"
        else
            echo "   Nothing to clean in $build_dir/src"
        fi
        return
    fi

    echo "🔍 Smart clean for $_ARCH: scanning sources changed since last build..."

    local changed
    changed=$(find "$src_dir" -newer "$marker" \( -name "*.cpp" -o -name "*.mm" -o -name "*.c" \) 2>/dev/null)

    if [ -z "$changed" ]; then
        echo "   ✅ No changed source files detected — nothing to clean."
        return
    fi

    echo "   Changed files:"
    while IFS= read -r src_file; do
        echo "     · $(basename "$src_file")"
    done <<< "$changed"

    local count=0
    while IFS= read -r src_file; do
        local base
        base=$(basename "$src_file")
        while IFS= read -r obj_file; do
            [ -n "$obj_file" ] || continue
            echo "   🗑  Removing: $obj_file"
            rm -f "$obj_file"
            (( count++ )) || true
        done < <(find "$build_dir/src" -name "${base}.o" 2>/dev/null)
    done <<< "$changed"

    if [ "$count" -eq 0 ]; then
        echo "   ✅ No matching .o files found (may not have been compiled yet)."
    else
        echo "   ✅ Removed $count object file(s)"
    fi
}

function build_slicer() {
    # iterate over two architectures: x86_64 and arm64
    for _ARCH in x86_64 arm64; do
        # if ARCH is universal or equal to _ARCH
        if [ "$ARCH" == "universal" ] || [ "$ARCH" == "$_ARCH" ]; then

            PROJECT_BUILD_DIR="$PROJECT_DIR/build/$_ARCH"
            DEPS_BUILD_DIR="$DEPS_DIR/build/$_ARCH"
            DEPS="$DEPS_BUILD_DIR/OrcaSlicer_dep"

            echo "Building slicer for $_ARCH..."

            # NEOTKO: -D flag — enable penultimate layers debug logging.
            # Forces CMake reconfiguration so the flag is always applied correctly.
            if [ "1" = "$ORCA_DEBUG_PENULTIMATE" ]; then
                echo "⚠️  ORCA_DEBUG_PENULTIMATE enabled - debug logging will be compiled in"
                echo "    Logs will be written to: /tmp/penultimate_debug.log"
                echo "    Forcing CMake reconfiguration to apply debug flags..."
                unset BUILD_ONLY
            fi

            # NEOTKO: -C flag — clean compiled slicer objects before build.
            # -CS (smart clean): removes only .o files for sources changed since last build.
            # -C  (full clean):  removes all src/ object files. Use when -CS is not enough.
            if [ "1" = "$SMART_CLEAN" ]; then
                smart_clean_slicer "$_ARCH"
            elif [ "1" = "$CLEAN_BUILD" ]; then
                echo "🧹 -C flag set: full clean of slicer build objects for $_ARCH (preserving deps)..."
                if [ -d "$PROJECT_BUILD_DIR/src" ]; then
                    rm -rf "$PROJECT_BUILD_DIR/src"
                    echo "   Removed: $PROJECT_BUILD_DIR/src"
                else
                    echo "   Nothing to clean in $PROJECT_BUILD_DIR/src"
                fi
            fi

            (
                set -x
                mkdir -p "$PROJECT_BUILD_DIR"
                cd "$PROJECT_BUILD_DIR"
                if [ "1." != "$BUILD_ONLY". ]; then
                    cmake "${PROJECT_DIR}" \
                        -G "${SLICER_CMAKE_GENERATOR}" \
                        -DBBL_RELEASE_TO_PUBLIC=1 \
                        -DORCA_TOOLS=ON \
                        -DBUILD_TESTS=OFF \
                        ${ORCA_UPDATER_SIG_KEY:+-DORCA_UPDATER_SIG_KEY="$ORCA_UPDATER_SIG_KEY"} \
                        -DCMAKE_PREFIX_PATH="$DEPS/usr/local" \
                        -DBOOST_ROOT="$DEPS/usr/local" \
                        -DBoost_NO_SYSTEM_PATHS=ON \
                        -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF \
                        -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF \
                        -DCMAKE_INSTALL_PREFIX="$PWD/Snapmaker_Orca" \
                        -DCMAKE_BUILD_TYPE="$BUILD_CONFIG" \
                        -DCMAKE_MACOSX_RPATH=ON \
                        -DCMAKE_INSTALL_RPATH="${DEPS}/usr/local" \
                        -DCMAKE_MACOSX_BUNDLE=ON \
                        -DCMAKE_OSX_ARCHITECTURES="${_ARCH}" \
                        ${NEOTKO_OSX_SYSROOT:+-DCMAKE_OSX_SYSROOT="$NEOTKO_OSX_SYSROOT"} \
                        -DCMAKE_OSX_DEPLOYMENT_TARGET="${OSX_DEPLOYMENT_TARGET}" \
                        ${ORCA_DEBUG_PENULTIMATE:+-DCMAKE_CXX_FLAGS="-DORCA_DEBUG_PENULTIMATE"}
                fi
                cmake --build . --config "$BUILD_CONFIG" --target "$SLICER_BUILD_TARGET"
                # Explicitly build profile_validator if ORCA_TOOLS is enabled
                if [ "$SLICER_BUILD_TARGET" = "all" ] || [ "$SLICER_BUILD_TARGET" = "ALL_BUILD" ]; then
                    cmake --build . --config "$BUILD_CONFIG" --target Snapmaker_Orca_profile_validator || echo "Warning: Snapmaker_Orca_profile_validator build failed or not available"
                fi
            )

            # Update build timestamp for smart clean tracking
            touch "$PROJECT_BUILD_DIR/.last_build_timestamp"
            echo "📌 Build timestamp updated for $_ARCH"

            echo "Verify localization with gettext..."
            (
                cd "$PROJECT_DIR"
                ./scripts/run_gettext.sh
            )

            echo "Fix macOS app package..."
            (
                cd "$PROJECT_BUILD_DIR"
                mkdir -p Snapmaker_Orca
                cd Snapmaker_Orca
                # remove previously built app
                rm -rf "./Snapmaker Orca.app"
                # determine source app path (handle both space and underscore names)
                APP_SOURCE_PATH="../src$BUILD_DIR_CONFIG_SUBDIR/Snapmaker Orca.app"
                if [ ! -d "$APP_SOURCE_PATH" ]; then
                    APP_SOURCE_PATH="../src$BUILD_DIR_CONFIG_SUBDIR/Snapmaker_Orca.app"
                fi
                if [ ! -d "$APP_SOURCE_PATH" ]; then
                    echo "Error: cannot find built app bundle at $APP_SOURCE_PATH"
                    exit 1
                fi
                # fully copy newly built app (rename to canonical name with space)
                cp -pR "$APP_SOURCE_PATH" "./Snapmaker Orca.app"
                # fix resources
                resources_path=$(readlink "./Snapmaker Orca.app/Contents/Resources")
                rm "./Snapmaker Orca.app/Contents/Resources"
                cp -R "$resources_path" "./Snapmaker Orca.app/Contents/Resources"
                # delete .DS_Store file
                find "./Snapmaker Orca.app/" -name '.DS_Store' -delete

                # Copy Sentry crashpad_handler and libsentry.dylib for crash reporting
                CRASHPAD_HANDLER="${DEPS}/usr/local/bin/crashpad_handler"
                LIBSENTRY="${DEPS}/usr/local/lib/libsentry.dylib"
                APP_MACOS_DIR='./Snapmaker Orca.app/Contents/MacOS'
                APP_FRAMEWORKS_DIR='./Snapmaker Orca.app/Contents/Frameworks'
                EXECUTABLE="${APP_MACOS_DIR}/Snapmaker_Orca"

                if [ -f "${CRASHPAD_HANDLER}" ]; then
                    echo "Copying crashpad_handler to app bundle..."
                    cp -f "${CRASHPAD_HANDLER}" "${APP_MACOS_DIR}/crashpad_handler"
                    codesign --force --sign - "${APP_MACOS_DIR}/crashpad_handler" 2>/dev/null || true
                else
                    echo "Warning: crashpad_handler not found at ${CRASHPAD_HANDLER}"
                fi

                if [ -f "${LIBSENTRY}" ]; then
                    echo "Copying libsentry.dylib to Frameworks..."
                    mkdir -p "${APP_FRAMEWORKS_DIR}"
                    cp -f "${LIBSENTRY}" "${APP_FRAMEWORKS_DIR}/libsentry.dylib"
                    codesign --force --sign - "${APP_FRAMEWORKS_DIR}/libsentry.dylib" 2>/dev/null || true
                    # Update rpath in Snapmaker_Orca to use @executable_path relative path
                    if [ -f "${EXECUTABLE}" ]; then
                        echo "Updating libsentry.dylib rpath in Snapmaker_Orca..."
                        install_name_tool -change "@rpath/libsentry.dylib" "@executable_path/../Frameworks/libsentry.dylib" "${EXECUTABLE}" 2>/dev/null || true
                        codesign --force --sign - "${EXECUTABLE}" 2>/dev/null || true
                    fi
                else
                    echo "Warning: libsentry.dylib not found at ${LIBSENTRY}"
                fi

                # Copy Snapmaker_Orca_profile_validator.app if it exists
                if [ -f "../src$BUILD_DIR_CONFIG_SUBDIR/Snapmaker_Orca_profile_validator.app/Contents/MacOS/Snapmaker_Orca_profile_validator" ]; then
                    echo "Copying Snapmaker_Orca_profile_validator.app..."
                    rm -rf ./Snapmaker_Orca_profile_validator.app
                    cp -pR "../src$BUILD_DIR_CONFIG_SUBDIR/Snapmaker_Orca_profile_validator.app" ./Snapmaker_Orca_profile_validator.app
                    find ./Snapmaker_Orca_profile_validator.app/ -name '.DS_Store' -delete
                fi

                # Generate dSYM debug symbols for debugging and Sentry crash reporting
                echo "Generating dSYM debug symbols..."
                DSYM_DIR="./dSYM"
                mkdir -p "${DSYM_DIR}"

                if [ -f "${APP_MACOS_DIR}/Snapmaker_Orca" ]; then
                    echo "Generating dSYM for Snapmaker_Orca..."
                    dsymutil "${APP_MACOS_DIR}/Snapmaker_Orca" -o "${DSYM_DIR}/Snapmaker_Orca.dSYM" 2>/dev/null || echo "Warning: Failed to generate dSYM for Snapmaker_Orca (no debug symbols?)"
                fi

                if [ -f "${APP_MACOS_DIR}/crashpad_handler" ]; then
                    echo "Generating dSYM for crashpad_handler..."
                    dsymutil "${APP_MACOS_DIR}/crashpad_handler" -o "${DSYM_DIR}/crashpad_handler.dSYM" 2>/dev/null || true
                fi

                if [ -f "${APP_FRAMEWORKS_DIR}/libsentry.dylib" ]; then
                    echo "Generating dSYM for libsentry.dylib..."
                    dsymutil "${APP_FRAMEWORKS_DIR}/libsentry.dylib" -o "${DSYM_DIR}/libsentry.dSYM" 2>/dev/null || true
                fi

                if [ -f "./Snapmaker_Orca_profile_validator.app/Contents/MacOS/Snapmaker_Orca_profile_validator" ]; then
                    echo "Generating dSYM for Snapmaker_Orca_profile_validator..."
                    dsymutil "./Snapmaker_Orca_profile_validator.app/Contents/MacOS/Snapmaker_Orca_profile_validator" -o "${DSYM_DIR}/Snapmaker_Orca_profile_validator.dSYM" 2>/dev/null || true
                fi

                echo "dSYM files generated in ${DSYM_DIR}"
                ls -la "${DSYM_DIR}" 2>/dev/null || echo "No dSYM files generated"
            )

        fi
    done
}

function build_universal() {
    echo "Building universal binary..."

    PROJECT_BUILD_DIR="$PROJECT_DIR/build/$ARCH"

    echo "Creating universal binary..."
    mkdir -p "$PROJECT_BUILD_DIR/Snapmaker_Orca"
    UNIVERSAL_APP="$PROJECT_BUILD_DIR/Snapmaker_Orca/Snapmaker Orca.app"
    rm -rf "$UNIVERSAL_APP"
    cp -R "$PROJECT_DIR/build/arm64/Snapmaker_Orca/Snapmaker Orca.app" "$UNIVERSAL_APP"

    BINARY_PATH="Contents/MacOS/Snapmaker_Orca"

    lipo -create \
        "$PROJECT_DIR/build/x86_64/Snapmaker_Orca/Snapmaker Orca.app/$BINARY_PATH" \
        "$PROJECT_DIR/build/arm64/Snapmaker_Orca/Snapmaker Orca.app/$BINARY_PATH" \
        -output "$UNIVERSAL_APP/$BINARY_PATH"

    echo "Universal binary created at $UNIVERSAL_APP"

    CRASHPAD_ARM64="${PROJECT_DIR}/build/arm64/Snapmaker_Orca/Snapmaker Orca.app/Contents/MacOS/crashpad_handler"
    CRASHPAD_X86="${PROJECT_DIR}/build/x86_64/Snapmaker_Orca/Snapmaker Orca.app/Contents/MacOS/crashpad_handler"
    CRASHPAD_UNIVERSAL="${UNIVERSAL_APP}/Contents/MacOS/crashpad_handler"
    if [ -f "${CRASHPAD_ARM64}" ] && [ -f "${CRASHPAD_X86}" ]; then
        echo "Creating universal crashpad_handler..."
        lipo -create "${CRASHPAD_X86}" "${CRASHPAD_ARM64}" -output "${CRASHPAD_UNIVERSAL}"
        codesign --force --sign - "${CRASHPAD_UNIVERSAL}" 2>/dev/null || true
    elif [ -f "${CRASHPAD_ARM64}" ]; then
        cp -f "${CRASHPAD_ARM64}" "${CRASHPAD_UNIVERSAL}"
        codesign --force --sign - "${CRASHPAD_UNIVERSAL}" 2>/dev/null || true
    fi

    LIBSENTRY_ARM64="${PROJECT_DIR}/build/arm64/Snapmaker_Orca/Snapmaker Orca.app/Contents/Frameworks/libsentry.dylib"
    LIBSENTRY_X86="${PROJECT_DIR}/build/x86_64/Snapmaker_Orca/Snapmaker Orca.app/Contents/Frameworks/libsentry.dylib"
    LIBSENTRY_UNIVERSAL="${UNIVERSAL_APP}/Contents/Frameworks/libsentry.dylib"
    if [ -f "${LIBSENTRY_ARM64}" ] && [ -f "${LIBSENTRY_X86}" ]; then
        echo "Creating universal libsentry.dylib..."
        mkdir -p "${UNIVERSAL_APP}/Contents/Frameworks"
        lipo -create "${LIBSENTRY_X86}" "${LIBSENTRY_ARM64}" -output "${LIBSENTRY_UNIVERSAL}"
        codesign --force --sign - "${LIBSENTRY_UNIVERSAL}" 2>/dev/null || true
    elif [ -f "${LIBSENTRY_ARM64}" ]; then
        mkdir -p "${UNIVERSAL_APP}/Contents/Frameworks"
        cp -f "${LIBSENTRY_ARM64}" "${LIBSENTRY_UNIVERSAL}"
        codesign --force --sign - "${LIBSENTRY_UNIVERSAL}" 2>/dev/null || true
    fi

    if [ -f "${LIBSENTRY_UNIVERSAL}" ]; then
        echo "Updating libsentry.dylib rpath in universal Snapmaker_Orca..."
        install_name_tool -change "@rpath/libsentry.dylib" "@executable_path/../Frameworks/libsentry.dylib" "${UNIVERSAL_APP}/${BINARY_PATH}" 2>/dev/null || true
        codesign --force --sign - "${UNIVERSAL_APP}/${BINARY_PATH}" 2>/dev/null || true
    fi

    if [ -f "$PROJECT_DIR/build/arm64/Snapmaker_Orca/Snapmaker_Orca_profile_validator.app/Contents/MacOS/Snapmaker_Orca_profile_validator" ] && \
       [ -f "$PROJECT_DIR/build/x86_64/Snapmaker_Orca/Snapmaker_Orca_profile_validator.app/Contents/MacOS/Snapmaker_Orca_profile_validator" ]; then
        echo "Creating universal binary for Snapmaker_Orca_profile_validator..."
        UNIVERSAL_VALIDATOR_APP="$PROJECT_BUILD_DIR/Snapmaker_Orca/Snapmaker_Orca_profile_validator.app"
        rm -rf "$UNIVERSAL_VALIDATOR_APP"
        cp -R "$PROJECT_DIR/build/arm64/Snapmaker_Orca/Snapmaker_Orca_profile_validator.app" "$UNIVERSAL_VALIDATOR_APP"

        VALIDATOR_BINARY_PATH="Contents/MacOS/Snapmaker_Orca_profile_validator"

        lipo -create \
            "$PROJECT_DIR/build/x86_64/Snapmaker_Orca/Snapmaker_Orca_profile_validator.app/$VALIDATOR_BINARY_PATH" \
            "$PROJECT_DIR/build/arm64/Snapmaker_Orca/Snapmaker_Orca_profile_validator.app/$VALIDATOR_BINARY_PATH" \
            -output "$UNIVERSAL_VALIDATOR_APP/$VALIDATOR_BINARY_PATH"

        echo "Universal binary for Snapmaker_Orca_profile_validator created at $UNIVERSAL_VALIDATOR_APP"
    fi

    echo "Generating dSYM for universal binary..."
    DSYM_DIR="$PROJECT_BUILD_DIR/Snapmaker_Orca/dSYM"
    mkdir -p "${DSYM_DIR}"

    if [ -f "$UNIVERSAL_APP/$BINARY_PATH" ]; then
        echo "Generating dSYM for universal Snapmaker_Orca..."
        dsymutil "$UNIVERSAL_APP/$BINARY_PATH" -o "${DSYM_DIR}/Snapmaker_Orca.dSYM" 2>/dev/null || echo "Warning: Failed to generate dSYM for universal Snapmaker_Orca"
    fi

    if [ -f "$UNIVERSAL_APP/Contents/MacOS/crashpad_handler" ]; then
        echo "Generating dSYM for universal crashpad_handler..."
        dsymutil "$UNIVERSAL_APP/Contents/MacOS/crashpad_handler" -o "${DSYM_DIR}/crashpad_handler.dSYM" 2>/dev/null || true
    fi

    if [ -f "$UNIVERSAL_APP/Contents/Frameworks/libsentry.dylib" ]; then
        echo "Generating dSYM for universal libsentry.dylib..."
        dsymutil "$UNIVERSAL_APP/Contents/Frameworks/libsentry.dylib" -o "${DSYM_DIR}/libsentry.dSYM" 2>/dev/null || true
    fi

    if [ -f "$UNIVERSAL_VALIDATOR_APP/$VALIDATOR_BINARY_PATH" ]; then
        echo "Generating dSYM for universal Snapmaker_Orca_profile_validator..."
        dsymutil "$UNIVERSAL_VALIDATOR_APP/$VALIDATOR_BINARY_PATH" -o "${DSYM_DIR}/Snapmaker_Orca_profile_validator.dSYM" 2>/dev/null || true
    fi

    echo "Universal dSYM files generated in ${DSYM_DIR}"
    ls -la "${DSYM_DIR}" 2>/dev/null || echo "No dSYM files generated"
}

# NEOTKO: -T flag — build & run the Catch2 unit tests (NeoTower suite), NOT the app.
# Reuses the EXISTING build dir + every cached CMake var (deps paths, arch, generator),
# only flipping BUILD_TESTS=ON, then compiles just the fff_print_tests target and runs
# the [NeoTower] tests directly (bypasses ctest so tag-filtering is reliable). Never
# touches the app build or packaging. Requires a prior normal build (needs the cache).
function build_tests() {
    for _ARCH in x86_64 arm64; do
        if [ "$ARCH" == "universal" ] || [ "$ARCH" == "$_ARCH" ]; then

            PROJECT_BUILD_DIR="$PROJECT_DIR/build/$_ARCH"

            if [ ! -f "$PROJECT_BUILD_DIR/CMakeCache.txt" ]; then
                echo "❌ No CMake cache at $PROJECT_BUILD_DIR."
                echo "   Do a normal app build first (e.g. -s -x), then re-run with -T."
                exit 1
            fi

            echo "🧪 Configuring tests for $_ARCH (BUILD_TESTS=ON, reusing cache)..."
            (
                set -x
                cd "$PROJECT_BUILD_DIR"
                # Minimal reconfigure: only flip BUILD_TESTS on; all other vars stay
                # exactly as the app build left them (no -G → keep the cache generator).
                cmake "${PROJECT_DIR}" -DBUILD_TESTS=ON
                cmake --build . --config "$BUILD_CONFIG" --target fff_print_tests
            )

            TEST_BIN=$(find "$PROJECT_BUILD_DIR/tests/fff_print" -name fff_print_tests -type f -perm +111 2>/dev/null | head -1)
            if [ -z "$TEST_BIN" ]; then
                echo "❌ fff_print_tests binary not found under $PROJECT_BUILD_DIR/tests/fff_print"
                exit 1
            fi

            echo "🧪 Running NeoTower + VNozzle tests: $TEST_BIN \"[NeoTower],[VNozzle]\""
            "$TEST_BIN" "[NeoTower],[VNozzle]" --order rand --warn NoAssertions
            echo "✅ NeoTower tests done for $_ARCH"
        fi
    done
}

case "${BUILD_TARGET}" in
    all)
        build_deps
        build_slicer
        ;;
    deps)
        build_deps
        ;;
    slicer)
        build_slicer
        ;;
    *)
        echo "Unknown target: $BUILD_TARGET. Available targets: deps, slicer, all."
        exit 1
        ;;
esac

if [ "$ARCH" = "universal" ] && [ "$BUILD_TARGET" != "deps" ]; then
    build_universal
fi

if [ "1." == "$PACK_DEPS". ]; then
    pack_deps
fi

# NEOTKO: -T flag — run AFTER the app build so `-s ... -T` builds the app then the tests.
if [ "1" = "$RUN_TESTS" ]; then
    build_tests
fi
