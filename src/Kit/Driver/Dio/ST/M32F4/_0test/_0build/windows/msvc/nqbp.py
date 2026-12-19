#!/usr/bin/python3
"""Invoke NQBP for the STM32F4 DIO host tests."""
import os
import sys

if __name__ == '__main__':
    nqbp_bin = os.environ.get('NQBP_BIN')
    if nqbp_bin is None:
        sys.exit("ERROR: The environment variable NQBP_BIN is not set!")
    sys.path.append(nqbp_bin)
    from nqbplib import utils
    utils.set_pkg_and_wrkspace_roots(__file__)
    import mytoolchain
    from nqbplib import mk
    mk.build(sys.argv, mytoolchain.create())
