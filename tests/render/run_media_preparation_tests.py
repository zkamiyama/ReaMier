#!/usr/bin/env python3
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix="reamier-original-worker-") as path:
    subprocess.run([sys.argv[1], path], timeout=45, check=True)
