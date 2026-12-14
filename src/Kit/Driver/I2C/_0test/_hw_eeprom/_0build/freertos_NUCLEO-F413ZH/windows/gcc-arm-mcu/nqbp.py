#!/usr/bin/python3
"""Invoke the NQBP build for this target."""

import os
import sys

# MAIN
if __name__ == '__main__':
    # Make sure the NQBP environment is configured before importing its modules.
    nqbp_bin = os.environ.get('NQBP_BIN')
    if nqbp_bin is None:
        sys.exit('ERROR: The environment variable NQBP_BIN is not set!')
    sys.path.append(nqbp_bin)

    # Find the package and workspace roots from this build directory.
    from nqbplib import utils
    utils.set_pkg_and_wrkspace_roots(__file__)

    # Invoke the common build with this directory's toolchain configuration.
    import mytoolchain
    from nqbplib import mk
    mk.build(sys.argv, mytoolchain.create())