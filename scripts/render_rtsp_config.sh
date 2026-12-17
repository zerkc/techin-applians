#!/bin/sh
# Renders the deepstream-app RTSP preview config into build/rtsp/.
#
# Usage, from the repo root (the Makefile calls this for you):
#   sh scripts/render_rtsp_config.sh          render build/rtsp/ (default)
#   sh scripts/render_rtsp_config.sh port     print the resolved RTSP port and exit
#
# Settings: real environment variable > .env entry > default.
# This follows the rules of src/env_config.hpp: empty values count as unset, the last
# .env definition wins, quotes are taken literally, and inline '#' comments are cut.
# .env location: ENV_FILE when set and non-empty, otherwise ./.env.
#
# Portable POSIX sh and sed only. It does not need DeepStream, so it runs on macOS.
# Camera URLs carry credentials: they are written to the rendered file only and are never
# printed. Log lines show host and port only.

set -eu

TEMPLATE=configs/deepstream_app_rtsp.tmpl
OUT_DIR=build/rtsp
MARKER='@CAMERA_SOURCES@'
TAB=$(printf '\t')
MODE=${1:-render}
ENV_FILE_PATH=${ENV_FILE:-.env}
ENV_PAIRS=

die() {
    echo "ERROR: $*" >&2
    exit 1
}

# Escapes a value for a sed replacement that uses '|' as the delimiter.
sed_escape() {
    printf '%s' "$1" | sed -e 's/[\\&|]/\\&/g'
}

trim() {
    printf '%s' "$1" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//'
}

# Turns the trimmed right-hand side of a .env line into a value (same rules as strip_value).
parse_value() {
    _v=$1
    case $_v in
        '"'*|"'"*)
            _q=${_v%"${_v#?}"}
            _rest=${_v#?}
            # Unterminated quote: keep the rest, as the C++ loader does.
            printf '%s' "${_rest%%$_q*}"
            return 0
            ;;
        '#'*)
            return 0
            ;;
    esac
    _v=${_v%%" #"*}
    _v=${_v%%"$TAB#"*}
    trim "$_v"
}

# Prints one "KEY<TAB>VALUE" line per .env definition, in file order.
# Kept as a function (not inline in $()) because bash mis-parses case patterns inside $().
env_pairs_from_file() {
    while IFS= read -r _line || [ -n "$_line" ]; do
        _t=$(trim "$_line")
        case $_t in
            ''|'#'*) continue ;;
            *=*) ;;
            *) continue ;;
        esac
        _k=$(trim "${_t%%=*}")
        [ -n "$_k" ] || continue
        printf '%s\t%s\n' "$_k" "$(parse_value "$(trim "${_t#*=}")")"
    done < "$ENV_FILE_PATH"
}

# Reads the .env file once into ENV_PAIRS.
load_env_file() {
    [ -r "$ENV_FILE_PATH" ] || return 0
    ENV_PAIRS=$(env_pairs_from_file)
}

# Last .env definition of KEY (empty when absent). Printed on stdout.
env_file_value() {
    printf '%s\n' "$ENV_PAIRS" | while IFS="$TAB" read -r _k _v; do
        if [ "$_k" = "$1" ]; then
            printf '%s\n' "$_v"
        fi
    done | tail -n 1
}

# Resolves KEY: real environment, then .env, then DEFAULT. The result is left in VALUE.
get_setting() {
    eval "VALUE=\${$1:-}"
    if [ -n "$VALUE" ]; then
        return 0
    fi
    VALUE=$(env_file_value "$1")
    if [ -z "$VALUE" ]; then
        VALUE=$2
    fi
}

check_folder_name() {
    case $2 in
        ''|.*|*/*) die "$1 must be a plain folder name such as v1 or v2, got '$2'" ;;
    esac
}

check_camera_url() {
    _n=$1
    _u=$2
    if [ -z "$_u" ]; then
        die "CAMERA_${_n}_URL is not set (define it in the environment or in .env)"
    fi
    case $_u in
        rtsp://*) ;;
        *) die "CAMERA_${_n}_URL must start with rtsp://" ;;
    esac
    case $_u in
        *PASSWORD*|*USER:*|*HOST*|*:PORT*|*/PATH*)
            die "CAMERA_${_n}_URL still contains a placeholder (USER, PASSWORD, HOST, PORT or PATH); set the real camera URL" ;;
    esac
}

# Host and port only: the credentials and the path are never shown.
camera_host() {
    _h=${1#rtsp://}
    _h=${_h##*@}
    _h=${_h%%/*}
    printf '%s' "$_h"
}

# Replaces the template tokens that hold single-line values.
render_tokens() {
    sed -e "s|@APP_ROOT@|$APP_ROOT_E|g" \
        -e "s|@RUN_DIR@|$RUN_DIR_E|g" \
        -e "s|@ROWS@|$ROWS|g" \
        -e "s|@COLUMNS@|$COLS|g" \
        -e "s|@BATCH_SIZE@|$CAMERA_COUNT|g" \
        -e "s|@RTSP_PORT@|$RTSP_PORT|g"
}

# Writes one [sourceN] block per camera. Runs inside the output group, so stdout goes to the file.
emit_sources() {
    i=1
    while [ "$i" -le "$CAMERA_COUNT" ]; do
        get_setting "CAMERA_${i}_URL" ""
        printf '[source%s]\nenable=1\ntype=4\nuri=%s\nnum-sources=1\ngpu-id=0\nnvbuf-memory-type=0\nlatency=200\n\n' \
            "$((i - 1))" "$VALUE"
        i=$((i + 1))
    done
}

# Fails when a generated file still contains a known placeholder.
check_no_token() {
    if grep -E -q '@(APP_ROOT|RUN_DIR|ROWS|COLUMNS|BATCH_SIZE|RTSP_PORT|CAMERA_SOURCES)@' "$1"; then
        die "unreplaced placeholder left in $1"
    fi
}

# ---- Settings ----
case $MODE in
    render|port) ;;
    *) die "unknown mode '$MODE' (use render or port)" ;;
esac

load_env_file

get_setting RTSP_PORT 8554
RTSP_PORT=$VALUE
case $RTSP_PORT in
    ''|*[!0-9]*) die "RTSP_PORT must be a number between 1 and 65535" ;;
esac
if [ "$RTSP_PORT" -lt 1 ] || [ "$RTSP_PORT" -gt 65535 ]; then
    die "RTSP_PORT must be between 1 and 65535"
fi

if [ "$MODE" = port ]; then
    printf '%s\n' "$RTSP_PORT"
    exit 0
fi

get_setting APP_ROOT /workspace/techint_epp
APP_ROOT=$VALUE
while [ "${#APP_ROOT}" -gt 1 ] && [ "${APP_ROOT%/}" != "$APP_ROOT" ]; do
    APP_ROOT=${APP_ROOT%/}
done

get_setting MODEL_VERSION v2
MODEL_VERSION=$VALUE
get_setting ANALYTICS_VERSION v2
ANALYTICS_VERSION=$VALUE
check_folder_name MODEL_VERSION "$MODEL_VERSION"
check_folder_name ANALYTICS_VERSION "$ANALYTICS_VERSION"

get_setting CAMERA_COUNT 2
CAMERA_COUNT=$VALUE
case $CAMERA_COUNT in
    ''|*[!0-9]*) die "CAMERA_COUNT must be a whole number, got '$CAMERA_COUNT'" ;;
esac
[ "$CAMERA_COUNT" -ge 1 ] || die "CAMERA_COUNT must be at least 1"

# ---- Validation: nothing is written until every check passes ----
MODELS_DIR=models/$MODEL_VERSION
ANALYTICS_DIR=analytics/$ANALYTICS_VERSION

[ -r "$TEMPLATE" ] || die "missing template $TEMPLATE"
grep -q "^$MARKER\$" "$TEMPLATE" || die "template $TEMPLATE has no $MARKER line"
for f in config_infer_person.txt config_infer_cascos.txt config_infer_mangas.txt; do
    [ -r "$MODELS_DIR/$f" ] || die "missing $MODELS_DIR/$f (check MODEL_VERSION)"
done
[ -r "$ANALYTICS_DIR/config_nvdsanalytics.txt" ] || die "missing $ANALYTICS_DIR/config_nvdsanalytics.txt (check ANALYTICS_VERSION)"

i=1
while [ "$i" -le "$CAMERA_COUNT" ]; do
    get_setting "CAMERA_${i}_URL" ""
    check_camera_url "$i" "$VALUE"
    echo "[RTSP] camera $i -> source$((i - 1)) at $(camera_host "$VALUE")" >&2
    i=$((i + 1))
done

# Tiler grid: columns = ceil(sqrt(n)), rows = ceil(n / columns). 1 -> 1x1, 2 -> 1x2, 3-4 -> 2x2.
COLS=1
while [ $((COLS * COLS)) -lt "$CAMERA_COUNT" ]; do
    COLS=$((COLS + 1))
done
ROWS=$(( (CAMERA_COUNT + COLS - 1) / COLS ))

# Absolute path to the rendered copies: deepstream-app is started from the repo root.
RUN_DIR=$(pwd)/$OUT_DIR
APP_ROOT_E=$(sed_escape "$APP_ROOT")
RUN_DIR_E=$(sed_escape "$RUN_DIR")

# ---- Write ----
mkdir -p "$OUT_DIR"

{
    sed -n "/^$MARKER\$/q;p" "$TEMPLATE" | render_tokens
    emit_sources
    sed "1,/^$MARKER\$/d" "$TEMPLATE" | render_tokens
} > "$OUT_DIR/deepstream_app_rtsp.txt"
check_no_token "$OUT_DIR/deepstream_app_rtsp.txt"

for f in config_infer_person.txt config_infer_cascos.txt config_infer_mangas.txt; do
    sed -e "s|@APP_ROOT@|$APP_ROOT_E|g" "$MODELS_DIR/$f" > "$OUT_DIR/$f"
    check_no_token "$OUT_DIR/$f"
done

if grep -q '@APP_ROOT@' "$ANALYTICS_DIR/config_nvdsanalytics.txt"; then
    sed -e "s|@APP_ROOT@|$APP_ROOT_E|g" "$ANALYTICS_DIR/config_nvdsanalytics.txt" > "$OUT_DIR/config_nvdsanalytics.txt"
    check_no_token "$OUT_DIR/config_nvdsanalytics.txt"
else
    cp "$ANALYTICS_DIR/config_nvdsanalytics.txt" "$OUT_DIR/config_nvdsanalytics.txt"
fi

echo "[RTSP] rendered $OUT_DIR: cameras=$CAMERA_COUNT grid=${ROWS}x${COLS} rtsp-port=$RTSP_PORT model=$MODEL_VERSION analytics=$ANALYTICS_VERSION" >&2
