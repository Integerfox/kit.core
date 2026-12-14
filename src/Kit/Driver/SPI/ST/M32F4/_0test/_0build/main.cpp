/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/

#include "Kit/System/Api.h"
#include "catch2/catch_session.hpp"

int main( int argc, char* argv[] )
{
    Kit::System::initialize();
    return Catch::Session().run( argc, argv );
}
