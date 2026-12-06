#ifndef KIT_DRIVER_NV_0TEST_HW_BASIC_TEST_H_
#define KIT_DRIVER_NV_0TEST_HW_BASIC_TEST_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file

    Platform-independent hardware test for the Kit::Driver::NV driver.
    A single test that can be re-used for all concrete NV drivers.
*/


#include "Kit/Driver/NV/IApi.h"


/** Runs the NV hardware test.  This method does NOT return.

    The caller is responsible for:
      - Creating the thread that this method executes in
      - Ensuring that the OSAL scheduler is running
      - Creating and starting the concrete NV driver

    @param nvDriver  The NV driver under test
    @param expectedPages  The expected number of pages in the NV driver
    @param expectedBytesPerPage  The expected number of bytes per page
    @param expectedTotalSize  The expected total size of the NV driver

    @return  true if all tests pass, false otherwise.  Note: The application
             is responsible for what 'happens' after the test is completed.
 */
bool runtests( Kit::Driver::NV::IApi& nvDriver,
               size_t                 expectedPages,
               size_t                 expectedBytesPerPage,
               size_t                 expectedTotalSize );


#endif  // end header latch
