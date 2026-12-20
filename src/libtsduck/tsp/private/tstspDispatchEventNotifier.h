//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Event notification of a dispatch point.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsDispatchArgs.h"
#include "tsUDPSocket.h"
#include "tsjsonObject.h"

namespace ts::tsp {
    //!
    //! Event notification of a dispatch point (options --event-*).
    //! @ingroup libtsduck plugin
    //!
    class DispatchEventNotifier
    {
        TS_NOBUILD_NOCOPY(DispatchEventNotifier);
    public:
        //!
        //! Constructor.
        //! @param [in] name Name of the dispatch point.
        //! @param [in] args Global options of the dispatch point.
        //! @param [in,out] report Where to report errors.
        //!
        DispatchEventNotifier(const UString& name, const DispatchArgs& args, Report& report);

        //!
        //! Signal a "new input" event.
        //! @param [in] previous Previous input index.
        //! @param [in] next New input index.
        //! @return True on success, false on error.
        //!
        bool signalNewInput(size_t previous, size_t next);

    private:
        const UString      _name;
        const DispatchArgs _args;
        Report&            _report;
        UDPSocket          _socket {&_report};

        bool sendCommand(const UString& event_name, const UString& other_parameters);
        bool sendUDP(const UString& event_name, json::Object& object);
    };
}
