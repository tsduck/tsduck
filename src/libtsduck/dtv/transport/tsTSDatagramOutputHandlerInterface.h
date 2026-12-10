//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Generic datagram handler interface.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsPlatform.h"

namespace ts {

    class Report;

    //!
    //! Generic datagram handler interface.
    //! @ingroup libtsduck mpeg
    //!
    //! This abstract interface must be implemented by classes which send datagrams of TS packets.
    //!
    class TSDUCKDLL TSDatagramOutputHandlerInterface
    {
        TS_INTERFACE(TSDatagramOutputHandlerInterface);
    public:
        //!
        //! Send a datagram message.
        //! Must be implemented by classes which are in charge of sending datagrams.
        //! @param [in] address Address of datagram content.
        //! @param [in] size Size in bytes of datagram content.
        //! @param [in,out] drop_remaining_packets When set to true by the handler, the calling TSDatagramOutput
        //! must drop all buffered packets without trying to send them. On input, this value is set to false.
        //! @return True on success, false on error.
        //!
        virtual bool sendDatagram(const void* address, size_t size, bool& drop_remaining_packets) = 0;
    };
}
