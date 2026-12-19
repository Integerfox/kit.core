#!/usr/bin/python3
"""Run the shared NQBP Catch2 builder."""
import os
import subprocess
import sys

if __name__ == '__main__':
    script = os.path.join(os.environ['NQBP_XPKGS_ROOT'], 'nqbp2', 'other', 'compile_catch2_base.py')
    sys.exit(subprocess.call([sys.executable, script] + sys.argv[1:]))
