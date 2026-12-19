"""NQBP MSVC host test configuration."""
import os
from nqbplib.base import BuildValues
from nqbplib.utils import config_catch2
from nqbplib.toolchains.windows.vc12.console_exe import ToolChain

prjdir = os.path.dirname(os.path.abspath(__file__))
catch2_inc, catch2_lib, unit_test_objects = config_catch2(prjdir, 'windows/msvc', 'lib')
base_win32 = BuildValues()
base_win32.cflags = '/W3 /WX /EHsc /std:c++17'
base_win32.firstobjs = unit_test_objects
base_win32.inc = catch2_inc
base_win32.linklibs = catch2_lib
optimized_win32 = BuildValues()
optimized_win32.cflags = '/O2'
debug_win32 = BuildValues()
debug_win32.cflags = '/D "KIT_DEBUG"'
build_variants = {'win32': {'user_base': base_win32,
                            'user_optimized': optimized_win32,
                            'user_debug': debug_win32}}

def create():
    return ToolChain('a.exe', prjdir, build_variants, 'win32')
