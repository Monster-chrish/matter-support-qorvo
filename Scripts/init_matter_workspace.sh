#!/bin/bash

set -e
set -x

SCRIPT_PATH="$(dirname "$(realpath "${BASH_SOURCE[0]}")")"
QMATTER_ROOT_PATH=$(realpath "${SCRIPT_PATH}/..")

trap 'on_error $? $LINENO' ERR

on_error() {
  echo "!!! $SCRIPT_PATH failed with error $1 on line $2"
  exit "$1"
}

log() {
    echo "$(realpath "${BASH_SOURCE[0]}") ========= ${1} ============"
}
failure() {
    echo "========= ${1} ============"
}

setup_submodules ()
{
    # QMatter '-libs' variant lacks the matter submodule to avoid
    # a recursive dependency in project-chip/connectedhomeip
    # For Qorvo-internal CI testing, we add this at validation time
    if test -e "${SCRIPT_PATH}/git_add_submodules.sh"  && test ! -e "${QMATTER_ROOT_PATH}/Components/ThirdParty/Matter/repo/.gitmodules"
    then
        log "Adding submodules to allow package validation"
        # shellcheck source=/dev/null
        source "${SCRIPT_PATH}/git_add_submodules.sh"
    fi

    log "Updating submodules"
    git submodule update --init --depth=1 --progress
    cd Components/ThirdParty/OpenThread/ot-qorvo || (failure "chdir to ot-qorvo repo failed"; exit 1)
    git submodule update --init --depth=1 -- openthread
    cd -
    cd Components/ThirdParty/Matter/repo || (failure "chdir to matter repo failed"; exit 1)
    # TODO: use Components/ThirdParty/Matter/repo/scripts/checkout_submodules.py --platform qpg
    for module_path in  \
        third_party/nlfaultinjection \
        third_party/jsoncpp \
        third_party/libwebsockets \
        third_party/editline \
        third_party/mbedtls \
        third_party/nlassert \
        third_party/nlio \
        third_party/freertos \
        third_party/openthread \
        third_party/pigweed \
        third_party/perfetto \
        third_party/qpg_sdk
    do
        git submodule update --init --depth=1 -- "${module_path}"
    done
    log "submodules successfully initialized"
}

install_spake2p ()
{
    log "Installing spake2p build requirements"
    cd "${QMATTER_ROOT_PATH}/Components/ThirdParty/Matter/repo" || (echo chdir to matter repo failed; exit 1)

    # shellcheck source=/dev/null
    source "${SCRIPT_PATH}/build_install_spake2p.sh"
}

install_zap()
{
    ZAP_VERSION_FILE="${QMATTER_ROOT_PATH}/Components/ThirdParty/Matter/repo/scripts/setup/zap.json"
    ZAP_VERSION=$(grep -E "v[0-9]+\.[0-9]+\.[0-9]+-nightly" -o "$ZAP_VERSION_FILE" |head -n 1)
    echo "found version: ${ZAP_VERSION}"
    ZAP_INSTALL_PATH="/opt/zap-${ZAP_VERSION}"

    if test -e "${ZAP_INSTALL_PATH}"
    then
        return
    fi

    sudo mkdir -p "${ZAP_INSTALL_PATH}"
    cd "${ZAP_INSTALL_PATH}"
    sudo wget --progress=dot:giga "https://github.com/project-chip/zap/releases/download/${ZAP_VERSION}/zap-linux-x64.zip"
    sudo apt-get update
    sudo apt install unzip
    sudo unzip -o zap-linux-x64.zip
    sudo rm zap-linux-x64.zip
    # keep zap UI (don't delete it)
    sudo rm /usr/bin/zap-cli || true
    sudo ln -s "${ZAP_INSTALL_PATH}/zap-cli" /usr/bin/
    # additional symlink to do the version check
    sudo rm "/usr/bin/zap-cli-${ZAP_VERSION}" || true
    sudo ln -s "${ZAP_INSTALL_PATH}/zap-cli" "/usr/bin/zap-cli-${ZAP_VERSION}"
}

setup_submodules

# requires setup_submodules
install_zap

if test ! -e /usr/bin/spake2p
then
    install_spake2p
fi
