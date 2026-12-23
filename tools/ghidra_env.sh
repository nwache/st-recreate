#!/bin/bash
# Locate Ghidra and a JDK it accepts, for the four headless entry points to source:
#   headless.sh · reapply.sh · dump_names.sh · dump_locals.sh
#
# Both are overridable from the environment:
#   GHIDRA_HOME=/opt/ghidra_12.2_PUBLIC JAVA_HOME=/usr/lib/jvm/java-25-openjdk-amd64 bash tools/headless.sh ...
#
# Ghidra: GHIDRA_HOME, else a release unzipped next to the repository (../ghidra_<ver>_PUBLIC), else Homebrew's
# Cellar (globbed, so a `brew upgrade ghidra` breaks nothing). The JDK: JAVA_HOME, else the newest JDK found under
# /usr/lib/jvm (Fedora's java-<N>-openjdk, Debian's and Ubuntu's java-<N>-openjdk-<arch>, a vendor's jdk-<N>) or
# Homebrew's openjdk, as long as it is at least the version this Ghidra asks for (application.java.min in its
# Ghidra/application.properties: 25 for Ghidra 12.2). Sets $GHIDRA and exports $JAVA_HOME.
# Every glob and probe ends in `|| true` or sits in an `if`: a caller's `set -euo pipefail` must not trip on a miss.
_ENV_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GHIDRA="${GHIDRA_HOME:-$( { ls -d /opt/homebrew/Cellar/ghidra/*/libexec "$_ENV_HERE"/../../ghidra_*_PUBLIC 2>/dev/null || true; } \
    | sort -V | tail -1)}"                        # by version: ghidra_12.10 after ghidra_12.2

if [ ! -x "${GHIDRA:-}/support/analyzeHeadless" ]; then
    echo "error: Ghidra not found${GHIDRA:+ at $GHIDRA}." >&2
    echo "       Unzip a release next to the repository (../ghidra_<version>_PUBLIC), or set GHIDRA_HOME to the" >&2
    echo "       directory containing support/analyzeHeadless (README.md, \"Installing Ghidra\")." >&2
    exit 1
fi

# the Java version this Ghidra requires (its own application.properties), 21 if it does not say
_JAVA_MIN="$(sed -n 's/^application\.java\.min=\([0-9][0-9]*\).*/\1/p' "$GHIDRA/Ghidra/application.properties" 2>/dev/null || true)"
_JAVA_MIN="${_JAVA_MIN:-21}"

# a JDK's major version ("25" from `openjdk version "25.0.5.1"`, "8" from "1.8.0"), empty when it does not run;
# the version line wherever it is: a "Picked up _JAVA_OPTIONS: ..." line comes first when that variable is set
_java_major() {
    "$1/bin/java" -version 2>&1 | sed -n 's/.*version "\(1\.\)\{0,1\}\([0-9][0-9]*\).*/\2/p' | head -1 || true
}

if [ -z "${JAVA_HOME:-}" ]; then
    JAVA_HOME="$( { ls -d /usr/lib/jvm/java-[0-9]*-openjdk* /usr/lib/jvm/jdk-[0-9]* \
                           /opt/homebrew/opt/openjdk*/libexec/openjdk.jdk/Contents/Home 2>/dev/null || true; } \
        | while read -r jdk; do
              if [ -x "$jdk/bin/javac" ]; then
                  version="$(_java_major "$jdk")"
                  if [ -n "$version" ] && [ "$version" -ge "$_JAVA_MIN" ]; then echo "$version $jdk"; fi
              fi
          done | sort -n | tail -1 | cut -d' ' -f2-)"
fi
export JAVA_HOME

if [ -z "${JAVA_HOME:-}" ] || [ ! -x "$JAVA_HOME/bin/java" ]; then
    echo "error: no JDK ${_JAVA_MIN} or later found${JAVA_HOME:+ (JAVA_HOME=$JAVA_HOME)}: Ghidra at $GHIDRA needs one." >&2
    echo "       Install one (Fedora: java-${_JAVA_MIN}-openjdk-devel; Debian/Ubuntu: openjdk-${_JAVA_MIN}-jdk;" >&2
    echo "       Homebrew: openjdk) or set JAVA_HOME to it (README.md, \"Installing Ghidra\")." >&2
    exit 1
fi
_JAVA_FOUND="$(_java_major "$JAVA_HOME")"
if [ -z "$_JAVA_FOUND" ] || [ "$_JAVA_FOUND" -lt "$_JAVA_MIN" ]; then
    echo "error: JAVA_HOME=$JAVA_HOME is Java ${_JAVA_FOUND:-of unknown version}; Ghidra at $GHIDRA needs ${_JAVA_MIN} or later." >&2
    exit 1
fi
