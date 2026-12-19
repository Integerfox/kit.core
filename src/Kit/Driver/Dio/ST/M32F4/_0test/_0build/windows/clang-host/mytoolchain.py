"""NQBP Clang/MSVC Windows host test configuration."""
import os
from nqbplib.base import BuildValues
from nqbplib.utils import config_catch2
from nqbplib.toolchains.windows.clang_msvc.console_exe import ToolChain

prjdir = os.path.dirname(os.path.abspath(__file__))
catch2_inc, catch2_lib, unit_test_objects = config_catch2(prjdir, 'windows/clang-host', 'a')
base_win32 = BuildValues()
base_win32.cflags = '-m32 -std=c++17 -Wall -Werror -x c++ -D_CRT_SECURE_NO_WARNINGS'
base_win32.firstobjs = unit_test_objects
base_win32.inc = catch2_inc
base_win32.linkflags = '-m32'
base_win32.linklibs = catch2_lib
optimized_win32 = BuildValues()
optimized_win32.cflags = '-O3'
debug_win32 = BuildValues()
build_variants = {'win32': {'user_base': base_win32,
                           'user_optimized': optimized_win32,
                           'user_debug': debug_win32}}

def create():
    return ToolChain('a.exe', prjdir, build_variants, 'win32')
