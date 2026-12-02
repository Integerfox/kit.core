/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file

    This file contains the default implementation of getBlockableThread().  It
    is separate from Thread.cpp so that a build (e.g. a unit test) can provide
    its own implementation by excluding this file in its libdirs.b file.
*/

#include "Kit/System/Api.h"
#include "Kit/System/Thread.h"

//------------------------------------------------------------------------------
namespace Kit {
namespace System {

Thread* getBlockableThread() noexcept
{
    return isSchedulingEnabled() ? Thread::tryGetCurrent() : nullptr;
}

}  // end namespace
}
