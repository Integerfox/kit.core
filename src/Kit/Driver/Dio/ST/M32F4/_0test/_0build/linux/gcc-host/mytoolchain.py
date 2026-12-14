"""NQBP GCC Linux host test configuration."""
import os
from nqbplib.base import BuildValues
from nqbplib.utils import config_catch2
from nqbplib.toolchains.linux.gcc.console_exe import ToolChain

prjdir = os.path.dirname(os.path.abspath(__file__))
catch2_inc, catch2_lib, unit_test_objects = config_catch2(prjdir, 'linux/gcc-host', 'a')
base_posix64 = BuildValues()
base_posix64.cflags = '-m64 -std=c++17 -Wall -Werror -x c++ -fprofile-arcs -ftest-coverage -fprofile-update=atomic'
base_posix64.firstobjs = unit_test_objects
base_posix64.inc = catch2_inc
base_posix64.linkflags = '-m64 -fprofile-arcs'
base_posix64.linklibs = f'-lgcov {catch2_lib}'
optimized_posix64 = BuildValues()
optimized_posix64.cflags = '-O3'
debug_posix64 = BuildValues()
build_variants = {'posix64': {'user_base': base_posix64,
                             'user_optimized': optimized_posix64,
                             'user_debug': debug_posix64}}

def create():
    return ToolChain('a.out', prjdir, build_variants, 'posix64')
