#ifndef KIT_DM_MP_NUMERICBASE_H_
#define KIT_DM_MP_NUMERICBASE_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */


#include "Kit/Dm/Mp/Scalar.h"
#include "Kit/Text/FString.h"
#include "Kit/Text/StringTo.h"
#include <inttypes.h>
#include <type_traits>

/// The largest supported signed integer type for SignedInteger MP - as a intXX_t type
#ifndef OPTION_KIT_DM_MP_MAX_SIGNED_INT_TYPE
#define OPTION_KIT_DM_MP_MAX_SIGNED_INT_TYPE int64_t
#endif

/// The largest supported unsigned integer type for UnsignedInteger MP - as a uintXX_t type
#ifndef OPTION_KIT_DM_MP_MAX_UNSIGNED_INT_TYPE
#define OPTION_KIT_DM_MP_MAX_UNSIGNED_INT_TYPE uint64_t
#endif

/// Printf HEX format specifier for the largest supported unsigned integer type (e.g. "llu" for uint64_t)
#ifndef OPTION_KIT_DM_MP_MAX_INT_HEX_PRINTF_FORMAT
#define OPTION_KIT_DM_MP_MAX_INT_HEX_PRINTF_FORMAT PRIX64
#endif

///
namespace Kit {
///
namespace Dm {
///
namespace Mp {


/** This template class extends the Scalar base class to data that is a C
    primitive type of type: 'ELEMTYPE'.
 */
template <class ELEMTYPE, class MPTYPE>
class PrimitiveType : public Scalar<ELEMTYPE, MPTYPE>
{
protected:
    /// Constructor: Invalid MP
    PrimitiveType( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName )
        : Scalar<ELEMTYPE, MPTYPE>( myModelBase, symbolicName )
    {
    }

    /// Constructor: Valid MP (requires initial value)
    PrimitiveType( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName, ELEMTYPE initialValue )
        : Scalar<ELEMTYPE, MPTYPE>( myModelBase, symbolicName, initialValue )
    {
    }

protected:
    /// See Kit::Dm::Point.
    bool setJSONVal( JsonDocument& doc ) noexcept override
    {
        doc["val"] = this->m_data;
        return true;
    }

public:
    /// See Kit::Dm::Point.
    bool fromJSON_( JsonVariant&        src,
                    LockRequest_T       lockRequest,
                    uint16_t&           retSequenceNumber,
                    Kit::Text::IString* errorMsg ) noexcept override
    {
        if ( src.is<ELEMTYPE>() )
        {
            retSequenceNumber = this->write( src.as<ELEMTYPE>(), ChangeNotice_T::eNORMAL, lockRequest );
            return true;
        }
        if ( errorMsg )
        {
            *errorMsg = "Invalid syntax for the 'val' key/value pair";
        }
        return false;
    }
};

/** This template class extends the PrimitiveType class to provide numeric
    operations.

    All of the update operations are read-modify-write operations. See
    Kit::Dm::IModelPoint::writeData() for the 'chgNotice' semantics.
 */
template <class ELEMTYPE, class MPTYPE>
class NumericBase : public PrimitiveType<ELEMTYPE, MPTYPE>
{
protected:
    /// Constructor: Invalid MP
    NumericBase( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName )
        : PrimitiveType<ELEMTYPE, MPTYPE>( myModelBase, symbolicName )
    {
    }

    /// Constructor: Valid MP (requires initial value)
    NumericBase( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName, ELEMTYPE initialValue )
        : PrimitiveType<ELEMTYPE, MPTYPE>( myModelBase, symbolicName, initialValue )
    {
    }

public:
    /// Atomic increment
    inline uint16_t increment( ELEMTYPE       incSize     = 1,
                               ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                               LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        return this->write( this->m_data + incSize, chgNotice, lockRequest );
    }

    /// Atomic decrement
    inline uint16_t decrement( ELEMTYPE       decSize     = 1,
                               ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                               LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        return this->write( this->m_data - decSize, chgNotice, lockRequest );
    }
};

/** This template class provides a mostly concrete implementation for a Model
    Point who's data is a C integer primitive type of type: 'ELEMTYPE'.

    All of the update operations are read-modify-write operations. See
    Kit::Dm::IModelPoint::writeData() for the 'chgNotice' semantics.
 */
template <class ELEMTYPE, class MPTYPE>
class Integer : public NumericBase<ELEMTYPE, MPTYPE>
{
protected:
    /// Constructor: Invalid MP
    Integer( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName )
        : NumericBase<ELEMTYPE, MPTYPE>( myModelBase, symbolicName )
    {
    }

    /// Constructor: Valid MP (requires initial value)
    Integer( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName, ELEMTYPE initialValue )
        : NumericBase<ELEMTYPE, MPTYPE>( myModelBase, symbolicName, initialValue )
    {
    }

public:
    /** Atomic Read and then clear bits operation.

        The method returns the MP's valid state BEFORE the clear operation.

        NOTES:
            1. If the MP is invalid then the model point is set to the valid
               state AND 'dstData' is set to zero.
            2. When 'seqNumPtr' is not null, it is set to the sequence number
               AFTER the clear operation.
            3. If the MP is locked (and 'lockRequest' does not unlock it), then
               the MP is NOT cleared, i.e. its data, valid state, and sequence
               number are unchanged.  'dstData' and the return value are still
               set. Use isLocked() if the caller needs to detect this.
     */
    inline bool readThenClearBits( ELEMTYPE&      dstData,
                                   ELEMTYPE       maskToClear,
                                   uint16_t*      seqNumPtr   = nullptr,
                                   ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                                   LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        bool                          wasValid = this->m_valid;
        dstData                                = this->m_data;
        ELEMTYPE newData                       = dstData & ~maskToClear;
        uint16_t seqNum                        = Kit::Dm::ModelPointBase::writeData( &newData, sizeof( ELEMTYPE ), chgNotice, lockRequest );
        if ( seqNumPtr )
        {
            *seqNumPtr = seqNum;
        }
        return wasValid;
    }

    /** Atomic Read and then clear (i.e. set to 0) operation. See
        readThenClearBits() for the semantics.
     */
    inline bool readThenClear( ELEMTYPE&      dstData,
                               uint16_t*      seqNumPtr   = nullptr,
                               ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                               LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        return readThenClearBits( dstData, static_cast<ELEMTYPE>( -1 ), seqNumPtr, chgNotice, lockRequest );
    }

    /// Atomic bitwise OR operation
    inline uint16_t bitwiseOR( ELEMTYPE       maskToOR,
                               ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                               LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        return this->write( this->m_data | maskToOR, chgNotice, lockRequest );
    }

    /// Atomic bitwise XOR operation
    inline uint16_t bitwiseXOR( ELEMTYPE       maskToXOR,
                                ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                                LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        return this->write( this->m_data ^ maskToXOR, chgNotice, lockRequest );
    }

    /// Atomic bitwise AND operation
    inline uint16_t bitwiseAND( ELEMTYPE       maskToAND,
                                ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                                LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        return this->write( this->m_data & maskToAND, chgNotice, lockRequest );
    }

    /// Atomic bitwise AND operation
    inline uint16_t bitwiseClearAndSet( ELEMTYPE       maskToClear,
                                        ELEMTYPE       maskToSet,
                                        ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                                        LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        return this->write( ( this->m_data & ~maskToClear ) | maskToSet, chgNotice, lockRequest );
    }

public:
    /// Atomic operation to set the zero indexed bit to a 1.
    inline uint16_t setBit( uint8_t        bitPosition,
                            ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                            LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock                       criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        typedef typename std::make_unsigned<ELEMTYPE>::type UnsignedElemType;
        const uint8_t                                       bitWidth = sizeof( UnsignedElemType ) * 8;
        if ( bitPosition >= bitWidth )
        {
            return this->m_seqNum;
        }

        UnsignedElemType data = static_cast<UnsignedElemType>( this->m_data );
        UnsignedElemType mask = static_cast<UnsignedElemType>( 1u ) << bitPosition;
        return this->write( static_cast<ELEMTYPE>( data | mask ), chgNotice, lockRequest );
    }

    /// Atomic operation to set the zero indexed bit to a 0.
    inline uint16_t clearBit( uint8_t        bitPosition,
                              ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                              LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock                       criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        typedef typename std::make_unsigned<ELEMTYPE>::type UnsignedElemType;
        const uint8_t                                       bitWidth = sizeof( UnsignedElemType ) * 8;
        if ( bitPosition >= bitWidth )
        {
            return this->m_seqNum;
        }

        UnsignedElemType data = static_cast<UnsignedElemType>( this->m_data );
        UnsignedElemType mask = static_cast<UnsignedElemType>( 1u ) << bitPosition;
        return this->write( static_cast<ELEMTYPE>( data & ~mask ), chgNotice, lockRequest );
    }

    /// Atomic operation to toggle the zero indexed bit.
    inline uint16_t flipBit( uint8_t        bitPosition,
                             ChangeNotice_T chgNotice   = ChangeNotice_T::eNORMAL,
                             LockRequest_T  lockRequest = LockRequest_T::eNO_REQUEST ) noexcept
    {
        Kit::System::Mutex::ScopeLock                       criticalSection( Kit::Dm::ModelPointBase::m_modelDatabase.getMutex_() );
        typedef typename std::make_unsigned<ELEMTYPE>::type UnsignedElemType;
        const uint8_t                                       bitWidth = sizeof( UnsignedElemType ) * 8;
        if ( bitPosition >= bitWidth )
        {
            return this->m_seqNum;
        }

        UnsignedElemType data = static_cast<UnsignedElemType>( this->m_data );
        UnsignedElemType mask = static_cast<UnsignedElemType>( 1u ) << bitPosition;
        return this->write( static_cast<ELEMTYPE>( data ^ mask ), chgNotice, lockRequest );
    }
};


/// This template class provides the to/from JSON methods for Signed Integers
template <class ELEMTYPE, class MPTYPE>
class SignedInteger : public Integer<ELEMTYPE, MPTYPE>
{
protected:
    /// Constructor: Invalid MP
    SignedInteger( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName )
        : Integer<ELEMTYPE, MPTYPE>( myModelBase, symbolicName )
    {
    }

    /// Constructor: Valid MP (requires initial value)
    SignedInteger( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName, ELEMTYPE initialValue )
        : Integer<ELEMTYPE, MPTYPE>( myModelBase, symbolicName, initialValue )
    {
    }

protected:
    /** Override the Parent's implementation. See Kit::Dm::Point.
        \code
            Output: val{ "dec": <decimal value>, "hex": <hexadecimal value> }
        \endcode
     */
    bool setJSONVal( JsonDocument& doc ) noexcept
    {
        Kit::Text::FString<sizeof( OPTION_KIT_DM_MP_MAX_SIGNED_INT_TYPE ) * 2 + 2> hexString;
        //
        OPTION_KIT_DM_MP_MAX_SIGNED_INT_TYPE val    = (typename std::make_unsigned<ELEMTYPE>::type)this->m_data;
        JsonObject                           valObj = doc.createNestedObject( "val" );
        hexString.format( "0x%" OPTION_KIT_DM_MP_MAX_INT_HEX_PRINTF_FORMAT, val );
        valObj["dec"] = this->m_data;
        valObj["hex"] = const_cast<char*>( hexString.getString() );
        return true;
    }

public:
    /** Override the Parent's implementation. See Kit::Dm::Point.
        \code
            Input: val: <number> OR val: "<string that can be parsed as a number>"
            For example:
                { "val": 123 }
                { "val": "123" }
                { "val": "0x7B" }
        \endcode
     */
    bool fromJSON_( JsonVariant& src, LockRequest_T lockRequest, uint16_t& retSequenceNumber, Kit::Text::IString* errorMsg ) noexcept
    {
        // Parse a number
        if ( src.is<ELEMTYPE>() )
        {
            retSequenceNumber = this->write( src.as<ELEMTYPE>(), ChangeNotice_T::eNORMAL, lockRequest );
            return true;
        }

        // Parse as a string (e.g. "0x12" or "123")
        if ( src.is<const char*>() )
        {
            // Try to parse the string as a number
            OPTION_KIT_DM_MP_MAX_SIGNED_INT_TYPE val;
            if ( Kit::Text::StringTo::signedInt( val, src.as<const char*>(), 0 ) )
            {
                retSequenceNumber = this->write( static_cast<ELEMTYPE>( val ), ChangeNotice_T::eNORMAL, lockRequest );
                return true;
            }
        }
        if ( errorMsg )
        {
            *errorMsg = "Invalid syntax for the 'val' key/value pair";
        }
        return false;
    }
};

/// This template class provides the to/from JSON methods for Unsigned Integers
template <class ELEMTYPE, class MPTYPE>
class UnsignedInteger : public Integer<ELEMTYPE, MPTYPE>
{
protected:
    /// Constructor: Invalid MP
    UnsignedInteger( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName )
        : Integer<ELEMTYPE, MPTYPE>( myModelBase, symbolicName )
    {
    }

    /// Constructor: Valid MP (requires initial value)
    UnsignedInteger( Kit::Dm::IModelDatabase& myModelBase, const char* symbolicName, ELEMTYPE initialValue )
        : Integer<ELEMTYPE, MPTYPE>( myModelBase, symbolicName, initialValue )
    {
    }

protected:
    /** Override the Parent's implementation. See Kit::Dm::Point.
        \code
            Output: val{ "dec": <decimal value>, "hex": <hexadecimal value> }
        \endcode
     */
    bool setJSONVal( JsonDocument& doc ) noexcept
    {
        JsonObject                             valObj = doc.createNestedObject( "val" );
        Kit::Text::FString<20>                 hexString;
        OPTION_KIT_DM_MP_MAX_UNSIGNED_INT_TYPE val = Integer<ELEMTYPE, MPTYPE>::m_data;
        hexString.format( "0x%" OPTION_KIT_DM_MP_MAX_INT_HEX_PRINTF_FORMAT, val );
        valObj["dec"] = Integer<ELEMTYPE, MPTYPE>::m_data;
        valObj["hex"] = const_cast<char*>( hexString.getString() );
        return true;
    }

public:
    /** Override the Parent's implementation. See Kit::Dm::Point.
        \code
            Input: val: <number> OR val: "<string that can be parsed as a number>"
            For example:
                { "val": 123 }
                { "val": "123" }
                { "val": "0x7B" }
        \endcode
     */
    bool fromJSON_( JsonVariant& src, LockRequest_T lockRequest, uint16_t& retSequenceNumber, Kit::Text::IString* errorMsg ) noexcept
    {
        // Parse a number
        if ( src.is<ELEMTYPE>() )
        {
            retSequenceNumber = this->write( src.as<ELEMTYPE>(), ChangeNotice_T::eNORMAL, lockRequest );
            return true;
        }

        // Parse as a string (e.g. "0x12" or "123")
        if ( src.is<const char*>() )
        {
            // Try to parse the string as a number
            OPTION_KIT_DM_MP_MAX_UNSIGNED_INT_TYPE val;
            if ( Kit::Text::StringTo::unsignedInt( val, src.as<const char*>(), 0 ) )
            {
                retSequenceNumber = this->write( static_cast<ELEMTYPE>( val ), ChangeNotice_T::eNORMAL, lockRequest );
                return true;
            }
        }
        if ( errorMsg )
        {
            *errorMsg = "Invalid syntax for the 'val' key/value pair";
        }
        return false;
    }
};


}  // end namespaces
}
}
#endif  // end header latch
