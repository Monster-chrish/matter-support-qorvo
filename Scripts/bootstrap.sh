#!/bin/bash

set -e
set -x

SCRIPT_PATH="$(dirname "$(realpath "${BASH_SOURCE[0]}")")"

DEVCONTAINER_ARG=""
for arg in "$@"; do
    case $arg in
        --devcontainer|-d)
            DEVCONTAINER_ARG="--devcontainer"
            shift
            ;;
        *)
            echo "Unknown option: $arg"
            exit 1
            ;;
    esac
done

bash "${SCRIPT_PATH}/install_sdk_deps.sh" $DEVCONTAINER_ARG
bash "${SCRIPT_PATH}/init_matter_workspace.sh"
