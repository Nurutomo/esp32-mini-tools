Import("env")

import os
import subprocess


project_dir = env.subst("$PROJECT_DIR")
version_path = os.path.join(project_dir, "VERSION")
try:
    with open(version_path, encoding="utf-8") as version_file:
        version = version_file.read().strip() or "unknown"
except OSError:
    version = "unknown"

try:
    commit = subprocess.check_output(
        ["git", "rev-parse", "--short=7", "HEAD"],
        cwd=project_dir,
        stderr=subprocess.DEVNULL,
        text=True,
    ).strip() or "unknown"
except (OSError, subprocess.CalledProcessError):
    commit = "unknown"

env.Append(CPPDEFINES=[
    ("FW_VERSION", env.StringifyMacro(version)),
    ("FW_COMMIT", env.StringifyMacro(commit)),
])
