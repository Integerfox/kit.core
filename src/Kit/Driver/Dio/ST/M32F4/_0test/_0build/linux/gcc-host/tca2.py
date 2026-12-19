#!/usr/bin/python3
"""Invokes NQBP's tca2_base.py script."""

from __future__ import absolute_import
import os
import sys

if __name__ == '__main__':
    nqbp_bin = os.environ.get('NQBP_BIN')
    if nqbp_bin is None:
        sys.exit("ERROR: The environment variable NQBP_BIN is not set!")
    sys.path.append(nqbp_bin)
    from nqbplib import utils
    utils.set_pkg_and_wrkspace_roots(__file__)
    here = os.path.dirname(os.path.abspath(__file__))
    from other import tca2_base
    tca2_base.run(here, sys.argv)
