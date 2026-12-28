#!/bin/bash

# Get Into Root Repo Dir
echo "[BG BUILD HELPER] - Entering Root Repo Directory"
cd ..


# Configure Build Type
BuildType="Debug"
if (($# >= 2))
then
    BuildType=$2
    echo "[BG BUILD HELPER] - Building in user-specified $BuildType mode."
else
    echo "[BG BUILD HELPER] - Did not get specified build configuration, building in $BuildType mode."
fi

# Delete Binary If Exists 
echo "[BG BUILD HELPER] - Checking If Binary Exists"
if [ -f "Binaries/BrainGenix-NES" ]
then
    echo "[BG BUILD HELPER] - Removing Last Executable"
    rm Binaries/BrainGenix-NES
else
    echo "[BG BUILD HELPER] - No Binaries To Clean"
fi

# Check If Build Type Correct
if grep -q $BuildType "Build/BuildType"
then
    echo "[BG BUILD HELPER] - Detected Matching Build Type"
else
    echo "[BG BUILD HELPER] - Build Type Mismatch, Cleaning First"
    rm -rf Build/
fi


# CMake 4 (e.g. on Ubuntu 26.04) refuses projects that claim to support CMake
# older than 3.5, as some vcpkg ports do (yaml-cpp 0.8.0). This lets them build;
# CMake 3 ignores it. VCPKG_KEEP_ENV_VARS passes it on to vcpkg's port builds.
export CMAKE_POLICY_VERSION_MINIMUM=3.5
export VCPKG_KEEP_ENV_VARS="${VCPKG_KEEP_ENV_VARS:+$VCPKG_KEEP_ENV_VARS;}CMAKE_POLICY_VERSION_MINIMUM"

# Check If Configuration Needs To Be Run
echo "[BG BUILD HELPER] - Checking If Build Directory Already Exists"
if [ -d "Build" ]
then 
    echo "[BG BUILD HELPER] - Build Directory Already Exists, Updating Its Configuration"
    cd Build

    # CMake reads the version (git describe) when it configures, so configure at
    # every build. Otherwise a build after a new tag keeps the old version.
    if ! cmake ..
    then
        echo "[BG BUILD HELPER] - Configuration Failed"
        exit 1
    fi
else 
    # Create Build Dir
    echo "[BG BUILD HELPER] - Creating Build Directory"
    mkdir -p Build

    # Enter Build Dir
    echo "[BG BUILD HELPER] - Entering Build Directory"
    cd Build

    # Make Only BrainGenix-NES
    echo "[BG BUILD HELPER] - Configuring Build Files"
    cmake .. -D CMAKE_BUILD_TYPE=$BuildType

    # Set Config Var
    echo "[BG BUILD HELPER] - Saving Build Type Configuration Of $BuildType"
    echo "$BuildType" > "BuildType"
fi


# Build Files
echo "[BG BUILD HELPER] - Building, Please Wait. This may take some time"
cmake --build . -j $1

# Return status code of build (0=success, else=fail)
# exit $?

# Return to Tools directory
cd ../Tools
