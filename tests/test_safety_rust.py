# SPDX-License-Identifier: Apache-2.0
import subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
def test_check_safety_rust_pass():
    assert subprocess.call([sys.executable, str(ROOT / "tools" / "check_safety_rust.py"), str(ROOT)]) == 0
