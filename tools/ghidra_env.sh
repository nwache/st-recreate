#!/bin/bash
# Locate Ghidra and a JDK 21, for the five headless entry points to source:
#   headless.sh · reapply.sh · dump_names.sh · load_dump.sh · hw_scan.sh
#
# Both are overridable from the environment, so this works off a Homebrew macOS box:
#   GHIDRA_HOME=/opt/ghidra JAVA_HOME=/usr/lib/jvm/java-21 bash tools/headless.sh ...
#
# The defaults glob Homebrew's Cellar rather than pinning a version, so a `brew upgrade
# ghidra` doesn't break every script. Sets $GHIDRA and exports $JAVA_HOME.

# Linux fallbacks: a release unzipped next to the repo (../ghidra_<ver>_PUBLIC) and any distro
# JDK >= 21 under /usr/lib/jvm. `|| true`: an unmatched glob must not trip a caller's pipefail.
_ENV_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GHIDRA="${GHIDRA_HOME:-$( { ls -d /opt/homebrew/Cellar/ghidra/*/libexec "$_ENV_HERE"/../../ghidra_*_PUBLIC 2>/dev/null || true; } | tail -1)}"
_JDK_DEFAULT=/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home
if [ -z "${JAVA_HOME:-}" ] && [ ! -x "$_JDK_DEFAULT/bin/java" ]; then
    _JDK_DEFAULT="$( { ls -d /usr/lib/jvm/java-2[1-9]-openjdk 2>/dev/null || true; } | while read -r d; do
        [ -x "$d/bin/java" ] && echo "$d"; done | tail -1)"
fi
export JAVA_HOME="${JAVA_HOME:-$_JDK_DEFAULT}"

if [ ! -x "${GHIDRA:-}/support/analyzeHeadless" ]; then
    echo "error: Ghidra not found${GHIDRA:+ at $GHIDRA}." >&2
    echo "       Set GHIDRA_HOME to your Ghidra install — the directory containing" >&2
    echo "       support/analyzeHeadless (Homebrew: /opt/homebrew/Cellar/ghidra/<version>/libexec)." >&2
    exit 1
fi

if [ ! -x "$JAVA_HOME/bin/java" ]; then
    echo "error: no JDK at JAVA_HOME=$JAVA_HOME." >&2
    echo "       Ghidra 12 needs Java 21; set JAVA_HOME to your JDK (Homebrew: openjdk@21 is keg-only)." >&2
    exit 1
fi
