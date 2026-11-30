#---------------------------------------------------------------------------
# This python module customizes the NQBP toolchain for the I2C hardware test.
#
# Notes:
#    - ONLY edit/add statements in the BEGIN/END EDITS sections.
#    - Maintain indentation level and use spaces.
#    - The structure/class 'BuildValues' contains (at a minimum) the following
#      members. Any member not specifically set defaults to null/empty string.
#            .inc             # C/C++ search path include directories
#            .asminc          # Assembly search path include directories
#            .c_only_flags    # C only compiler flags
#            .cflags          # C and C++ compiler flags
#            .cppflags        # C++ only compiler flags
#            .asmflags        # Assembly compiler flags
#            .linkflags       # Linker flags
#            .linklibs        # Linker libraries
#            .firstobjs       # Object files to be unconditionally linked first
#            .lastobjs        # Object files to be unconditionally linked last
#---------------------------------------------------------------------------

# Get the build options structure and package root helper
from nqbplib.base import BuildValues
from nqbplib.my_globals import NQBP_PKG_ROOT
import os


#===================================================
# BEGIN EDITS/CUSTOMIZATIONS
#---------------------------------------------------

# Set the name for the final output item
FINAL_OUTPUT_NAME = 'hw_basic'

# Paths to the STM32 SDK, CubeMX BSP, FreeRTOS and SEGGER integration
prj_dir       = os.path.dirname( os.path.abspath( __file__ ) )
bsp_path      = os.path.join( 'src', 'Kit', 'Bsp', 'ST', 'freertos_NUCLEO-F413ZH' )
bsp_mx        = os.path.join( bsp_path, 'MX' )
sdk_root      = os.path.join( NQBP_PKG_ROOT(), 'xpkgs', 'stm32f4-sdk' )
bsp_mx_root   = os.path.join( NQBP_PKG_ROOT(), bsp_mx )
freertos_root = os.path.join( NQBP_PKG_ROOT(), 'xpkgs', 'freertos-v10' )
sysview_root  = os.path.join( NQBP_PKG_ROOT(), bsp_path, 'SeggerSysView' )
sysview_root  = sysview_root.replace( '\\', '/' )

#
# For build config/variant: "stm32"
#

# Set project-specific base options, including the CubeMX object initialization
base_release             = BuildValues()
target_flags             = '-DUSE_STM32F4XX_NUCLEO_144 -DSTM32F413xx'
base_release.cflags      = f'-Wall {target_flags} -Werror -DENABLE_BSP_SEGGER_SYSVIEW -I{sysview_root}'
base_release.cppflags    = '-std=c++11 -Wno-int-in-bool-context'
base_release.asmflags    = target_flags
base_release.linkflags   = '-Wl,--no-warn-rwx-segments'
base_release.firstobjs   = f'_BUILT_DIR_.{bsp_mx}/Core/Src'

# Set project-specific optimized and debug options
optimized_release = BuildValues()
debug_release     = BuildValues()

#-------------------------------------------------
# Build configuration and variant dictionaries
#-------------------------------------------------

release_opts = { 'user_base': base_release,
                 'user_optimized': optimized_release,
                 'user_debug': debug_release
               }
build_variants = { 'stm32': release_opts }

#---------------------------------------------------
# END EDITS/CUSTOMIZATIONS
#===================================================

# Select the Windows ARM GCC STM32 toolchain
from nqbplib.toolchains.windows.arm_gcc_stm32.stm32F4 import ToolChain

# Instantiate the toolchain with the board's linker script
def create():
    lscript = 'STM32F413ZHTx_FLASH.ld'
    tc = ToolChain( FINAL_OUTPUT_NAME, prj_dir, build_variants, sdk_root, bsp_mx_root, freertos_root, lscript, 'stm32' )
    return tc