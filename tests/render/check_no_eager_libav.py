#!/usr/bin/env python3
"""A missing direct-media provider must not stop the extension loading."""
import re
import subprocess
import sys

dynamic = subprocess.check_output([sys.argv[1], "-d", sys.argv[2]], text=True, timeout=15)
needed = re.findall(r"\(NEEDED\).*?\[(.*?)\]", dynamic)
assert needed and any(name.startswith("libmlt") for name in needed), needed
assert not any(name.startswith(("libavformat","libavcodec","libavutil","libswscale")) for name in needed), needed
print("The Linux extension has no eager original-media library dependency.")
