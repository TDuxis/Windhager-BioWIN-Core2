"""Embed the current Git revision into both PlatformIO build environments."""
Import("env")

import subprocess

project_dir = env.subst("$PROJECT_DIR")

def git(*args):
    return subprocess.check_output(
        ["git", "-C", project_dir, *args],
        stderr=subprocess.DEVNULL,
        text=True,
    ).strip()

try:
    revision = git("rev-parse", "--short=8", "HEAD")
    if git("status", "--porcelain", "--untracked-files=no"):
        revision += "-dirty"
except (OSError, subprocess.CalledProcessError):
    revision = "unknown"

env.Append(CPPDEFINES=[("BIOWIN_SW_VERSION", env.StringifyMacro(revision))])
print("BioWIN SW version: " + revision)
