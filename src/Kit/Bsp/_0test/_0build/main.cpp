/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/

#include "Kit/Bsp/Api.h"
#include "Kit/System/Api.h"

extern void bsp_test_compile_and_link( void );

int main( int argc, char* argv[] )
{
    // Initialize the KIT Library
    Bsp_initialize();
    Kit::System::initialize();
    bsp_test_compile_and_link();
}
